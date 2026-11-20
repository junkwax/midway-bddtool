#include "Core/studio_document.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <tuple>

namespace studio {
namespace {
struct Item {
    size_t row;
    int image;
    Rect rect;
};

std::vector<Item> target_items(const Document &doc, ResizeTarget target) {
    const auto &state = doc.state();
    std::vector<Item> items;
    auto add = [&](size_t row, int id, double x, double y) {
        const auto *im = doc.image(id);
        items.push_back({row, id, {x, y, im ? double(im->w) : 0, im ? double(im->h) : 0}});
    };
    switch (target.kind) {
    case ResizeKind::Asset:
        if (target.id <= 65535) add(0, (int)target.id, 0, 0);
        break;
    case ResizeKind::Group:
        if (target.id < state.groups.size()) {
            const auto &group = state.groups[target.id];
            for (size_t row = 0; row < group.items.size(); ++row) {
                const auto &item = group.items[row];
                add(row, item.image, item.x, item.y);
            }
        }
        break;
    case ResizeKind::Layer:
        if (target.id >= state.planes.size()) break;
        [[fallthrough]];
    case ResizeKind::Placement:
        for (size_t row = 0; row < state.objects.size(); ++row) {
            const auto &p = state.objects[row];
            if (target.kind == ResizeKind::Layer ? (p.plane >= 0 && ObjectId(p.plane) == target.id)
                                                 : p.id == target.id)
                add(row, p.object.ii, double(p.object.depth) + p.runtime_dx, p.object.sy);
        }
        break;
    }
    return items;
}

Rect bounds_of(const std::vector<Item> &items) {
    if (items.empty()) return {};
    Rect bounds = items.front().rect;
    for (const auto &item : items) {
        const auto &r = item.rect;
        if (r.w <= 0 || r.h <= 0) return {};
        const double right = std::max(bounds.x + bounds.w, r.x + r.w);
        const double bottom = std::max(bounds.y + bounds.h, r.y + r.h);
        bounds.x = std::min(bounds.x, r.x);
        bounds.y = std::min(bounds.y, r.y);
        bounds.w = right - bounds.x;
        bounds.h = bottom - bounds.y;
    }
    return bounds;
}

bool valid_image_size(int width, int height) {
    return width > 0 && height > 0 && width <= 4096 && height <= 4096 &&
           uint64_t(width) * height <= 16000000;
}

BddCoreImage resample(const BddCoreImage &source, int id, int width, int height) {
    BddCoreImage result{id, width, height, source.flags, std::vector<uint8_t>(size_t(width) * height)};
    for (int y = 0; y < height; ++y) {
        const int sy = int(int64_t(2 * y + 1) * source.h / (2 * height));
        for (int x = 0; x < width; ++x) {
            const int sx = int(int64_t(2 * x + 1) * source.w / (2 * width));
            result.pix[size_t(y) * width + x] = source.pix[size_t(sy) * source.w + sx];
        }
    }
    return result;
}
} // namespace

Rect Document::resize_bounds(ResizeTarget target) const {
    return bounds_of(target_items(*this, target));
}

bool Document::resize_artwork(ResizeTarget target, int width, int height, std::string &error) {
    error.clear();
    const auto fail = [&](const char *message) { error = message; return false; };
    if (active_) return fail("Finish the current edit before resizing artwork.");
    if (width < 1 || height < 1 || width > 100000 || height > 100000)
        return fail("Choose positive width and height up to 100,000 pixels.");
    const auto items = target_items(*this, target);
    const Rect bounds = bounds_of(items);
    if (bounds.w <= 0 || bounds.h <= 0) return fail("The target has no valid artwork to resize.");
    if (width == bounds.w && height == bounds.h) return true;
    if (target.kind == ResizeKind::Layer && state_.planes[target.id].locked)
        return fail("Unlock the layer before resizing it.");
    const auto &original = *state_.assets;
    auto bank = std::make_shared<AssetBank>(original);
    State next = state_;
    auto fits = [&](const Placement &p, int w, int h) {
        return state_.runtime_profile.empty() ||
               (p.plane >= 0 && p.plane < (int)next.planes.size() &&
                bdd_core_object_fits_module(&p.object, &next.planes[p.plane].source, w, h));
    };
    auto valid_pixels = [](const BddCoreImage &im) {
        return valid_image_size(im.w, im.h) && im.pix.size() == size_t(im.w) * im.h;
    };

    if (target.kind == ResizeKind::Asset) {
        size_t slot = 0;
        const auto &im = *image((int)target.id, &slot);
        if (!valid_pixels(im) || !valid_image_size(width, height))
            return fail("Each image must fit within 4096 pixels per side and 16 million pixels.");
        if (slot < original.metadata.size()) {
            const auto &m = original.metadata[slot];
            if (m.anix || m.aniy || m.anix2 || m.aniy2 || m.aniz2 || m.frm || m.opals || m.pttblnum || m.lod_ref)
                return fail("This asset has animation or LOD references. Resize a stage placement to use a separate copy.");
        }
        for (const auto &p : state_.objects) if (p.object.ii == im.idx) {
            if (!editable(p)) return fail("Unlock all placements of this asset before resizing it.");
            if (!fits(p, width, height)) return fail("The resized artwork would leave its runtime module.");
        }
        for (auto &group : next.groups) {
            if (std::none_of(group.items.begin(), group.items.end(), [&](const GroupItem &i) { return i.image == im.idx; }))
                continue;
            int64_t right = 0, bottom = 0;
            for (const auto &member : group.items) {
                const auto *source = image(member.image);
                if (!source) return fail("A saved group references missing artwork.");
                right = std::max(right, int64_t(member.x) + (member.image == im.idx ? width : source->w));
                bottom = std::max(bottom, int64_t(member.y) + (member.image == im.idx ? height : source->h));
            }
            if (right < 1 || bottom < 1 || right > 100000 || bottom > 100000)
                return fail("The resize would make a saved group's dimensions invalid.");
            group.width = (int)right;
            group.height = (int)bottom;
        }
        bank->data.images[slot] = resample(im, im.idx, width, height);
    } else {
        const bool group = target.kind == ResizeKind::Group;
        std::map<std::tuple<int, int, int>, int> copies;
        std::set<int> image_ids;
        for (const auto &im : original.data.images) image_ids.insert(im.idx);
        int new_id = image_ids.empty() ? 0 : (*image_ids.rbegin() + 1) % 65536;
        uint64_t added_pixels = 0;
        auto scale = [](double edge, double origin, double extent, int size) {
            return int(std::llround((edge - origin) * size / extent));
        };
        for (const auto &item : items) {
            size_t slot = 0;
            const auto &im = *image(item.image, &slot);
            if (!valid_pixels(im)) return fail("A selected block has invalid pixel data.");
            const auto &r = item.rect;
            const int x = std::min(width - 1, scale(r.x, bounds.x, bounds.w, width));
            const int y = std::min(height - 1, scale(r.y, bounds.y, bounds.h, height));
            const int w = std::max(1, scale(r.x + r.w, bounds.x, bounds.w, width) - x);
            const int h = std::max(1, scale(r.y + r.h, bounds.y, bounds.h, height) - y);
            if (!valid_image_size(w, h))
                return fail("Each resized image must fit within 4096 pixels per side and 16 million pixels.");
            int id = im.idx;
            if (w != im.w || h != im.h) {
                auto [copy, inserted] = copies.try_emplace({im.idx, w, h}, 0);
                if (inserted) {
                    added_pixels += uint64_t(w) * h;
                    if (bank->data.images.size() >= BDD_CORE_MAX_IMAGES || added_pixels > 64000000)
                        return fail("The resize would exceed the image capacity or require too much pixel storage.");
                    while (image_ids.count(new_id)) new_id = (new_id + 1) % 65536;
                    copy->second = new_id;
                    image_ids.insert(new_id);
                    BddImageMetadata meta{};
                    meta.idx = new_id;
                    const char *label = slot < original.metadata.size() ? original.metadata[slot].label : "";
                    std::snprintf(meta.label, sizeof meta.label, "%.38s_%dx%d", *label ? label : "Resize", w, h);
                    bank->metadata.resize(bank->data.images.size());
                    bank->metadata.push_back(meta);
                    bank->default_palettes.resize(bank->data.images.size(), 0);
                    bank->default_palettes.push_back(slot < original.default_palettes.size() ? original.default_palettes[slot] : 0);
                    bank->data.images.push_back(resample(im, new_id, w, h));
                }
                id = copy->second;
            }
            if (group) {
                auto &member = next.groups[target.id].items[item.row];
                member.image = id;
                member.x = x;
                member.y = y;
            } else {
                auto &p = next.objects[item.row];
                if (!editable(p)) return fail("Unlock all affected placements before resizing.");
                const double px = bounds.x + x - p.runtime_dx, py = bounds.y + y;
                if (px < -100000 || px > 100000 || py < -100000 || py > 100000)
                    return fail("A resized placement would be outside the editable coordinate range.");
                p.object.depth = (int)px;
                p.object.sy = (int)py;
                p.object.ii = id;
                if (!fits(p, w, h)) return fail("The resized artwork would leave its runtime module.");
            }
        }
        if (group) {
            next.groups[target.id].width = width;
            next.groups[target.id].height = height;
        }
    }

    const char *label = target.kind == ResizeKind::Asset ? "Resize asset" :
                        target.kind == ResizeKind::Group ? "Resize group" :
                        target.kind == ResizeKind::Layer ? "Resize layer" : "Resize placement";
    begin(label);
    next.assets = std::move(bank);
    state_ = std::move(next);
    touch();
    commit();
    return true;
}
} // namespace studio
