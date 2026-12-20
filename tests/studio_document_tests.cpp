#include "Core/studio_document.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace studio;
void require(bool ok, const std::string &message) {
    if (!ok)
        throw std::runtime_error(message);
}
bool near(double a, double b) { return std::abs(a - b) < 0.00001; }
void validation_tests() {
    auto d = Document::demo();
    auto &state = const_cast<State &>(d.state());
    auto bank = std::make_shared<AssetBank>(*state.assets);
    state.assets = bank;
    auto count = [&](const char *text) {
        auto issues = d.validate();
        return std::count_if(issues.begin(), issues.end(), [&](const Issue &i) {
            return i.message.find(text) != std::string::npos;
        });
    };
    auto &im = bank->data.images.front();
    im.w = 253; im.pix.resize(size_t(im.w) * im.h, 1);
    require(count("250-pixel") == 1 && count("multiple of 4") == 1,
            "Image constraints duplicated for repeated placements");
    auto issues = d.validate();
    auto width = std::find_if(issues.begin(), issues.end(), [](const Issue &i) { return i.message.find("250-pixel") != std::string::npos; });
    require(width != issues.end() && width->error && width->image_slot == 0 && width->object &&
            width->group == IssueGroup::Load2 && !width->next_step.empty(), "Width finding has no actionable target");
    // Different palette variants of the same image must each be validated, once per pair.
    BddCorePalette short_palette = bank->data.palettes.front(); short_palette.count = 2;
    bank->data.palettes.push_back(short_palette);
    for (auto &p : state.objects) if (p.object.ii == im.idx) { p.object.fl = 1; p.hidden = true; }
    im.pix[0] = 3;
    require(count("exceeds palette 1") == 1, "Hidden/repeated palette variant escaped validation or duplicated findings");
    state.objects.front().object.fl = 0;
    state.objects.back().object.fl = 1;
    bank->data.palettes[0].count = 94;
    bank->data.palettes[1].count = 95;
    require(count("stage fade buffer") == 0, "One oversized palette should fit the shared fade buffer");
    bank->data.palettes[0].count = 95;
    require(count("stage fade buffer") == 2, "Multiple oversized palettes escaped fade validation");
    auto orphan = state.objects.front(); orphan.id = 9999; orphan.object.ii = 60000;
    orphan.object.fl = -2; orphan.plane = (int)state.planes.size(); state.objects.push_back(orphan);
    require(count("missing image 60000") == 1 && count("missing palette -2") == 1 &&
            count("no valid layer") == 1, "Missing image masked independent reference errors");
    im.pix.resize(1);
    require(count("pixel storage") == 1, "Malformed pixels reached pixel readers");
    auto spare = bank->data.images.back(); spare.idx = 500; spare.w = 5; spare.h = 1; spare.pix = {0,1,0,1,0};
    bank->data.images.push_back(spare); bank->default_palettes.push_back(0);
    require(count("multiple of 4") == 1, "Unplaced artwork escaped validation");
    issues = d.validate();
    require(std::is_sorted(issues.begin(), issues.end(), [](const Issue &a, const Issue &b) {
        return a.error != b.error ? a.error > b.error : a.group < b.group;
    }), "Findings not ordered by severity/category");
    auto ptr = state.assets; auto revision = state.revision;
    bool dirty = d.dirty(); d.validate();
    require(state.assets == ptr && state.revision == revision && d.dirty() == dirty, "Validation mutated document");
    bank->data.images.push_back(spare);
    require(count("duplicate ID") == 1, "Duplicate image IDs escaped validation");
    bank->data.palettes[0].count = 300;
    require(count("invalid color count") == 1, "Invalid palette size escaped validation");
    bank->data.images.resize(BDD_CORE_MK2_LOAD2_MAX_IMAGE_HEADERS + 1, spare);
    require(count("Image headers:") == 1, "LOAD2 image header cap escaped validation");
}
void same_scene(const Document &a, const Document &b) {
    auto x = a.scene({73, 11}), y = b.scene({73, 11});
    require(x.size() == y.size(), "Scene count changed after reopen");
    for (size_t i = 0; i < x.size(); i++)
        require(near(x[i].rect.x, y[i].rect.x) && near(x[i].rect.y, y[i].rect.y) &&
                    x[i].palette == y[i].palette && x[i].hflip == y[i].hflip,
                "Scene changed after reopen");
}
void resize_tests(const std::filesystem::path &root) {
    auto doc = Document::demo();
    std::string error;
    const auto original = *doc.image(1);
    const auto first = doc.state().objects[0].id, second = doc.state().objects[1].id;
    require(doc.add_group({first, second}, "Two blocks", error), error);
    const ResizeTarget asset{ResizeKind::Asset, 1}, placement{ResizeKind::Placement, first},
                       layer{ResizeKind::Layer, 0}, group{ResizeKind::Group, 0};
    const auto before = doc.state().assets;
    require(doc.resize_artwork(asset, 64, 80, error), error);
    require(doc.image(1)->w == 64 && doc.image(1)->h == 80 &&
            doc.image(1)->pix[0] == original.pix[original.w + 1] &&
            doc.state().groups[0].width == 192 && doc.state().groups[0].height == 80,
            "Asset resize changed palette indices or left shared group bounds stale");
    require(doc.undo() && doc.state().assets == before, "Asset resize undo failed");
    require(doc.resize_artwork(placement, 44, 51, error), error);
    const auto *first_copy = doc.image(doc.object(first)->object.ii);
    require(first_copy->w == 44 && first_copy->h == 51 && doc.object(second)->object.ii == 1 &&
            doc.image(1)->w == 128 && doc.state().groups[0].items[0].image == 1,
            "Placement resize leaked to a shared image or saved group");
    require(doc.undo() && doc.state().assets == before, "Placement resize undo failed");
    require(doc.resize_artwork(layer, 448, 80, error), error);
    auto bounds = doc.resize_bounds(layer);
    require(bounds.w == 448 && bounds.h == 80 && doc.object(second)->object.depth == 64 &&
            doc.object(second)->object.ii == doc.object(first)->object.ii &&
            doc.state().assets->data.images.size() == before->data.images.size() + 1 &&
            doc.state().groups[0].items[0].image == 1,
            "Layer resize lost spacing or failed to share equivalent scaled copies");
    require(doc.undo() && doc.state().assets == before, "Layer resize undo failed");
    require(doc.resize_artwork(group, 128, 80, error), error);
    const auto &saved = doc.state().groups[0];
    require(saved.width == 128 && saved.height == 80 && saved.items[1].x == 64 &&
            doc.object(second)->object.ii == 1 && saved.items[0].image == saved.items[1].image &&
            doc.image(saved.items[0].image)->w == 64,
            "Group resize affected existing placements or lost scaled spacing");
    const auto file = (root / "Resized.BDB").u8string();
    require(doc.save(file, error), error);
    Document reopened;
    require(reopened.load(file, error) && reopened.state().groups[0].width == 128 &&
            reopened.resize_bounds(group).h == 80, "Resized group failed to round trip");
    require(doc.set_plane_flags(0, false, true), "Could not lock resize fixture layer");
    const auto revision = doc.state().revision;
    require(!doc.resize_artwork(layer, 448, 80, error) && doc.state().revision == revision,
            "A locked resize changed the document");
}
void asset_removal_tests(const std::filesystem::path &root) {
    auto demo = Document::demo();
    std::string error;
    const auto path = (root / "delete-assets.BDB").u8string();
    require(demo.save(path, error), error);
    Document d;
    require(d.load(path, error), error);
    const auto &s = d.state();
    auto bank = s.assets;
    const auto first = s.objects.front().id;
    require(d.erase({first}) && d.image(1) && d.undo(), "Removing placement lost its artwork");
    require(!d.erase_assets({1}, false, error) && s.assets == bank, "Deleted referenced artwork silently");
    require(d.set_plane_flags(0, false, true) && !d.erase_assets({1, 2}, true, error) &&
            s.assets == bank && d.undo(), "Locked placement failed to protect batch");
    require(d.add_group({first, s.objects[1].id}, "Wall", error), error);
    require(!d.erase_assets({1}, true, error) && d.undo(), "Saved group lost its asset");
    require(d.erase_assets({1, 3}, true, error), error);
    require(s.objects.size() == 4 && !d.image(1) && d.image(2) && !d.image(3) &&
            s.assets->metadata.size() == 1 && s.assets->metadata.front().idx == 2 &&
            s.assets->default_palettes.size() == 1 && s.assets->original_metadata_count == 1 &&
            s.assets->original_metadata.find("IMG\t1\t") == std::string::npos, "Asset tables out of sync");
    require(d.undo() && s.assets == bank && d.object(first) && d.redo(), "Asset undo/redo failed");
    Document reopened;
    require(d.save(path, error) && reopened.load(path, error), error);
    require(reopened.image(2) && reopened.state().objects.size() == 4 &&
            reopened.state().assets->data.images.size() == 1, "Deleted artwork returned on load");
    require(d.erase_assets({2}, true, error) && s.objects.empty() && s.assets->data.images.empty(), error);
    require(d.save(path, error) && reopened.load(path, error), error);
    require(reopened.state().assets->data.images.empty(), "Empty bank did not round-trip");
}
void repair_and_layer_tests(const std::filesystem::path &root) {
    auto d = Document::demo();
    auto &state = const_cast<State &>(d.state());
    auto bank = std::make_shared<AssetBank>(*state.assets);
    state.assets = bank;
    auto &im = bank->data.images[0];
    im.w = 187; im.h = 90; im.pix.assign(187 * 90, 1);
    im.pix[187] = 2;
    auto &wide = bank->data.images[1];
    wide.w = 251; wide.h = 8; wide.pix.assign(251 * 8, 0);
    wide.pix[4] = wide.pix[247] = 2;
    auto &large = bank->data.images[2];
    large.w = 240; large.h = 2400; large.pix.assign(240 * 2400, 0);
    large.pix[0] = 3;
    state.objects[0].object.wx |= 0x10;
    const auto first = state.objects.front().id;
    const auto x = d.object(first)->object.depth;
    std::string report;
    require(d.repair_canvases(-1, report) == 3, report);
    require(d.image(1)->w == 188 && d.image(1)->pix[187] == 0 && d.image(1)->pix[188] == 2 &&
            d.object(first)->object.depth == x - 1 && state.objects[1].object.depth == 128,
            "Alignment changed flipped or shared pixels");
    require(d.image(2)->w == 244 && d.image(3)->h == 1, "Transparent margins not trimmed");
    for (const auto &issue : d.validate()) require(!issue.repair_canvas, issue.message);
    require(d.undo() && state.assets == bank && d.object(first)->object.depth == x, "Batch undo failed");
    wide.pix.front() = wide.pix.back() = 3;
    require(!d.repair_canvases(1, report) && state.assets == bank, "Visible pixels cropped");
    require(d.repair_canvases(0, report) == 1 && d.image(2)->w == 251, "Individual repair changed other assets");

    auto stage = Document::demo();
    const auto &s = stage.state();
    const auto id = s.objects.front().id;
    stage.move({id}, -42, -55);
    require(stage.assign_plane({id}, 0), "Same-layer drop failed to expand bounds");
    require(stage.assign_plane({id}, 1), "Layer drop failed");
    auto pos = *stage.object(id);
    auto layer = s.planes[1];
    require(bdd_core_object_fits_module(&pos.object, &layer.source, stage.image(1)->w, stage.image(1)->h)
            && pos.object.depth + layer.x - layer.source.x1 == -42, "Drop moved artwork or left it outside");
    size_t count = s.objects.size();
    int copy = stage.add_plane(1);
    require(copy == 3 && s.objects.size() == count + 5 && s.objects[count].id != id &&
            s.objects[count].plane == copy && !s.planes[copy].bound &&
            s.planes[copy].name != layer.name, "Layer copy missing independent placements");
    require(stage.undo() && s.objects.size() == count && stage.redo(), "Layer copy undo/redo failed");
    require(stage.set_plane(copy, "Second pillars", layer.x, layer.y, layer.scroll), "Rename failed");
    auto path = (root / "layer-copy.BDB").u8string();
    Document reopened;
    require(stage.save(path, report) && reopened.load(path, report), report);
    require(reopened.state().planes[copy].name == "Second pillars" &&
            reopened.state().objects[count].plane == copy, "Layer copy changed on reload");
}
int main(int argc, char **argv) {
    try {
        namespace fs = std::filesystem;
        require(argc >= 2, "Expected scratch folder");
        fs::path root = argv[1];
        fs::create_directories(root);
        validation_tests();
        repair_and_layer_tests(root);
        asset_removal_tests(root);
        resize_tests(root);
        {
            auto bg = Document::demo(); std::string error;
            auto assets = bg.state().assets;
            require(bg.state().backdrop == -1 && bg.set_backdrop(0x1234), "Cannot set backdrop");
            auto revision = bg.state().revision;
            require(bg.set_backdrop(0x1234) && bg.state().revision == revision, "Backdrop no-op created history");
            require(!bg.set_backdrop(-2) && !bg.set_backdrop(32768) && bg.state().revision == revision, "Invalid backdrop accepted");
            bg.begin("Pending edit");
            require(!bg.set_backdrop(0), "Backdrop interrupted active edit"); bg.cancel();
            require(bg.undo() && bg.state().backdrop == -1 && bg.redo() && bg.state().backdrop == 0x1234,
                    "Backdrop undo/redo failed");
            auto file = root / "backdrop.BDB";
            require(bg.save(file.u8string(), error), error);
            Document reopened; require(reopened.load(file.u8string(), error) && reopened.state().backdrop == 0x1234, "Backdrop did not reopen");
            require(bg.state().assets == assets, "Backdrop changed artwork");
            require(bg.set_backdrop(-1) && bg.save(file.u8string(), error), error);
            require(reopened.load(file.u8string(), error) && reopened.state().backdrop == -1, "Unset backdrop did not reopen");
            require(bg.set_backdrop(0) && bg.save(file.u8string(), error), error);
            auto layout = root / "backdrop.bddstudio";
            std::ifstream input(layout); std::string text{std::istreambuf_iterator<char>(input), {}}; input.close();
            auto at = text.find("backdrop 0"); require(at != std::string::npos, "Missing backdrop record");
            text.replace(at, 10, "backdrop 32768"); std::ofstream(layout) << text;
            auto before = reopened.state().revision;
            require(!reopened.load(file.u8string(), error) && reopened.state().revision == before && reopened.state().backdrop == -1,
                    "Damaged backdrop mutated open document");
            const_cast<State &>(bg.state()).backdrop = 32768;
            require(!bg.save((root / "invalid-backdrop.BDB").u8string(), error), "Invalid backdrop saved");
        }
        Viewport v;
        v.pan = {-40, 123};
        Point origin{12, 55}, mouse{314, 225};
        auto anchor = v.to_world(mouse, origin);
        v.zoom_at(.25, mouse, origin);
        auto after = v.to_world(mouse, origin);
        require(near(anchor.x, after.x) && near(anchor.y, after.y), "Zoom anchor drift");
        v.fit({-500, 0, 4000, 400}, {0, 0, 800, 600});
        require(v.zoom < 1, "Cannot fit wide stage");
        auto d = Document::demo();
        auto untouched = Document::demo();
        auto id = d.state().objects.front().id;
        auto initial = *d.object(id);
        auto assets = d.state().assets;
        d.begin("Drag");
        d.preview_move({id}, 5, 8);
        d.preview_move({id}, 20, -9);
        require(d.object(id)->object.depth == initial.object.depth + 20,
                "Drag accumulated instead of using initial state");
        d.cancel();
        require(d.object(id)->object.depth == initial.object.depth, "Cancel failed");
        require(d.move({id}, 1600, -500), "Move failed");
        require(d.object(id)->plane == initial.plane, "Moving changed layer ownership");
        require(d.state().assets == assets, "Placement copied asset pixels");
        require(untouched.object(id)->object.depth == initial.object.depth,
                "Documents share editable state");
        auto file = (root / "moved.BDB").u8string();
        std::string error;
        require(d.save(file, error), "Save: " + error);
        require(!d.dirty(), "Save stayed dirty");
        Document reopened;
        require(reopened.load(file, error), "Reopen: " + error);
        same_scene(d, reopened);
        require(reopened.object(id)->plane == initial.plane, "Repack lost ownership");
        require(d.undo(), "Undo failed");
        require(d.dirty(), "Undo from saved revision should be dirty");
        require(d.redo() && !d.dirty(), "Redo should restore saved revision");
        d.move({id}, 1, 2);
        require(d.save((root / "recovery.BDB").u8string(), error, true), "Recovery failed");
        require(d.dirty() && fs::equivalent(fs::u8path(d.path()), fs::u8path(file)),
                "Recovery changed save point/path");
        d.set_plane_flags(initial.plane, false, true);
        require(!d.move({id}, 100, 100), "Locked artwork moved");
        require(!d.erase({id}), "Locked artwork deleted");
        require(d.duplicate({id}).empty(), "Locked artwork duplicated");
        d.set_plane_flags(initial.plane, false, false);
        auto dup = d.duplicate({id});
        require(dup.size() == 1, "Duplicate failed");
        d.undo();
        require(!d.object(dup[0]), "Undo duplicate failed");
        auto pos = d.scene().front().rect;
        require(d.pick({pos.x + 2, pos.y + 2}) != 0, "Rendered artwork cannot be picked");
        auto isolated = Document::empty();
        {
            const uint8_t pixels[] = {255,0,0,255, 0,0,0,0, 255,0,0,255, 0,0,0,0};
            AssetBank input;
            std::string why;
            require(make_raster_asset("A", 4, 1, pixels, input, why), why);
            input.data.images.push_back(input.data.images[0]);
            input.metadata.push_back(input.metadata[0]);
            input.default_palettes.push_back(0);
            input.data.images[1].idx = 9; input.metadata[1].idx = 9;
            auto batch = Document::empty(); auto old = batch.state().assets;
            auto preview = prepare_asset_import(batch.state(), input, true, why);
            require(preview && preview->data.images.size() == 2 && batch.state().assets == old,
                    "Import review mutated the document");
            std::vector<int> ids;
            require(batch.import_assets(input, true, why, ids) && ids == std::vector<int>({0,1}), why);
            require(batch.state().assets->data.palettes.size() == 1 && batch.state().objects.empty(),
                    "Batch import changed layout or did not reuse palettes");
            require(batch.undo() && batch.state().assets == old && batch.redo(), "Batch import is not one undo action");
            auto before = batch.state().assets;
            input.default_palettes[1] = 99;
            require(!batch.import_assets(input, true, why, ids) && ids.empty() && batch.state().assets == before,
                    "Invalid later batch item partially imported");
            input.default_palettes[1] = 0;
            require(batch.import_assets(input, true, why, ids) && batch.state().assets->data.palettes.size() == 1,
                    "Exact palette reuse against existing artwork failed");
            require(batch.import_assets(input, false, why, ids) && batch.state().assets->data.palettes.size() == 2,
                    "Separate palettes option was ignored");
            batch.begin("Move");
            require(!batch.import_assets(input, true, why, ids) && batch.transaction_active(), "Import canceled an active edit");
            batch.cancel();
            auto file = (root / "batch-import.BDB").u8string();
            require(batch.save(file, why), why);
            Document reopened; require(reopened.load(file, why), why);
            require(reopened.state().assets->data.images.size() == 6 && reopened.state().assets->data.palettes.size() == 2,
                    "Batch did not survive verified Save/reopen");
            auto read = [](const fs::path &p) { std::ifstream f(p, std::ios::binary); return std::string(std::istreambuf_iterator<char>(f), {}); };
            auto before_bdd = read(root / "batch-import.BDD"), before_bdb = read(file);
            // Simulate malformed imported state that the serializer cannot round-trip.
            auto broken = std::make_shared<AssetBank>(*reopened.state().assets);
            std::snprintf(broken->data.palettes[0].name, sizeof broken->data.palettes[0].name, "BROKEN NAME");
            const_cast<State &>(reopened.state()).assets = broken;
            require(!reopened.save(file, why) && why.find("Save verification failed") != std::string::npos,
                    "Save did not detect unreadable serialized palette data");
            require(read(root / "batch-import.BDD") == before_bdd && read(file) == before_bdb &&
                    !fs::exists(root / "batch-import.bddstudio-saving"), "Failed readback replaced original files");
            broken->data.images[0].pix.clear();
            require(!reopened.save(file, why) && why.find("pixel storage") != std::string::npos,
                    "Save passed a short pixel buffer to the serializer");
        }
        uint8_t rgba[] = {255, 0, 0, 255, 0, 0, 0, 0, 0, 255, 0, 255, 0, 0, 0, 0};
        int image = 0;
        require(isolated.import_rgba("test", 4, 1, rgba, error, image), "Import failed");
        {
            auto edit = isolated;
            auto other = edit;
            auto first = edit.place(image, 0, 0, {0, 0});
            int copy = -1;
            require(edit.copy_palette_for_image(image, 0, error, copy) && copy == 1, error);
            require(edit.object(first)->object.fl == copy && edit.object(first)->object.wx == 0x4000,
                    "Palette copy corrupted flags or did not update palette binding");
            require(other.state().assets->data.palettes.size() == 1, "Palette copy leaked to other document");
            auto pal = edit.state().assets->data.palettes[copy];
            pal.rgb555[1] = 0x801f;
            require(edit.set_palette(copy, pal, error), error);
            require(edit.state().assets->data.palettes[0].rgb555[1] != 0x801f,
                    "Editing copied palette changed original");
            auto before = edit.state().assets;
            pal.count = 1;
            require(!edit.set_palette(copy, pal, error) && edit.state().assets == before,
                    "Palette shrink left dangling color references");
            auto pixels = edit.image(image)->pix;
            pixels[0] = 255;
            require(!edit.set_image_pixels(image, pixels, error) && edit.state().assets == before,
                    "Invalid pixel index was accepted");
            pixels[0] = 0;
            require(edit.set_image_pixels(image, pixels, error), error);
            require(edit.undo() && edit.state().assets == before, "Pixel undo did not restore shared bank");
            require(edit.redo() && edit.image(image)->pix[0] == 0, "Pixel redo failed");
            auto file = (root / "asset-tools.BDB").u8string();
            require(edit.save(file, error), error);
            Document restored;
            require(restored.load(file, error), error);
            require(restored.image(image)->pix == pixels &&
                    restored.state().assets->data.palettes[copy].rgb555[1] == 0x801f &&
                    restored.state().objects[0].object.fl == copy,
                    "Asset edits did not survive save/reopen exactly");
            // Every palette variant of a shared image constrains valid pixel indices.
            auto smaller = Document::empty();
            int small_image;
            uint8_t red[] = {255, 0, 0, 255, 255, 0, 0, 255, 0, 0, 0, 0, 0, 0, 0, 0};
            require(smaller.import_rgba("small", 4, 1, red, error, small_image), error);
            require(smaller.copy_palette_for_image(small_image, 0, error, copy), error);
            auto expanded = smaller.state().assets->data.palettes[copy]; expanded.count = 3;
            require(smaller.set_palette(copy, expanded, error), error);
            smaller.place(small_image, 0, 0, {0,0});
            auto invalid = smaller.image(small_image)->pix; invalid[0] = 2;
            require(!smaller.set_image_pixels(small_image, invalid, error), "Alternate placement palette was ignored");
        }
        auto placed = isolated.place(image, 0, 0, {10, 20});
        require(placed != 0, "Place failed");
        require(isolated.pick({10, 20}) == placed && isolated.pick({11, 20}) == 0,
                "Transparent picking failed");
        isolated.set_object(placed, 10, 20, 0, true, false);
        require(isolated.pick({10, 20}) == 0 && isolated.pick({13, 20}) == placed,
                "Flipped picking failed");
        isolated.set_plane(0, "Parallax", 30, 40, .5);
        auto projected = isolated.scene({100, 10});
        require(near(projected[0].rect.x, -10) && near(projected[0].rect.y, 50),
                "Camera projection differs from placement");
        auto imported = (root / "imported.BDB").u8string();
        require(isolated.save(imported, error), error);
        fs::path meta = root / "imported.BDD.meta";
        {
            std::ofstream out(meta, std::ios::app);
            out << "FUTURE\topaque metadata\n";
        }
        Document metadata;
        require(metadata.load(imported, error), error);
        require(metadata.save((root / "copied.BDB").u8string(), error), error);
        std::ifstream in(root / "copied.BDD.meta");
        std::string raw((std::istreambuf_iterator<char>(in)), {});
        require(raw.find("FUTURE\topaque metadata") != std::string::npos, "Unknown metadata lost");
        auto revision = d.state().revision;
        require(!d.save((root / "missing-folder" / "fail.BDB").u8string(), error),
                "Invalid folder save succeeded");
        require(d.state().revision == revision && d.dirty(), "Failed save changed document");
        if (argc >= 3) {
            Document fixture;
            require(fixture.load(argv[2], error), "Fixture load: " + error);
            auto out = (root / "fixture.BDB").u8string();
            require(fixture.save(out, error), "Fixture save: " + error);
            Document copy;
            require(copy.load(out, error), "Fixture reopen: " + error);
            same_scene(fixture, copy);
            const auto &a = fixture.state().assets->data;
            const auto &b = copy.state().assets->data;
            require(a.images.size() == b.images.size() && a.palettes.size() == b.palettes.size(),
                    "Fixture assets changed count");
            for (size_t i = 0; i < a.images.size(); i++)
                require(a.images[i].pix == b.images[i].pix && a.images[i].idx == b.images[i].idx,
                        "Fixture pixels/IDs changed");
            for (size_t i = 0; i < a.palettes.size(); i++)
                for (int c = 0; c < a.palettes[i].count; c++)
                    require(a.palettes[i].rgb555[c] == b.palettes[i].rgb555[c],
                            "Fixture RGB555 changed");
            for (auto p : fixture.state().objects)
                if (p.plane < 0)
                    fixture.assign_plane({p.id}, 0);
            auto fid = fixture.state().objects.front().id;
            fixture.move({fid}, 4000, -500);
            require(fixture.save((root / "fixture-moved.BDB").u8string(), error),
                    "Fixture repack: " + error);
            require(copy.load((root / "fixture-moved.BDB").u8string(), error), error);
            same_scene(fixture, copy);
            std::cout << "Fixture save/reopen, pixels, RGB555, IDs and repacked scene passed.\n";
        }
        std::cout << "Studio document: navigation, gestures, independent history, locks, picking, "
                     "repack/reopen, metadata, recovery and failure checks passed.\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
