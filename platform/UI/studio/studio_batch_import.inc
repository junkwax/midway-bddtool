void import_folder_dialog() {
    char path[2048] = {};
    if (folder_dialog_open("Import PNG / TGA / BMP folder", path, sizeof path)) open_import_folder(path);
}
void open_import_folder(const std::string &folder) {
    try {
        std::vector<fs::path> paths;
        for (const auto &entry : fs::directory_iterator(fs::u8path(folder))) {
            if (!entry.is_regular_file()) continue;
            auto ext = entry.path().extension().u8string();
            for (auto &c : ext) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
            if (ext == ".png" || ext == ".bmp" || ext == ".tga") paths.push_back(entry.path());
            if (paths.size() > 2048) { error = "More than 2048 raster files. Choose a smaller folder."; return; }
        }
        std::sort(paths.begin(), paths.end());
        if (paths.empty()) { error = "No PNG, TGA or BMP files in this folder (subfolders are not scanned)."; return; }
        open_import_files(paths, folder, false);
    } catch (const std::exception &e) { error = e.what(); }
}
void open_import_files(const std::vector<fs::path> &paths, const std::string &source, bool explicitly_picked) {
    if (!tab()) add(Document::empty());
    cancel_gesture(); error.clear(); auto &t = *tab();
    t.batch_files.clear(); t.batch_error.clear(); t.batch_input = {};
    t.batch_replacing = false; t.batch_replacements.clear();
    t.batch_before.reset(); t.batch_preview.reset(); t.batch_folder = source;
    size_t selected = 0;
    for (const auto &path : paths) {
        Tab::ImportFile row; row.path = path.u8string(); int channels;
        if (!stbi_info(row.path.c_str(), &row.width, &row.height, &channels)) row.problem = "Cannot read image";
        else if (row.width < 1 || row.height < 1 || row.width > 4096 || row.height > 4096)
            row.problem = "Maximum size is 4096 x 4096";
        row.selected = (explicitly_picked || row.problem.empty()) && selected < 128;
        if (row.selected) ++selected;
        t.batch_files.push_back(std::move(row));
    }
    t.batch_requested = true;
}

static uint64_t png_batch_signature(const BddCoreImage &image, const BddCorePalette &palette) {
    uint64_t hash = 14695981039346656037ull;
    for (uint8_t pixel : image.pix) hash = (hash ^ pixel) * 1099511628211ull;
    for (int i = 0; i < palette.count; ++i) hash = (hash ^ palette.rgb555[i]) * 1099511628211ull;
    return hash;
}

static std::string batch_png_name(int id) {
    return "artwork_" + std::to_string(id) + ".png";
}

bool write_png_batch(Tab &t, const fs::path &folder) {
    const auto &bank = *t.document.state().assets;
    std::ostringstream manifest;
    manifest << "BDDPNG 1\n";
    size_t count = 0, pixels = 0;
    for (size_t slot = 0; slot < bank.data.images.size(); ++slot) {
        const auto &im = bank.data.images[slot];
        if (!t.selected_assets.count(im.idx)) continue;
        int pi = asset_palette(t, (int)slot);
        if (pi < 0 || pi >= (int)bank.data.palettes.size() || bank.data.palettes[pi].count < 1 ||
            bank.data.palettes[pi].count > 256 || im.w < 1 || im.h < 1 || im.w > 4096 || im.h > 4096 ||
            im.pix.size() != size_t(im.w) * im.h ||
            im.pix.size() > 16 * 1024 * 1024 - pixels || ++count > 128) {
            error = "Select up to 128 valid images and 16 million pixels per PNG batch.";
            return false;
        }
        pixels += im.pix.size();
        const auto &palette = bank.data.palettes[pi];
        std::vector<uint8_t> rgba(im.pix.size() * 4);
        const auto path = (folder / batch_png_name(im.idx)).u8string();
        if (!bdd_core_indexed_to_rgba(im.pix.data(), im.w, im.h, palette.argb, palette.count, rgba.data(), rgba.size()) ||
            !stbi_write_png(path.c_str(), im.w, im.h, 4, rgba.data(), im.w * 4)) {
            error = "Could not export " + path;
            return false;
        }
        manifest << im.idx << ' ' << im.w << ' ' << im.h << ' ' << pi << ' '
                 << png_batch_signature(im, palette) << '\n';
    }
    if (!count) { error = "Select artwork in the asset tray first."; return false; }
    std::ofstream output(folder / "bddtool-png-batch.txt", std::ios::binary);
    output << manifest.str();
    output.close();
    if (!output) { error = "Could not write the PNG batch manifest."; return false; }
    return true;
}

void export_png_batch(Tab &t) {
    char location[2048] = {};
    if (!folder_dialog_open("Choose parent folder for PNG batch", location, sizeof location)) return;
    error.clear();
    const auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
    const auto folder = fs::u8path(location) / ("artwork-png-" + std::to_string(stamp));
    std::error_code ec;
    if (!fs::create_directory(folder, ec)) { error = "Could not create the PNG output folder."; return; }
    if (write_png_batch(t, folder)) toast("Exported PNGs to " + folder.u8string());
}

bool open_png_batch(Tab &t, const fs::path &folder) {
    error.clear();
    std::ifstream in(folder / "bddtool-png-batch.txt", std::ios::binary);
    std::string magic;
    int version = 0;
    if (!(in >> magic >> version) || magic != "BDDPNG" || version != 1) {
        error = "Choose a folder exported with Export selected PNGs.";
        return false;
    }
    std::set<int> ids;
    std::vector<Tab::ImportFile> rows;
    std::string line;
    std::getline(in, line);
    while (std::getline(in, line)) {
        std::istringstream row(line);
        Tab::ImportFile file;
        std::string extra;
        if (!(row >> file.image >> file.width >> file.height >> file.palette >> file.original) ||
            (row >> extra) || file.image < 0 || file.image > 65535 || !ids.insert(file.image).second ||
            file.width < 1 || file.width > 4096 || file.height < 1 || file.height > 4096 ||
            file.palette < 0 || rows.size() >= 128) {
            error = "The PNG batch manifest has an invalid or repeated entry.";
            return false;
        }
        file.path = (folder / batch_png_name(file.image)).u8string();
        file.selected = true;
        rows.push_back(std::move(file));
    }
    if (rows.empty() || !in.eof()) { error = "The PNG batch manifest is empty or unreadable."; return false; }
    t.batch_files = std::move(rows);
    t.batch_error.clear(); t.batch_input = {};
    t.batch_before.reset(); t.batch_preview.reset();
    t.batch_replacing = true; t.batch_replacements.clear();
    t.batch_folder = folder.u8string();
    t.batch_requested = true;
    return true;
}

void reimport_png_batch(Tab &t) {
    char location[2048] = {};
    if (!folder_dialog_open("Choose exported PNG batch folder", location, sizeof location)) return;
    cancel_gesture();
    open_png_batch(t, fs::u8path(location));
}

void review_png_batch(Tab &t) {
    const auto bank = t.document.state().assets;
    size_t pixels = 0;
    for (auto &row : t.batch_files) if (row.selected) {
        auto fail = [&](const std::string &why) {
            row.problem = why;
            t.batch_error = batch_png_name(row.image) + ": " + why;
        };
        const auto *im = t.document.image(row.image);
        if (!im || im->w != row.width || im->h != row.height || im->pix.size() != size_t(row.width) * row.height ||
            row.palette >= (int)bank->data.palettes.size()) {
            fail("The original image or palette has changed in this stage.");
            return;
        }
        const auto &palette = bank->data.palettes[row.palette];
        if (palette.count < 1 || palette.count > 256 || png_batch_signature(*im, palette) != row.original) {
            fail("The original pixels or palette have changed. Export a fresh batch.");
            return;
        }
        int w, h, channels;
        if (!stbi_info(row.path.c_str(), &w, &h, &channels) || w != row.width || h != row.height ||
            im->pix.size() > 16 * 1024 * 1024 - pixels) {
            fail("Keep the exported PNG dimensions and stay within 16 million pixels per batch.");
            return;
        }
        auto rgba = std::unique_ptr<stbi_uc, decltype(&stbi_image_free)>(
            stbi_load(row.path.c_str(), &w, &h, &channels, 4), stbi_image_free);
        if (!rgba || w != row.width || h != row.height) { fail("Could not decode the edited PNG."); return; }
        auto replacement = prepare_rgba_replacement(w, h, rgba.get(), palette);
        if (!replacement.ready) { fail(replacement.error); return; }
        for (size_t i = 0; i < replacement.pixels.size(); ++i) {
            const auto a = im->pix[i], b = replacement.pixels[i];
            if (a > 0 && a < palette.count && b > 0 &&
                (palette.rgb555[a] & 0x7fff) == (palette.rgb555[b] & 0x7fff))
                replacement.pixels[i] = a;
        }
        pixels += im->pix.size();
        row.problem.clear();
        t.batch_replacements.emplace_back(row.image, std::move(replacement.pixels));
    }
    t.batch_before = bank; t.batch_preview = bank;
    t.batch_revision = t.document.state().revision;
}

void review_import_folder(Tab &t) {
    t.batch_preview.reset(); t.batch_input = {}; t.batch_error.clear();
    t.batch_replacements.clear();
    if (t.batch_replacing) { review_png_batch(t); return; }
    size_t pixels = 0;
    for (auto &row : t.batch_files) if (row.selected) {
        int w, h, channels;
        auto fail = [&](const std::string &why) {
            row.problem = why; t.batch_error = fs::u8path(row.path).filename().u8string() + ": " + why;
        };
        if (!stbi_info(row.path.c_str(), &w, &h, &channels) || w < 1 || h < 1 || w > 4096 || h > 4096) {
            fail("Cannot decode image or invalid dimensions"); return;
        }
        if (size_t(w) * h > 16 * 1024 * 1024 - pixels) {
            fail("Selection exceeds 16 million pixels. Import fewer files at once."); return;
        }
        auto rgba = std::unique_ptr<stbi_uc, decltype(&stbi_image_free)>(stbi_load(row.path.c_str(), &w, &h, &channels, 4), stbi_image_free);
        if (!rgba || w < 1 || h < 1 || w > 4096 || h > 4096 || size_t(w) * h > 16 * 1024 * 1024 - pixels) {
            fail("Could not decode bounded image data"); return;
        }
        AssetBank input;
        if (!make_raster_asset(fs::u8path(row.path).stem().u8string(), w, h, rgba.get(), input, t.batch_error)) {
            fail(t.batch_error); return;
        }
        pixels += size_t(w) * h;
        int id = (int)t.batch_input.data.images.size(), palette = (int)t.batch_input.data.palettes.size();
        input.data.images[0].idx = id; input.metadata[0].idx = id;
        std::snprintf(input.metadata[0].source, sizeof input.metadata[0].source, "%s", fs::u8path(row.path).filename().u8string().c_str());
        t.batch_input.data.images.push_back(std::move(input.data.images[0]));
        t.batch_input.data.palettes.push_back(input.data.palettes[0]);
        t.batch_input.metadata.push_back(input.metadata[0]); t.batch_input.default_palettes.push_back(palette);
        row.problem.clear(); row.width = w; row.height = h;
    }
    t.batch_before = t.document.state().assets; t.batch_revision = t.document.state().revision;
    t.batch_preview = prepare_asset_import(t.document.state(), t.batch_input, t.batch_reuse, t.batch_error);
}
void batch_import_dialog(Tab &t) {
    if (t.batch_requested) { ImGui::OpenPopup("Import raster artwork"); t.batch_requested = false; }
    asset_modal_size(850, 610);
    if (!ImGui::BeginPopupModal("Import raster artwork", nullptr, ImGuiWindowFlags_NoResize)) return;
    ImGui::TextWrapped("%s", t.batch_folder.c_str());
    ImGui::TextWrapped(t.batch_replacing
        ? "Replace the selected assets with the edited PNGs. Keep the exported sizes and palette colors."
        : "Choose up to 128 PNG, TGA or BMP files. Review decodes the selection; Import adds that reviewed artwork as one undoable edit.");
    auto invalidate = [&] { t.batch_preview.reset(); t.batch_input = {}; t.batch_error.clear(); t.batch_replacements.clear(); };
    if (!t.batch_replacing && ImGui::Checkbox("Reuse identical palettes", &t.batch_reuse)) invalidate();
    if (ImGui::Button("Select first 128")) {
        size_t n = 0;
        for (auto &row : t.batch_files) row.selected = n++ < 128;
        invalidate();
    }
    ImGui::SameLine();
    if (ImGui::Button("Clear selection")) { for (auto &row : t.batch_files) row.selected = false; invalidate(); }
    size_t selected = std::count_if(t.batch_files.begin(), t.batch_files.end(), [](const auto &row) { return row.selected; });
    ImGui::SameLine(); ImGui::TextDisabled("%zu of %zu files selected", selected, t.batch_files.size());
    if (ImGui::BeginTable("folder-images", 3, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH,
                          {0, std::max(100.f, ImGui::GetContentRegionAvail().y - 145)})) {
        ImGui::TableSetupColumn("File"); ImGui::TableSetupColumn("Size"); ImGui::TableSetupColumn("Review");
        ImGui::TableSetupScrollFreeze(0, 1); ImGui::TableHeadersRow();
        ImGuiListClipper clipper; clipper.Begin((int)t.batch_files.size());
        while (clipper.Step()) for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            auto &row = t.batch_files[i]; ImGui::PushID(i); ImGui::TableNextRow(); ImGui::TableNextColumn();
            ImGui::BeginDisabled(!row.selected && selected >= 128);
            if (ImGui::Checkbox(fs::u8path(row.path).filename().u8string().c_str(), &row.selected)) {
                selected += row.selected ? 1 : -1; invalidate();
            }
            ImGui::EndDisabled(); ImGui::TableNextColumn(); ImGui::Text("%d x %d", row.width, row.height);
            ImGui::TableNextColumn(); ImGui::TextUnformatted(row.problem.empty() ? (t.batch_preview && row.selected ? "Reviewed" : "Not reviewed") : row.problem.c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", row.problem.c_str());
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::BeginDisabled(selected == 0);
    if (ImGui::Button("Review selection")) review_import_folder(t);
    batch_review_point = item_center();
    ImGui::EndDisabled(); ImGui::SameLine();
    bool current = t.batch_preview && t.batch_before == t.document.state().assets && t.batch_revision == t.document.state().revision;
    ImGui::BeginDisabled(!current);
    if (ImGui::Button(t.batch_replacing ? "Apply reviewed replacements" : "Import reviewed artwork")) {
        std::vector<int> ids;
        bool ok = t.batch_replacing ? t.document.set_image_pixels_batch(t.batch_replacements, t.batch_error)
                                    : t.document.import_assets(t.batch_input, t.batch_reuse, t.batch_error, ids);
        if (ok) {
            if (t.batch_replacing) toast("Applied the PNG batch. Undo restores all changed artwork.");
            else {
                t.asset = (int)t.document.state().assets->data.images.size() - (int)ids.size();
                page = 1; tray = true; search[0] = 0;
                toast("Imported " + std::to_string(ids.size()) + " images. Undo restores the whole batch.");
            }
            invalidate(); t.batch_before.reset();
            ImGui::CloseCurrentPopup();
        }
    }
    batch_import_point = item_center();
    ImGui::EndDisabled(); ImGui::SameLine();
    if (ImGui::Button("Cancel")) { invalidate(); t.batch_before.reset(); ImGui::CloseCurrentPopup(); }
    batch_cancel_point = item_center();
    if (t.batch_preview) {
        ImGui::Text("Images %zu -> %zu   |   Palettes %zu -> %zu", t.batch_before->data.images.size(), t.batch_preview->data.images.size(),
            t.batch_before->data.palettes.size(), t.batch_preview->data.palettes.size());
        if (!current) ImGui::TextWrapped("The document changed. Review again before importing.");
        else ImGui::TextDisabled("%s", t.batch_replacing ? "Image IDs, palette assignments and placements stay in place."
            : "No files change until Save. Existing artwork and placements stay as authored.");
    }
    if (!t.batch_error.empty()) ImGui::TextWrapped("%s", t.batch_error.c_str());
    ImGui::EndPopup();
}
