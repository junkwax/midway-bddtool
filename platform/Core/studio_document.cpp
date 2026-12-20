#include "Core/studio_document.h"
#include "Core/studio_optimizer.h"
#include "Core/studio_visibility.h"
#include "Core/studio_runtime_order.h"
#include "Core/studio_mk3_layout.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <tuple>

namespace studio {
namespace fs = std::filesystem;
namespace {
bool selected(const std::vector<ObjectId> &ids, ObjectId id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}
std::string lower(std::string s) {
    for (char &c : s)
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
    return s;
}
fs::path companion(fs::path p, const char *ext) {
    p.replace_extension(ext);
    if (fs::exists(p))
        return p;
    fs::path small = p;
    small.replace_extension(lower(ext));
    return fs::exists(small) ? small : p;
}
uint64_t file_hash(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    uint64_t h = 14695981039346656037ull;
    char c;
    while (in.get(c)) {
        h ^= (unsigned char)c;
        h *= 1099511628211ull;
    }
    return h;
}
bool overlaps(const BddCoreModule &a, const BddCoreModule &b) {
    return a.x1 <= b.x2 && a.x2 >= b.x1 && a.y1 <= b.y2 && a.y2 >= b.y1;
}
std::string safe_name(std::string s) {
    for (char &c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_'))
            c = '_';
    if (s.empty())
        s = "UNTITLED";
    return s.substr(0, 63);
}
} // namespace

Point Viewport::to_screen(Point p, Point origin) const {
    return {origin.x + (p.x - pan.x) * zoom, origin.y + (p.y - pan.y) * zoom};
}
Point Viewport::to_world(Point p, Point origin) const {
    return {(p.x - origin.x) / zoom + pan.x, (p.y - origin.y) / zoom + pan.y};
}
void Viewport::fit(Rect b, Rect v) {
    zoom = std::clamp(std::min(std::max(1.0, v.w - 80) / std::max(1.0, b.w),
                               std::max(1.0, v.h - 80) / std::max(1.0, b.h)),
                      0.05, 16.0);
    pan = {b.x + b.w / 2 - v.w / (2 * zoom), b.y + b.h / 2 - v.h / (2 * zoom)};
}
void Viewport::zoom_at(double value, Point mouse, Point origin) {
    Point fixed = to_world(mouse, origin);
    zoom = std::clamp(value, 0.05, 16.0);
    pan = {fixed.x - (mouse.x - origin.x) / zoom, fixed.y - (mouse.y - origin.y) / zoom};
}

Document Document::empty() {
    Document d;
    d.state_.assets = std::make_shared<AssetBank>();
    Plane p;
    p.name = "Main layer";
    p.source.parsed = 1;
    std::snprintf(p.source.name, sizeof p.source.name, "PLANE1");
    p.source.x2 = 799;
    p.source.y2 = 253;
    d.state_.planes.push_back(p);
    d.state_.revision = d.next_revision_++;
    return d;
}

bool Document::load(const std::string &path, std::string &error) {
    try {
        fs::path input = fs::absolute(fs::u8path(path));
        if (!fs::is_regular_file(input)) {
            error = "File not found: " + input.u8string();
            return false;
        }
        std::string ext = lower(input.extension().u8string());
        if (ext != ".bdb" && ext != ".bdd") {
            error = "Choose a BDB or BDD file.";
            return false;
        }
        fs::path bdd = ext == ".bdd" ? input : companion(input, ".BDD");
        fs::path bdb = ext == ".bdb" ? input : companion(input, ".BDB");
        BddCoreStage loaded;
        if (!bdd_core_stage_load_bdd(&loaded, bdd.u8string().c_str())) {
            error = loaded.error;
            return false;
        }
        if (fs::exists(bdb) && !bdd_core_stage_load_bdb(&loaded, bdb.u8string().c_str())) {
            error = loaded.error;
            return false;
        }
        Document d;
        auto bank = std::make_shared<AssetBank>();
        bank->data = std::move(loaded.bdd);
        std::set<int> ids;
        for (const auto &im : bank->data.images) {
            if (!ids.insert(im.idx).second) {
                error = "Duplicate image IDs: repair the BDD before editing.";
                return false;
            }
            BddImageMetadata m = {};
            m.idx = im.idx;
            bank->metadata.push_back(m);
            bank->default_palettes.push_back(0);
        }
        bdd_metadata_load_records(bdd.u8string().c_str(), bank->metadata.data(),
                                  (int)bank->metadata.size());
        {
            std::ifstream meta(fs::path(bdd.u8string() + ".meta"), std::ios::binary);
            bank->original_metadata.assign(std::istreambuf_iterator<char>(meta), {});
            bank->original_metadata_count = bank->metadata.size();
        }
        for (size_t i = 0; i < bank->data.images.size(); i++)
            for (const auto &o : loaded.bdb.objects)
                if (o.ii == bank->data.images[i].idx) {
                    bank->default_palettes[i] = o.fl;
                    break;
                }
        d.state_.assets = bank;
        d.state_.has_bdb = loaded.has_bdb != 0;
        d.state_.name = loaded.bdb.name[0] ? loaded.bdb.name : input.stem().u8string();
        d.state_.header = loaded.bdb.header;
        d.state_.world_w = loaded.bdb.world_w;
        d.state_.world_h = loaded.bdb.world_h;
        d.state_.depth = loaded.bdb.max_depth;
        for (const auto &m : loaded.bdb.modules) {
            if (!m.parsed || m.x2 < m.x1 || m.y2 < m.y1) {
                error = "Invalid source module. Repair it in the specialist editor before opening.";
                return false;
            }
            Plane p;
            p.source = m;
            p.name = m.name;
            p.x = m.x1;
            p.y = m.y1;
            p.rank = (int)d.state_.planes.size();
            d.state_.planes.push_back(p);
        }
        for (const auto &o : loaded.bdb.objects) {
            Placement p;
            p.id = d.next_id_++;
            p.object = o;
            const auto *im = d.image(o.ii);
            if (im)
                p.plane = bdd_core_find_fitting_module(loaded.bdb.modules.data(),
                                                       (int)loaded.bdb.modules.size(), o.depth,
                                                       o.sy, im->w, im->h, nullptr);
            d.state_.objects.push_back(p);
        }
        d.path_ = (loaded.has_bdb ? bdb : bdd).u8string();
        fs::path layout = input;
        layout.replace_extension(".bddstudio");
        fs::path journal = input;
        journal.replace_extension(".bddstudio-saving");
        if (fs::exists(journal)) {
            error = "An interrupted save was found: " + journal.u8string() +
                    ". Restore the .studio-backup files listed there before opening.";
            return false;
        }
        if (fs::exists(layout)) {
            std::ifstream in(layout);
            std::string tag;
            int version = 0;
            uint64_t bh = 0, dh = 0;
            in >> tag >> version >> bh >> dh;
            if (tag != "BDDSTUDIO" || version < 1 || version > 4) {
                error = "Unsupported or damaged studio layout: " + layout.u8string();
                return false;
            }
            if (bh != (loaded.has_bdb ? file_hash(bdb) : 0) || dh != file_hash(bdd)) {
                d.notice_ = "Saved layout belongs to different BDB/BDD contents. Source positions "
                            "are shown; review before saving.";
            } else {
                while (in >> tag) {
                    if (tag == "backdrop" && version >= 3) {
                        in >> d.state_.backdrop;
                        if (d.state_.backdrop < -1 || d.state_.backdrop > 32767) {
                            error = "Invalid stage backdrop color."; return false;
                        }
                    } else if (tag == "profile" && version >= 2) {
                        in >> d.state_.runtime_profile;
                        if (d.state_.runtime_profile != "mk3cave") {
                            error = "Unsupported custom runtime profile.";
                            return false;
                        }
                    } else if (tag == "source-shift" && version >= 2) {
                        size_t i = 0;
                        int dx = 0;
                        in >> i >> dx;
                        if (i >= d.state_.objects.size() || (dx != 0 && dx != -93)) {
                            error = "Invalid custom source shift.";
                            return false;
                        }
                        d.state_.objects[i].runtime_dx = dx;
                    } else if (tag == "camera")
                        in >> d.state_.start_x >> d.state_.start_y >> d.state_.ground;
                    else if (tag == "plane") {
                        size_t i = 0;
                        Plane p;
                        std::string source;
                        in >> i >> std::quoted(source) >> std::quoted(p.name) >> p.x >> p.y >>
                            p.scroll >> p.rank >> p.bound >> p.hidden >> p.locked;
                        if (i >= d.state_.planes.size() ||
                            source != d.state_.planes[i].source.name || !std::isfinite(p.scroll) ||
                            std::abs(p.scroll) > 16) {
                            error = "Invalid plane in studio layout.";
                            return false;
                        }
                        p.source = d.state_.planes[i].source;
                        d.state_.planes[i] = p;
                    } else if (tag == "asset") {
                        size_t i = 0;
                        int palette = 0;
                        in >> i >> palette;
                        if (i >= bank->default_palettes.size() || palette < 0 ||
                            palette >= (int)bank->data.palettes.size()) {
                            error = "Invalid asset palette in studio layout.";
                            return false;
                        }
                        bank->default_palettes[i] = palette;
                    } else if (tag == "object") {
                        size_t i = 0;
                        bool hidden = false, locked = false;
                        in >> i >> hidden >> locked;
                        if (i >= d.state_.objects.size()) {
                            error = "Invalid object in studio layout.";
                            return false;
                        }
                        d.state_.objects[i].hidden = hidden;
                        d.state_.objects[i].locked = locked;
                    } else if (tag == "group" && version >= 4) {
                        ArtworkGroup g;
                        size_t count = 0;
                        in >> std::quoted(g.name) >> g.width >> g.height >> count;
                        if (!in || g.name.empty() || g.name.size() > 48 || g.width <= 0 || g.height <= 0 ||
                            g.width > 100000 || g.height > 100000 || count == 0 ||
                            count > (size_t)kMaxGroupItems || d.state_.groups.size() >= (size_t)kMaxGroups) {
                            error = "Invalid artwork group in studio layout.";
                            return false;
                        }
                        for (size_t k = 0; k < count; ++k) {
                            GroupItem item;
                            in >> item.image >> item.palette >> item.plane >> item.x >> item.y >>
                                item.flip_x >> item.flip_y >> item.attributes;
                            bool known = std::any_of(bank->data.images.begin(), bank->data.images.end(),
                                                     [&](const BddCoreImage &im) { return im.idx == item.image; });
                            if (!in || !known || item.palette < 0 ||
                                item.palette >= (int)bank->data.palettes.size() || item.plane < -1 ||
                                item.plane >= (int)d.state_.planes.size() || item.attributes < 0 ||
                                item.attributes > 0xffff) {
                                error = "Invalid artwork group item in studio layout.";
                                return false;
                            }
                            g.items.push_back(item);
                        }
                        d.state_.groups.push_back(std::move(g));
                    } else {
                        error = "Unknown record in studio layout: " + tag;
                        return false;
                    }
                    if (!in) {
                        error = "Truncated studio layout.";
                        return false;
                    }
                }
                d.has_layout_ = true;
            }
        }
        for (const auto &p : d.state_.objects)
            if (p.runtime_dx && d.state_.runtime_profile != "mk3cave") {
                error = "Source shifts require a custom runtime profile.";
                return false;
            }
        *this = std::move(d);
        return true;
    } catch (const std::exception &e) {
        error = e.what();
        return false;
    }
}

const Placement *Document::object(ObjectId id) const {
    for (const auto &p : state_.objects)
        if (p.id == id)
            return &p;
    return nullptr;
}
const BddCoreImage *Document::image(int id, size_t *slot) const {
    if (!state_.assets)
        return nullptr;
    for (size_t i = 0; i < state_.assets->data.images.size(); ++i)
        if (state_.assets->data.images[i].idx == id) {
            if (slot)
                *slot = i;
            return &state_.assets->data.images[i];
        }
    return nullptr;
}
bool Document::editable(const Placement &p) const {
    return !p.locked && !(p.plane >= 0 && p.plane < (int)state_.planes.size() &&
                         state_.planes[p.plane].locked);
}
std::vector<SceneItem> Document::scene(Point camera, bool source, int solo) const {
    return scene_items(state_, camera, source, solo);
}
std::vector<SceneItem> scene_items(const State &state_, Point camera, bool source, int solo) {
    std::vector<SceneItem> result;
    if (!state_.assets)
        return result;
    for (size_t i = 0; i < state_.objects.size(); ++i) {
        const auto &p = state_.objects[i];
        const Plane *plane = p.plane >= 0 && p.plane < (int)state_.planes.size() ? &state_.planes[p.plane] : nullptr;
        if (p.hidden || (plane && plane->hidden) || (solo >= 0 && p.plane != solo))
            continue;
        size_t slot = 0;
        const BddCoreImage *im = nullptr;
        for (; slot < state_.assets->data.images.size(); slot++)
            if (state_.assets->data.images[slot].idx == p.object.ii) {
                im = &state_.assets->data.images[slot];
                break;
            }
        if (!im)
            continue;
        SceneItem item;
        item.id = p.id;
        item.object_index = i;
        item.image_slot = slot;
        item.palette = p.object.fl;
        item.locked = p.locked || (plane && plane->locked);
        item.hflip = (p.object.wx & 0x10) != 0;
        item.vflip = (p.object.wx & 0x20) != 0;
        item.rank = plane ? plane->rank : 10000;
        double x = p.object.depth, y = p.object.sy;
        if (!source) {
            x += p.runtime_dx;
            if (plane) {
                x += plane->x - plane->source.x1;
                y += plane->y - plane->source.y1;
            }
            x -= camera.x * (plane ? plane->scroll : 1.0);
            y -= camera.y;
        }
        item.rect = {x, y, (double)im->w, (double)im->h};
        result.push_back(item);
    }
    std::stable_sort(result.begin(), result.end(), [&](const SceneItem &a, const SceneItem &b) {
        if (!source && a.rank != b.rank)
            return a.rank < b.rank;
        const auto &x = state_.objects[a.object_index].object;
        const auto &y = state_.objects[b.object_index].object;
        if ((x.wx >> 8) != (y.wx >> 8))
            return (x.wx >> 8) < (y.wx >> 8);
        return x.order < y.order;
    });
    return result;
}
ObjectId Document::pick(Point pt, Point camera, bool source, int solo) const {
    auto items = scene(camera, source, solo);
    for (auto it = items.rbegin(); it != items.rend(); ++it) {
        if (it->locked || !it->rect.contains(pt))
            continue;
        const auto &im = state_.assets->data.images[it->image_slot];
        int x = (int)std::floor(pt.x - it->rect.x), y = (int)std::floor(pt.y - it->rect.y);
        if (it->hflip)
            x = im.w - 1 - x;
        if (it->vflip)
            y = im.h - 1 - y;
        if (im.pix[(size_t)y * im.w + x])
            return it->id;
    }
    return 0;
}
Rect Document::bounds(bool source) const {
    auto items = scene({}, source);
    if (items.empty())
        return {0, 0, 400, 254};
    double x1 = items[0].rect.x, y1 = items[0].rect.y, x2 = x1, y2 = y1;
    for (const auto &p : items) {
        x1 = std::min(x1, p.rect.x);
        y1 = std::min(y1, p.rect.y);
        x2 = std::max(x2, p.rect.x + p.rect.w);
        y2 = std::max(y2, p.rect.y + p.rect.h);
    }
    return {x1, y1, x2 - x1, y2 - y1};
}
void Document::seed_runtime(const std::vector<Plane> &planes, int x, int y, int ground, int backdrop) {
    if (has_layout_ || !notice_.empty() || dirty() || active_)
        return;
    for (auto &p : state_.planes)
        for (const auto &runtime : planes)
            if (lower(p.source.name) == lower(runtime.source.name)) {
                p.x = runtime.x;
                p.y = runtime.y;
                p.scroll = runtime.scroll;
                p.rank = runtime.rank;
                p.bound = true;
            }
    state_.start_x = x;
    state_.start_y = y;
    state_.ground = ground;
    if (backdrop >= 0 && backdrop <= 32767) state_.backdrop = backdrop;
}
void Document::seed_custom_runtime(const std::vector<Plane> &planes, int x, int y, int ground,
                                   const std::vector<int> &dx, const std::string &profile) {
    if (has_layout_ || !notice_.empty() || dirty() || active_ || dx.size() != state_.objects.size())
        return;
    seed_runtime(planes, x, y, ground);
    state_.runtime_profile = profile;
    for (size_t i = 0; i < dx.size(); ++i)
        state_.objects[i].runtime_dx = dx[i];
    for (size_t i = 0; i < planes.size(); ++i)
        state_.planes[i].locked = planes[i].locked;
}
void Document::begin(const std::string &label) {
    if (active_)
        cancel();
    before_ = state_;
    label_ = label;
    active_ = true;
    changed_ = false;
}
void Document::touch() { changed_ = true; }
void Document::commit() {
    if (!active_)
        return;
    if (changed_) {
        state_.revision = next_revision_++;
        history_.resize(cursor_);
        history_.push_back({label_, before_, state_});
        cursor_++;
        if (history_.size() > 64) {
            history_.erase(history_.begin());
            cursor_--;
        }
    }
    before_ = {};
    active_ = changed_ = false;
}
void Document::cancel() {
    if (active_)
        state_ = before_;
    before_ = {};
    active_ = changed_ = false;
}
bool Document::undo() {
    cancel();
    if (!cursor_)
        return false;
    state_ = history_[--cursor_].before;
    return true;
}
bool Document::redo() {
    cancel();
    if (cursor_ >= history_.size())
        return false;
    state_ = history_[cursor_++].after;
    return true;
}
const char *Document::undo_label() const {
    return cursor_ ? history_[cursor_ - 1].label.c_str() : nullptr;
}
const char *Document::redo_label() const {
    return cursor_ < history_.size() ? history_[cursor_].label.c_str() : nullptr;
}
bool Document::preview_move(const std::vector<ObjectId> &ids, int dx, int dy) {
    if (!active_)
        return false;
    state_ = before_;
    changed_ = false;
    if (!dx && !dy)
        return false;
    for (auto &p : state_.objects)
        if (editable(p) && selected(ids, p.id)) {
            p.object.depth = std::clamp(p.object.depth + dx, -100000, 100000);
            p.object.sy = std::clamp(p.object.sy + dy, -100000, 100000);
            touch();
        }
    return changed_;
}
bool Document::preview_plane(int i, int dx, int dy) {
    if (!active_ || i < 0 || i >= (int)state_.planes.size())
        return false;
    state_ = before_;
    changed_ = false;
    auto &p = state_.planes[i];
    if (p.locked || (!dx && !dy))
        return false;
    p.x = std::clamp(p.x + dx, -100000, 100000);
    p.y = std::clamp(p.y + dy, -100000, 100000);
    touch();
    return true;
}
bool Document::move(const std::vector<ObjectId> &ids, int dx, int dy) {
    begin("Move artwork");
    bool ok = preview_move(ids, dx, dy);
    commit();
    return ok;
}
bool Document::set_object(ObjectId id, int x, int y, int palette, bool fx, bool fy) {
    const auto *cur = object(id);
    if (!cur || !editable(*cur) || palette < 0 ||
        palette >= (int)state_.assets->data.palettes.size())
        return false;
    begin("Edit artwork");
    for (auto &p : state_.objects)
        if (p.id == id) {
            const auto *plane = p.plane >= 0 ? &state_.planes[p.plane] : nullptr;
            auto &o = p.object;
            o.depth = std::clamp(x, -100000, 100000) + (plane ? plane->source.x1 : 0);
            o.sy = std::clamp(y, -100000, 100000) + (plane ? plane->source.y1 : 0);
            o.fl = palette;
            o.wx = (o.wx & ~0x30) | (fx ? 0x10 : 0) | (fy ? 0x20 : 0);
            touch();
        }
    commit();
    return true;
}
// Expand the module at both ends without changing the stage transform of any placement.
// Overlaps are repacked by export_stage. Custom layouts have fixed source rectangles.
bool Document::include_in_plane(const Placement &p, const BddCoreImage &im) {
    auto &plane = state_.planes[p.plane];
    auto &m = plane.source;
    if (bdd_core_object_fits_module(&p.object, &m, im.w, im.h)) return true;
    if (!state_.runtime_profile.empty()) return false;
    int x1 = std::min(m.x1, p.object.depth), y1 = std::min(m.y1, p.object.sy);
    plane.x += x1 - m.x1;
    plane.y += y1 - m.y1;
    m.x1 = x1; m.y1 = y1;
    m.x2 = std::max(m.x2, p.object.depth + im.w - 1);
    m.y2 = std::max(m.y2, p.object.sy + im.h - 1);
    touch();
    return true;
}
bool Document::assign_plane(const std::vector<ObjectId> &ids, int target) {
    if (active_ || target < 0 || target >= (int)state_.planes.size() || state_.planes[target].locked)
        return false;
    begin("Assign layer");
    auto &dest = state_.planes[target];
    for (auto &p : state_.objects)
        if (selected(ids, p.id)) {
            const auto *im = image(p.object.ii);
            if (!editable(p) || !im) { cancel(); return false; }
            if (p.plane != target) {
                if (p.plane >= 0 && p.plane < (int)state_.planes.size()) {
                    const auto &old = state_.planes[p.plane];
                    p.object.depth += old.x - old.source.x1;
                    p.object.sy += old.y - old.source.y1;
                }
                p.object.depth += dest.source.x1 - dest.x;
                p.object.sy += dest.source.y1 - dest.y;
                p.plane = target;
                touch();
            }
            if (!include_in_plane(p, *im)) { cancel(); return false; }
        }
    bool ok = changed_;
    commit();
    return ok;
}
bool Document::set_object_z(const std::vector<ObjectId> &ids, int z) {
    if (active_ || z < 0 || z > 255)
        return false;
    begin("Restack artwork");
    for (auto &p : state_.objects) {
        if (selected(ids, p.id) && editable(p) && ((p.object.wx >> 8) & 0xff) != z) {
            p.object.wx = (p.object.wx & ~0xff00) | (z << 8);
            touch();
        }
    }
    bool changed = changed_;
    commit();
    return changed;
}
std::vector<ObjectId> Document::duplicate(const std::vector<ObjectId> &ids, int dx, int dy) {
    std::vector<Placement> copies;
    std::vector<ObjectId> result;
    int order = 0;
    for (const auto &p : state_.objects)
        order = std::max(order, p.object.order + 1);
    for (auto p : state_.objects)
        if (selected(ids, p.id) && editable(p)) {
            if (state_.objects.size() + copies.size() >= BDD_CORE_MAX_OBJECTS)
                break;
            p.id = next_id_++;
            p.object.depth += dx;
            p.object.sy += dy;
            p.object.order = order++;
            copies.push_back(p);
            result.push_back(p.id);
        }
    if (!copies.empty()) {
        begin("Duplicate artwork");
        state_.objects.insert(state_.objects.end(), copies.begin(), copies.end());
        touch();
        commit();
    }
    return result;
}
bool Document::erase(const std::vector<ObjectId> &ids) {
    if (active_ || ids.empty())
        return false;
    begin("Remove placements");
    size_t n = state_.objects.size();
    state_.objects.erase(
        std::remove_if(state_.objects.begin(), state_.objects.end(),
                       [&](const Placement &p) { return editable(p) && selected(ids, p.id); }),
        state_.objects.end());
    if (n != state_.objects.size())
        touch();
    bool ok = changed_;
    commit();
    return ok;
}
bool Document::erase_assets(const std::vector<int> &image_ids, bool remove_placements,
                            std::string &error) {
    error.clear();
    if (active_ || !state_.assets || image_ids.empty()) {
        error = "Finish the current edit and select artwork to delete.";
        return false;
    }
    const std::set<int> ids(image_ids.begin(), image_ids.end());
    std::set<int> found;
    for (const auto &im : state_.assets->data.images)
        if (ids.count(im.idx) && !found.insert(im.idx).second) {
            error = "Duplicate image IDs make this selection ambiguous.";
            return false;
        }
    if (found != ids) { error = "The selected artwork has changed."; return false; }
    for (const auto &group : state_.groups)
        for (const auto &item : group.items)
            if (ids.count(item.image)) {
                error = "Artwork is used by saved group: " + group.name + ". Remove the group first.";
                return false;
            }
    for (const auto &p : state_.objects)
        if (ids.count(p.object.ii) && (!remove_placements || !editable(p))) {
            error = remove_placements ? "Unlock all affected placements and layers first."
                                      : "Artwork is still placed on the stage.";
            return false;
        }

    auto bank = std::make_shared<AssetBank>(*state_.assets);
    auto &images = bank->data.images;
    // Preserve image IDs. Only slot-indexed companion tables move with the surviving images.
    for (size_t i = images.size(); i-- > 0;) {
        if (!ids.count(images[i].idx)) continue;
        images.erase(images.begin() + i);
        if (i < bank->default_palettes.size()) bank->default_palettes.erase(bank->default_palettes.begin() + i);
        if (i < bank->metadata.size()) bank->metadata.erase(bank->metadata.begin() + i);
        if (i < bank->original_metadata_count) --bank->original_metadata_count;
    }
    // Keep unknown records and line endings, but prevent deleted metadata from
    // resurfacing if an import reuses the same numeric ID.
    const auto &raw = bank->original_metadata;
    std::string retained;
    for (size_t start = 0; start < raw.size();) {
        size_t end = raw.find('\n', start);
        end = end == std::string::npos ? raw.size() : end + 1;
        unsigned id = 0;
        if (raw.compare(start, 4, "IMG\t") != 0 ||
            std::sscanf(raw.c_str() + start + 4, "%x", &id) != 1 || !ids.count((int)id))
            retained.append(raw, start, end - start);
        start = end;
    }
    bank->original_metadata = std::move(retained);
    begin("Delete assets");
    state_.objects.erase(std::remove_if(state_.objects.begin(), state_.objects.end(),
        [&](const Placement &p) { return ids.count(p.object.ii) != 0; }), state_.objects.end());
    state_.assets = bank;
    touch();
    commit();
    return true;
}
ObjectId Document::place(int image_id, int palette, int plane, Point pos) {
    const auto *art = image(image_id);
    if (!art || plane < 0 || plane >= (int)state_.planes.size() ||
        state_.planes[plane].locked || state_.objects.size() >= BDD_CORE_MAX_OBJECTS)
        return 0;
    if (palette < 0 || palette >= (int)state_.assets->data.palettes.size())
        return 0;
    begin("Place artwork");
    const auto &layer = state_.planes[plane];
    Placement p;
    p.id = next_id_++;
    p.plane = plane;
    p.object.ii = image_id;
    p.object.fl = palette;
    p.object.wx = 0x4000;
    p.object.depth = (int)std::round(pos.x) - layer.x + layer.source.x1;
    p.object.sy = (int)std::round(pos.y) - layer.y + layer.source.y1;
    for (const auto &o : state_.objects)
        p.object.order = std::max(p.object.order, o.object.order + 1);
    if (!include_in_plane(p, *art)) { cancel(); return 0; }
    state_.objects.push_back(p);
    state_.has_bdb = true;
    touch();
    commit();
    return p.id;
}
bool Document::set_plane(int i, const std::string &name, int x, int y, double scroll) {
    if (i < 0 || i >= (int)state_.planes.size() || state_.planes[i].locked ||
        !std::isfinite(scroll))
        return false;
    begin("Edit layer");
    auto &p = state_.planes[i];
    p.name = name.substr(0, 63);
    p.x = std::clamp(x, -100000, 100000);
    p.y = std::clamp(y, -100000, 100000);
    p.scroll = std::clamp(scroll, -16.0, 16.0);
    touch();
    commit();
    return true;
}
bool Document::set_plane_flags(int i, bool hidden, bool locked) {
    if (i < 0 || i >= (int)state_.planes.size())
        return false;
    begin("Layer visibility / lock");
    state_.planes[i].hidden = hidden;
    state_.planes[i].locked = locked;
    touch();
    commit();
    return true;
}
bool Document::reorder_plane(int i, int direction) {
    int from = plane_stack_position(i);
    return from >= 0 && set_plane_stack_position(i, from + direction);
}
int Document::plane_stack_position(int i) const {
    if (i < 0 || i >= (int)state_.planes.size())
        return -1;
    int position = 0;
    for (int j = 0; j < (int)state_.planes.size(); ++j)
        if (std::tie(state_.planes[j].rank, j) < std::tie(state_.planes[i].rank, i))
            ++position;
    return position;
}
bool Document::set_plane_stack_position(int i, int to) {
    if (active_ || i < 0 || i >= (int)state_.planes.size() || state_.planes[i].locked ||
        to < 0 || to >= (int)state_.planes.size())
        return false;
    std::vector<int> order;
    for (size_t j = 0; j < state_.planes.size(); j++)
        order.push_back((int)j);
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return state_.planes[a].rank < state_.planes[b].rank; });
    auto from = std::find(order.begin(), order.end(), i);
    if (from == order.begin() + to)
        return false;
    begin("Reorder layer");
    order.erase(from);
    order.insert(order.begin() + to, i);
    for (size_t j = 0; j < order.size(); j++)
        state_.planes[order[j]].rank = (int)j;
    touch();
    commit();
    return true;
}
int Document::add_plane(int duplicate_from) {
    if (active_ || duplicate_from < -1 || duplicate_from >= (int)state_.planes.size() ||
        state_.planes.size() >= BDD_CORE_MAX_MODULES)
        return -1;
    const bool duplicate = duplicate_from >= 0;
    std::vector<Placement> copies;
    int order = 0;
    if (duplicate) {
        if (!state_.runtime_profile.empty() || state_.planes[duplicate_from].locked ||
            state_.planes.size() >= BDD_CORE_MK2_LOAD2_MAX_MODULES) return -1;
        for (const auto &item : state_.objects) {
            order = std::max(order, item.object.order + 1);
            if (item.plane == duplicate_from) copies.push_back(item);
        }
        if (copies.size() + state_.objects.size() > BDD_CORE_MAX_OBJECTS) return -1;
    }
    begin(duplicate ? "Duplicate layer" : "Add layer");
    Plane p;
    int i = (int)state_.planes.size();
    p.rank = i;
    std::set<std::string> names;
    for (auto &old : state_.planes)
        names.insert(lower(old.source.name));
    int n = i + 1;
    do {
        std::snprintf(p.source.name, sizeof p.source.name, "LAYER%d", n++);
    } while (names.count(lower(p.source.name)));
    p.name = p.source.name;
    p.source.parsed = 1;
    p.source.x2 = 399;
    p.source.y1 = (i + 1) * 512;
    p.source.y2 = p.source.y1 + 253;
    if (duplicate) {
        const auto &src = state_.planes[duplicate_from];
        p.x = src.x; p.y = src.y; p.scroll = src.scroll;
        p.hidden = src.hidden;
        p.source.x1 = src.source.x1; p.source.x2 = src.source.x2;
        for (const auto &layer : state_.planes)
            p.source.y1 = std::max(p.source.y1, layer.source.y2 + 1);
        const int dy = p.source.y1 - src.source.y1;
        p.source.y2 = src.source.y2 + dy;
        for (int suffix = 1;; ++suffix) {
            p.name = src.name.substr(0, 48) + " copy";
            if (suffix > 1) p.name += " " + std::to_string(suffix);
            if (std::none_of(state_.planes.begin(), state_.planes.end(),
                [&](const Plane &other) { return lower(other.name) == lower(p.name); })) break;
        }
        for (auto &item : copies) {
            item.id = next_id_++;
            item.plane = i;
            item.object.order = order++;
            item.object.sy += dy;
            item.runtime_dx = 0;
            state_.objects.push_back(item);
        }
    }
    state_.planes.push_back(p);
    state_.has_bdb = true;
    touch();
    commit();
    return i;
}
bool Document::set_start(int x, int y, int ground) {
    begin("Set camera start");
    state_.start_x = x;
    state_.start_y = y;
    state_.ground = ground;
    touch();
    commit();
    return true;
}
bool Document::arrange(const std::vector<ObjectId> &ids, ArrangeMode mode, std::string &error) {
    error.clear();
    if (active_) { error = "Finish the current edit before arranging artwork."; return false; }
    std::vector<SceneItem> items;
    for (const auto &item : scene()) if (selected(ids, item.id)) items.push_back(item);
    const bool distribute = mode == ArrangeMode::DistributeX || mode == ArrangeMode::DistributeY;
    const bool mirror = mode == ArrangeMode::MirrorX || mode == ArrangeMode::MirrorY;
    if (items.size() < (distribute ? 3u : mirror ? 1u : 2u)) {
        error = distribute ? "Select at least three visible placements to distribute." :
                mirror ? "Select at least one visible placement to mirror." :
                         "Select at least two visible placements to align.";
        return false;
    }
    for (const auto &item : items) {
        const auto *p = object(item.id);
        if (!p || !editable(*p)) { error = "Unlock every selected placement and layer before arranging."; return false; }
    }
    std::map<ObjectId, std::pair<int, int>> delta;
    if (!distribute) {
        double left = items.front().rect.x, top = items.front().rect.y;
        double right = left + items.front().rect.w, bottom = top + items.front().rect.h;
        for (const auto &item : items) {
            left = std::min(left, item.rect.x); top = std::min(top, item.rect.y);
            right = std::max(right, item.rect.x + item.rect.w);
            bottom = std::max(bottom, item.rect.y + item.rect.h);
        }
        for (const auto &item : items) {
            double x = item.rect.x, y = item.rect.y;
            if (mode == ArrangeMode::Left) x = left;
            else if (mode == ArrangeMode::CenterX) x = (left + right - item.rect.w) * .5;
            else if (mode == ArrangeMode::Right) x = right - item.rect.w;
            else if (mode == ArrangeMode::Top) y = top;
            else if (mode == ArrangeMode::CenterY) y = (top + bottom - item.rect.h) * .5;
            else if (mode == ArrangeMode::Bottom) y = bottom - item.rect.h;
            else if (mode == ArrangeMode::MirrorX) x = left + right - item.rect.x - item.rect.w;
            else if (mode == ArrangeMode::MirrorY) y = top + bottom - item.rect.y - item.rect.h;
            delta[item.id] = {(int)std::llround(x - item.rect.x), (int)std::llround(y - item.rect.y)};
        }
    } else {
        bool horizontal = mode == ArrangeMode::DistributeX;
        std::stable_sort(items.begin(), items.end(), [&](const SceneItem &a, const SceneItem &b) {
            return horizontal ? std::tie(a.rect.x, a.id) < std::tie(b.rect.x, b.id) :
                                std::tie(a.rect.y, a.id) < std::tie(b.rect.y, b.id);
        });
        double first = horizontal ? items.front().rect.x : items.front().rect.y;
        double end = horizontal ? items.back().rect.x + items.back().rect.w : items.back().rect.y + items.back().rect.h;
        double occupied = 0;
        for (const auto &item : items) occupied += horizontal ? item.rect.w : item.rect.h;
        double gap = (end - first - occupied) / double(items.size() - 1), cursor = first;
        for (const auto &item : items) {
            int dx = 0, dy = 0;
            if (horizontal) { dx = (int)std::llround(cursor - item.rect.x); cursor += item.rect.w + gap; }
            else { dy = (int)std::llround(cursor - item.rect.y); cursor += item.rect.h + gap; }
            delta[item.id] = {dx, dy};
        }
    }
    begin(distribute ? "Distribute artwork" : mirror ? "Mirror artwork group" : "Align artwork");
    for (auto &p : state_.objects) if (auto found = delta.find(p.id); found != delta.end()) {
        p.object.depth = std::clamp(p.object.depth + found->second.first, -100000, 100000);
        p.object.sy = std::clamp(p.object.sy + found->second.second, -100000, 100000);
        if (mode == ArrangeMode::MirrorX) p.object.wx ^= 0x10;
        if (mode == ArrangeMode::MirrorY) p.object.wx ^= 0x20;
        if (found->second.first || found->second.second || mirror) touch();
    }
    bool changed = changed_; commit();
    if (!changed) error = "The selected placements are already arranged that way.";
    return changed;
}
bool Document::set_backdrop(int rgb555) {
    if (active_ || rgb555 < -1 || rgb555 > 32767) return false;
    if (state_.backdrop == rgb555) return true;
    begin("Change stage background"); state_.backdrop = rgb555; touch(); commit(); return true;
}

bool Document::apply_mk3_layout(const Mk3Layout &layout, std::string &error) {
    if (!layout.valid() || active_ || !state_.runtime_profile.empty() ||
        layout.revision != state_.revision || layout.assets != state_.assets ||
        std::abs((int64_t)layout.start_x) > 100000 || std::abs((int64_t)layout.start_y) > 100000 ||
        std::abs((int64_t)layout.ground) > 100000 || layout.backdrop < -1 || layout.backdrop > 32767) {
        error = "The layout review is unavailable or stale. Load the definition again."; return false;
    }
    auto after = state_;
    for (const auto &runtime : layout.planes) {
        auto found = std::find_if(after.planes.begin(), after.planes.end(), [&](const Plane &p) { return lower(p.source.name) == lower(runtime.source.name); });
        if (found == after.planes.end() || !std::isfinite(runtime.scroll) || std::abs(runtime.scroll) > 16 ||
            std::abs((int64_t)runtime.x) > 100000 || std::abs((int64_t)runtime.y) > 100000) {
            error = "Invalid runtime layer in layout review."; return false;
        }
        found->x = runtime.x; found->y = runtime.y; found->scroll = runtime.scroll;
        found->rank = runtime.rank; found->bound = true;
    }
    after.start_x = layout.start_x; after.start_y = layout.start_y; after.ground = layout.ground;
    after.backdrop = layout.backdrop;
    begin("Load MK3 game layout"); state_ = std::move(after); touch(); commit(); error.clear(); return true;
}

bool Document::import_rgba(const std::string &name, int w, int h, const uint8_t *rgba,
                           std::string &error, int &id) {
    AssetBank input;
    if (!make_raster_asset(name, w, h, rgba, input, error)) return false;
    std::vector<int> ids;
    if (!import_assets(input, false, error, ids)) return false;
    id = ids.front();
    return true;
}

bool Document::apply_optimization(const OptimizationPlan &plan, std::string &error) {
    if (active_ || plan.before.revision != state_.revision || plan.before.assets != state_.assets) {
        error = "The document changed since analysis. Scan again before applying.";
        return false;
    }
    if (!plan.verified || plan.changes.empty() || !verify_optimization(plan, error)) {
        if (error.empty())
            error = "No verified optimization to apply.";
        return false;
    }
    begin("Optimize stage losslessly");
    state_ = plan.after;
    for (const auto &object : state_.objects)
        next_id_ = std::max(next_id_, object.id + 1);
    touch();
    commit();
    return true;
}

bool Document::apply_palette_consolidation(const PaletteConsolidation &plan,
                                           bool runtime_slots_reviewed, std::string &error) {
    if (active_ || plan.before.revision != state_.revision || plan.before.assets != state_.assets) {
        error = "The document changed. Review palettes again before applying.";
        return false;
    }
    if (!runtime_slots_reviewed) {
        error = "Confirm palette slot and runtime cycling references were reviewed.";
        return false;
    }
    if (!plan.verified || plan.merges.empty() || !verify_palette_consolidation(plan, error)) {
        if (error.empty()) error = "No verified exact palette merges are available.";
        return false;
    }
    begin("Consolidate exact palettes");
    state_ = plan.after;
    touch();
    commit();
    error.clear();
    return true;
}

bool Document::apply_pattern(const PatternPlan &plan, std::string &error) {
    if (active_ || plan.before.revision != state_.revision || plan.before.assets != state_.assets) {
        error = "The document changed. Preview the pattern again before applying.";
        return false;
    }
    if (!plan.valid || !verify_pattern(plan, error)) {
        if (error.empty())
            error = "No valid pattern preview to apply.";
        return false;
    }
    begin("Repeat or mirror artwork");
    state_ = plan.packing.after;
    for (const auto &object : state_.objects)
        next_id_ = std::max(next_id_, object.id + 1);
    touch();
    commit();
    return true;
}

bool Document::apply_visibility(const VisibilityPlan &plan, bool gameplay_contract_confirmed,
                                std::string &error) {
    if (!gameplay_contract_confirmed) {
        error =
            "Confirm the camera limits and static layer behavior before applying visibility trims.";
        return false;
    }
    if (active_ || plan.before.revision != state_.revision || plan.before.assets != state_.assets) {
        error = "The document changed. Run visibility analysis again.";
        return false;
    }
    // Recompute against the live state as well, including runtime bindings seeded without an edit.
    auto current = plan;
    current.before = state_;
    if (!verify_visibility(current, error))
        return false;
    begin("Trim artwork within camera range");
    state_ = plan.after;
    touch();
    commit();
    return true;
}

BddCoreStage Document::export_stage(std::vector<Plane> &planes) const {
    BddCoreStage out;
    out.has_bdb = state_.has_bdb;
    out.has_bdd = 1;
    out.bdd = state_.assets->data;
    planes = state_.planes;
    bool pack = false;
    for (size_t i = 0; i < planes.size(); i++) {
        for (size_t j = i + 1; j < planes.size(); j++)
            if (overlaps(planes[i].source, planes[j].source))
                pack = true;
        for (const auto &p : state_.objects)
            if (p.plane == (int)i) {
                auto *im = image(p.object.ii);
                if (im && !bdd_core_object_fits_module(&p.object, &planes[i].source, im->w, im->h))
                    pack = true;
            }
    }
    std::vector<Point> delta(planes.size());
    if (pack && state_.runtime_profile.empty()) {
        int shelf = 0;
        for (size_t i = 0; i < planes.size(); i++) {
            auto &p = planes[i];
            int x1 = 0, y1 = 0, x2 = 1, y2 = 1;
            bool first = true;
            for (const auto &o : state_.objects)
                if (o.plane == (int)i) {
                    auto *im = image(o.object.ii);
                    if (!im)
                        continue;
                    int x = o.object.depth - p.source.x1, y = o.object.sy - p.source.y1;
                    if (first) {
                        x1 = x;
                        y1 = y;
                        x2 = x + im->w;
                        y2 = y + im->h;
                        first = false;
                    } else {
                        x1 = std::min(x1, x);
                        y1 = std::min(y1, y);
                        x2 = std::max(x2, x + im->w);
                        y2 = std::max(y2, y + im->h);
                    }
                }
            delta[i] = {(double)(-p.source.x1 - x1), (double)(shelf - p.source.y1 - y1)};
            p.x += x1;
            p.y += y1;
            p.source.x1 = 0;
            p.source.x2 = x2 - x1 - 1;
            p.source.y1 = shelf;
            p.source.y2 = shelf + y2 - y1 - 1;
            shelf = p.source.y2 + 65;
        }
    }
    for (auto &p : planes) {
        std::snprintf(p.source.line, sizeof p.source.line, "%s %d %d %d %d", p.source.name,
                      p.source.x1, p.source.x2, p.source.y1, p.source.y2);
        out.bdb.modules.push_back(p.source);
    }
    for (const auto &p : state_.objects) {
        auto o = p.object;
        if (p.plane >= 0) {
            o.depth += (int)delta[p.plane].x;
            o.sy += (int)delta[p.plane].y;
        }
        out.bdb.objects.push_back(o);
    }
    char header[256];
    std::snprintf(header, sizeof header, "%s %d %d %d %d %d %d", safe_name(state_.name).c_str(),
                  std::max(400, state_.world_w), std::max(254, state_.world_h), state_.depth,
                  (int)out.bdb.modules.size(), (int)out.bdd.palettes.size(),
                  (int)out.bdb.objects.size());
    out.bdb.header = header;
    return out;
}

bool Document::save_game_sources(const std::string &path, std::string &report,
                                 std::string &error) const {
    // A clean source write must not hide a known-invalid game export.
    for (const auto &issue : validate()) {
        if (issue.error) {
            error = "Game source export blocked: " + issue.message;
            return false;
        }
    }
    Document copy = *this;
    // Each module receives a constant translation during repacking, so sorting
    // source X here also sorts the generated X table within every module.
    std::stable_sort(copy.state_.objects.begin(), copy.state_.objects.end(),
                     [](const Placement &a, const Placement &b) {
                         return std::make_tuple(a.plane, a.object.depth, a.object.sy, a.object.order) <
                                std::make_tuple(b.plane, b.object.depth, b.object.sy, b.object.order);
                     });
    for (size_t i = 0; i < copy.state_.objects.size(); ++i)
        copy.state_.objects[i].object.order = (int)i;
    if (!copy.save(path, error, true)) return false;
    Document reopened;
    if (!reopened.load(path, error)) return false;
    if (!reopened.notice().empty()) { error = reopened.notice(); return false; }
    auto check = compare_runtime_order(state_, reopened.state());
    report = "Exported object tables sorted by X for runtime lookup.\n" + check.report;
    if (!check.checked || !check.equivalent) {
        error = "Game export did not preserve the edited runtime scene: " + check.error;
        return false;
    }
    return true;
}

bool Document::save(const std::string &path, std::string &error, bool recovery) {
    error.clear();
    if (state_.backdrop < -1 || state_.backdrop > 32767) {
        error = "Cannot save invalid stage backdrop color.";
        return false;
    }
    if (active_) {
        error = "Finish or cancel the current edit before saving.";
        return false;
    }
    try {
        // Saving maintains file integrity; it does not rewrite IDs, palette order or artwork.
        std::set<int> image_ids;
        for (const auto &im : state_.assets->data.images) {
            if (im.idx < 0 || im.idx > 65535 || !image_ids.insert(im.idx).second ||
                im.w < 1 || im.h < 1 || im.w > 4096 || im.h > 4096 ||
                im.pix.size() != size_t(im.w) * im.h) {
                error = "Cannot save invalid image dimensions, pixel storage or duplicate image IDs.";
                return false;
            }
        }
        fs::path base = fs::absolute(fs::u8path(path));
        fs::path bdb = companion(base, ".BDB"), bdd = companion(base, ".BDD");
        fs::path layout = base;
        layout.replace_extension(".bddstudio");
        fs::path journal = base;
        journal.replace_extension(".bddstudio-saving");
        if (fs::exists(journal)) {
            error = "Unfinished save exists: " + journal.u8string();
            return false;
        }
        if (!state_.has_bdb && fs::exists(bdb)) {
            error = "A BDB already uses that filename. Choose a different name for this standalone "
                    "BDD.";
            return false;
        }
        std::vector<Plane> planes;
        auto output = export_stage(planes);
        // Unassigned source objects may be preserved, but repacking must never change their
        // ownership silently.
        for (size_t i = 0; i < state_.objects.size(); i++) {
            const auto &p = state_.objects[i];
            const auto *im = image(p.object.ii);
            if (!im) {
                error = "A placement references a missing image.";
                return false;
            }
            if (p.object.fl < 0 || p.object.fl >= (int)state_.assets->data.palettes.size()) {
                error = "A placement references a missing palette.";
                return false;
            }
            int owner = bdd_core_find_fitting_module(
                output.bdb.modules.data(), (int)output.bdb.modules.size(),
                output.bdb.objects[i].depth, output.bdb.objects[i].sy, im->w, im->h, nullptr);
            if (owner != p.plane) {
                error = state_.runtime_profile.empty()
                    ? "Assign unassigned artwork to a layer before saving this layout."
                    : "Custom stage source coordinates must stay inside their original module rectangles. Move the layer to change its runtime position.";
                return false;
            }
        }
        struct File {
            fs::path target, temp, backup;
            bool existed = false, installed = false;
        };
        std::vector<File> files;
        auto add = [&](fs::path target) {
            files.push_back({target, fs::path(target.u8string() + ".studio-tmp"),
                             fs::path(target.u8string() + ".studio-backup"), fs::exists(target),
                             false});
        };
        if (output.has_bdb)
            add(bdb);
        add(bdd);
        add(layout);
        // Preserve opaque metadata records; append records only for newly imported images.
        add(fs::path(bdd.u8string() + ".meta"));
        for (const auto &f : files) {
            if (!fs::is_directory(f.target.parent_path())) {
                error = "Save folder does not exist.";
                return false;
            }
            if (f.existed &&
                (fs::status(f.target).permissions() & fs::perms::owner_write) == fs::perms::none) {
                error = "Read-only save target: " + f.target.u8string();
                return false;
            }
        }
        BddCoreSaveResult result;
        size_t index = 0;
        if (output.has_bdb) {
            std::vector<const char *> lines;
            for (const auto &p : output.bdb.modules)
                lines.push_back(p.line);
            if (!bdd_core_save_bdb(files[index++].temp.u8string().c_str(),
                                   output.bdb.header.c_str(), lines.data(), (int)lines.size(),
                                   output.bdb.objects.data(), (int)output.bdb.objects.size(),
                                   &result)) {
                error = result.error;
                return false;
            }
        }
        fs::path temp_bdd = files[index++].temp;
        if (!bdd_core_save_bdd(temp_bdd.u8string().c_str(), output.bdd.images.data(),
                               (int)output.bdd.images.size(), output.bdd.palettes.data(),
                               (int)output.bdd.palettes.size(), &result)) {
            error = result.error;
            return false;
        }
        {
            std::ofstream out(files[index++].temp, std::ios::trunc);
            out << "BDDSTUDIO "
                << (!state_.groups.empty() ? 4 : state_.backdrop >= 0 ? 3 : state_.runtime_profile.empty() ? 1 : 2) << ' '
                << (output.has_bdb ? file_hash(files[0].temp) : 0) << ' '
                << file_hash(temp_bdd) << '\n';
            if (!state_.runtime_profile.empty()) {
                out << "profile " << state_.runtime_profile << '\n';
                for (size_t i = 0; i < state_.objects.size(); ++i)
                    out << "source-shift " << i << ' ' << state_.objects[i].runtime_dx << '\n';
            }
            out << "camera " << state_.start_x << ' ' << state_.start_y << ' ' << state_.ground
                << '\n';
            if (state_.backdrop >= 0) out << "backdrop " << state_.backdrop << '\n';
            for (size_t i = 0; i < planes.size(); i++) {
                const auto &p = planes[i];
                out << "plane " << i << ' ' << std::quoted(p.source.name) << ' '
                    << std::quoted(p.name) << ' ' << p.x << ' ' << p.y << ' '
                    << std::setprecision(12) << p.scroll << ' ' << p.rank << ' ' << p.bound << ' '
                    << p.hidden << ' ' << p.locked << '\n';
            }
            for (size_t i = 0; i < state_.assets->default_palettes.size(); i++)
                out << "asset " << i << ' ' << state_.assets->default_palettes[i] << '\n';
            for (size_t i = 0; i < state_.objects.size(); i++)
                out << "object " << i << ' ' << state_.objects[i].hidden << ' '
                    << state_.objects[i].locked << '\n';
            for (const auto &g : state_.groups) {
                out << "group " << std::quoted(g.name) << ' ' << g.width << ' ' << g.height << ' '
                    << g.items.size();
                for (const auto &item : g.items)
                    out << ' ' << item.image << ' ' << item.palette << ' ' << item.plane << ' '
                        << item.x << ' ' << item.y << ' ' << item.flip_x << ' ' << item.flip_y << ' '
                        << item.attributes;
                out << '\n';
            }
            out.close();
            if (!out) {
                error = "Could not write studio layout.";
                return false;
            }
        }
        {
            std::ofstream out(files[index].temp, std::ios::binary | std::ios::trunc);
            if (state_.assets->original_metadata.empty())
                out << "# bddview image metadata v1\n";
            out << state_.assets->original_metadata;
            if (!state_.assets->original_metadata.empty() &&
                state_.assets->original_metadata.back() != '\n')
                out << '\n';
            for (size_t mi = state_.assets->original_metadata_count;
                 mi < state_.assets->metadata.size(); mi++) {
                auto m = state_.assets->metadata[mi];
                for (char *text : {m.label, m.source})
                    for (char *c = text; *c; c++)
                        if (*c == '\t' || *c == '\n' || *c == '\r')
                            *c = ' ';
                out << "IMG\t" << std::hex << m.idx << std::dec << '\t' << m.label << '\t'
                    << m.source << '\t' << m.anix << '\t' << m.aniy << '\t' << m.anix2 << '\t'
                    << m.aniy2 << '\t' << m.aniz2 << '\t' << m.frm << '\t' << m.opals << '\t'
                    << m.pttblnum << '\t' << m.lod_ref << '\n';
            }
            out.close();
            if (!out) {
                error = "Could not write image metadata.";
                return false;
            }
        }
        // Always read back the serialized pair before backups or replacement. This catches
        // format loss/truncation without adding another repair button to the UI.
        BddCoreBdd checked;
        if (!bdd_core_load_bdd(temp_bdd.u8string().c_str(), &checked)) {
            error = "Save verification failed: " + checked.error; return false;
        }
        if (checked.images.size() != output.bdd.images.size() || checked.palettes.size() != output.bdd.palettes.size()) {
            error = "Save verification failed: artwork or palette count changed."; return false;
        }
        for (size_t i = 0; i < checked.images.size(); ++i) {
            const auto &a = checked.images[i], &b = output.bdd.images[i];
            if (std::tie(a.idx, a.w, a.h, a.flags, a.pix) != std::tie(b.idx, b.w, b.h, b.flags, b.pix)) {
                error = "Save verification failed: image data changed."; return false;
            }
        }
        for (size_t i = 0; i < checked.palettes.size(); ++i) {
            const auto &a = checked.palettes[i], &b = output.bdd.palettes[i];
            if (a.count != b.count || std::string(a.name) != b.name) {
                error = "Save verification failed: palette name or size changed."; return false;
            }
            for (int c = 0; c < b.count; ++c) {
                uint32_t decoded = c ? bdd_core_rgb555_to_argb(b.rgb555[c]) : 0;
                uint16_t expected = decoded == b.argb[c] ? b.rgb555[c] : bdd_core_argb_to_rgb555(b.argb[c]);
                if (a.rgb555[c] != expected) { error = "Save verification failed: palette color changed."; return false; }
            }
        }
        if (output.has_bdb) {
            BddCoreBdb checked_layout;
            if (!bdd_core_load_bdb(files[0].temp.u8string().c_str(), &checked_layout)) {
                error = "Save verification failed: " + checked_layout.error; return false;
            }
            const auto &expected = output.bdb;
            if (checked_layout.objects.size() != expected.objects.size() ||
                checked_layout.modules.size() != expected.modules.size() || checked_layout.header != expected.header) {
                error = "Save verification failed: layout header or counts changed."; return false;
            }
            for (size_t i = 0; i < expected.objects.size(); ++i) {
                const auto &a = checked_layout.objects[i], &b = expected.objects[i];
                if (std::tie(a.wx, a.depth, a.sy, a.ii, a.fl) != std::tie(b.wx, b.depth, b.sy, b.ii, b.fl)) {
                    error = "Save verification failed: placement data changed."; return false;
                }
            }
            for (size_t i = 0; i < expected.modules.size(); ++i) {
                const auto &a = checked_layout.modules[i], &b = expected.modules[i];
                if (std::string(a.name) != b.name || std::tie(a.x1, a.x2, a.y1, a.y2) != std::tie(b.x1, b.x2, b.y1, b.y2)) {
                    error = "Save verification failed: module bounds changed."; return false;
                }
            }
        }
        // Prepare every file and every backup before replacing the first target.
        for (auto &f : files)
            if (f.existed)
                fs::copy_file(f.target, f.backup, fs::copy_options::overwrite_existing);
        {
            std::ofstream out(journal);
            out << "bddtool interrupted-save recovery. Restore each existing target from its "
                   "backup.\n";
            for (const auto &f : files)
                out << std::quoted(f.target.u8string()) << ' ' << f.existed << ' '
                    << std::quoted(f.backup.u8string()) << '\n';
            out.close();
            if (!out) {
                error = "Could not create save recovery journal.";
                return false;
            }
        }
        try {
            for (auto &f : files) {
                // portable rename requires a vacant destination on Windows; backups and journal
                // cover interruption.
                if (f.existed)
                    fs::remove(f.target);
                f.installed = true;
                fs::rename(f.temp, f.target);
            }
            fs::remove(journal);
        } catch (...) {
            bool restored = true;
            for (auto &f : files)
                if (f.installed) {
                    std::error_code ec;
                    if (f.existed)
                        fs::copy_file(f.backup, f.target, fs::copy_options::overwrite_existing, ec);
                    else
                        fs::remove(f.target, ec);
                    restored = restored && !ec;
                }
            if (restored) {
                std::error_code ec;
                fs::remove(journal, ec);
            }
            throw;
        }
        if (!recovery) {
            path_ = (output.has_bdb ? bdb : bdd).u8string();
            saved_revision_ = state_.revision;
            has_layout_ = true;
            notice_.clear();
        }
        return true;
    } catch (const std::exception &e) {
        error = e.what();
        return false;
    }
}


Document Document::demo() {
    Document d = empty();
    auto bank = std::make_shared<AssetBank>();
    BddCorePalette pal = {};
    std::snprintf(pal.name, sizeof pal.name, "COURTYARD");
    pal.count = 12;
    const uint32_t colors[] = {0,          0xff18232e, 0xff243744, 0xff344958,
                               0xff52636b, 0xff8b9691, 0xffcfbf92, 0xff997755,
                               0xff5a5948, 0xff425953, 0xff2b403e, 0xffc19157};
    for (int i = 0; i < 12; i++) {
        pal.rgb555[i] = bdd_core_argb_to_rgb555(colors[i]);
        pal.argb[i] = bdd_core_rgb555_to_argb(pal.rgb555[i]);
    }
    bank->data.palettes.push_back(pal);
    const int widths[] = {128, 48, 128}, heights[] = {160, 144, 48};
    const char *names[] = {"Stone wall", "Pillar", "Ground"};
    for (int k = 0; k < 3; k++) {
        BddCoreImage im;
        im.idx = k + 1;
        im.w = widths[k];
        im.h = heights[k];
        im.flags = 0;
        im.pix.resize((size_t)im.w * im.h);
        for (int y = 0; y < im.h; y++)
            for (int x = 0; x < im.w; x++) {
                int c = 0;
                if (k == 0)
                    c = (y % 24 == 0 || (x + (y / 24 % 2) * 32) % 64 == 0)
                            ? 1
                            : 2 + ((x / 64 + y / 24) % 2);
                if (k == 1) {
                    if (y < 12 || y > 132)
                        c = (x > 1 && x < 46) ? 5 : 0;
                    else if (x > 8 && x < 40)
                        c = x < 14 ? 6 : (x > 33 ? 3 : 4);
                }
                if (k == 2)
                    c = y < 4 ? 9 : (y < 8 ? 10 : ((x + y * 3) % 37 < 3 ? 7 : 8));
                im.pix[(size_t)y * im.w + x] = (uint8_t)c;
            }
        bank->data.images.push_back(im);
        BddImageMetadata m = {};
        m.idx = im.idx;
        std::snprintf(m.label, sizeof m.label, "%s", names[k]);
        bank->metadata.push_back(m);
        bank->default_palettes.push_back(0);
    }
    d.state_.assets = bank;
    d.state_.name = "COURTYARD";
    d.state_.planes.clear();
    for (int i = 0; i < 3; i++) {
        Plane p;
        p.name = i == 0 ? "Background" : i == 1 ? "Pillars" : "Ground";
        p.rank = i;
        p.scroll = i == 0 ? 0.5 : 1;
        p.source.parsed = 1;
        p.source.x2 = 1023;
        p.source.y1 = i * 512;
        p.source.y2 = p.source.y1 + 253;
        std::snprintf(p.source.name, sizeof p.source.name, "PLANE%d", i + 1);
        d.state_.planes.push_back(p);
    }
    for (int layer = 0; layer < 3; layer++)
        for (int i = 0; i < (layer == 1 ? 4 : 7); i++) {
            Placement p;
            p.id = d.next_id_++;
            p.plane = layer;
            p.object.wx = 0x4000;
            p.object.ii = layer + 1;
            p.object.fl = 0;
            p.object.order = (int)d.state_.objects.size();
            p.object.depth = i * (layer == 1 ? 210 : 128) + (layer == 1 ? 24 : 0);
            p.object.sy = layer * 512 + (layer == 0 ? 48 : layer == 1 ? 76 : 216);
            d.state_.objects.push_back(p);
        }
    d.state_.start_x = 200;
    d.state_.ground = 224;
    return d;
}
} // namespace studio
