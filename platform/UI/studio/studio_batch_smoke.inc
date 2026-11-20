struct BatchImportSmoke {
    std::string folder;
    std::shared_ptr<const AssetBank> before, imported;
    std::vector<int> edited;
    void input(App &app, int frame) {
        auto &io = ImGui::GetIO(); io.ConfigInputTrickleEventQueue = false; io.AddFocusEvent(true);
        auto move = [&](Point p) { io.AddMousePosEvent(float(p.x), float(p.y)); };
        auto &t = *app.tab();
        if (frame == 0) {
            SDL_SetWindowSize(app.window, 900, 640);
            folder = (fs::u8path(app.smoke_dir) / "input").u8string(); fs::create_directories(fs::u8path(folder));
            const uint8_t rgba[] = {255,0,0,255, 0,0,0,0, 0,255,0,255, 255,0,0,255};
            for (auto name : {"a.png", "b.png"}) {
                auto p = (fs::u8path(folder) / name).u8string();
                if (!stbi_write_png(p.c_str(), 4, 1, 4, rgba, 16)) app.error = "Cannot write fixture";
            }
            std::ofstream(fs::u8path(folder) / "z-bad.png") << "invalid png";
        }
        if (frame == 1) {
            app.page = 1; before = t.document.state().assets;
            app.import_selected_files({(fs::u8path(folder) / "a.png").u8string(),
                                       (fs::u8path(folder) / "b.png").u8string()});
        }
        if (frame == 2 || frame == 3) move(app.batch_review_point);
        if (frame == 3 || frame == 4) io.AddMouseButtonEvent(0, frame == 3);
        if (frame == 6 || frame == 7) move(app.batch_import_point);
        if (frame == 7 || frame == 8) io.AddMouseButtonEvent(0, frame == 7);
        if (frame == 10) t.document.undo();
        if (frame == 11) t.document.redo();
        if (frame == 12) {
            imported = t.document.state().assets; app.open_import_folder(folder);
            for (auto &row : t.batch_files) row.selected = true;
        }
        if (frame == 14 || frame == 15) move(app.batch_review_point);
        if (frame == 15 || frame == 16) io.AddMouseButtonEvent(0, frame == 15);
        if (frame == 18 || frame == 19) move(app.batch_cancel_point);
        if (frame == 19 || frame == 20) io.AddMouseButtonEvent(0, frame == 19);
        if (frame == 22) t.document.save((fs::u8path(app.smoke_dir) / "imported.BDB").u8string(), app.error);
        if (frame == 24) {
            auto output = fs::u8path(app.smoke_dir) / "roundtrip";
            fs::create_directories(output);
            const auto &images = t.document.state().assets->data.images;
            edited = {images[images.size() - 2].idx, images.back().idx};
            t.selected_assets = std::set<int>(edited.begin(), edited.end());
            if (!app.write_png_batch(t, output)) return;
            const uint8_t rgba[16]{};
            for (int id : edited) {
                const auto path = (output / ("artwork_" + std::to_string(id) + ".png")).u8string();
                int w, h, channels;
                if (!stbi_info(path.c_str(), &w, &h, &channels) || w != 4 || h != 1 ||
                    !stbi_write_png(path.c_str(), w, h, 4, rgba, 16)) {
                    app.error = "Batch PNG had incorrect dimensions";
                    return;
                }
            }
            app.open_png_batch(t, output);
        }
        if (frame == 25 || frame == 26) move(app.batch_review_point);
        if (frame == 26 || frame == 27) io.AddMouseButtonEvent(0, frame == 26);
        if (frame == 28 || frame == 29) move(app.batch_import_point);
        if (frame == 29 || frame == 30) io.AddMouseButtonEvent(0, frame == 29);
        if (frame == 32) t.document.undo();
    }
    bool check(App &app, int frame) {
        auto &t = *app.tab(); bool ok = app.error.empty();
        if (frame == 5) ok &= t.batch_preview && t.document.state().assets == before &&
            t.batch_preview->data.images.size() == before->data.images.size() + 2 &&
            t.batch_preview->data.palettes.size() == before->data.palettes.size() + 1;
        if (frame == 9 || frame == 11) ok &= t.document.state().assets->data.images.size() == before->data.images.size() + 2;
        if (frame == 10) ok &= t.document.state().assets == before;
        if (frame == 17) ok &= !t.batch_preview && !t.batch_error.empty() && t.document.state().assets == imported;
        if (frame == 21) ok &= t.document.state().assets == imported && !ImGui::IsPopupOpen("Import raster artwork");
        if (frame == 23) ok &= !t.document.dirty();
        if (frame == 28) ok &= t.batch_replacements.size() == 2 && t.document.state().assets == imported;
        if (frame == 31) {
            ok &= t.document.state().assets->data.images.size() == imported->data.images.size();
            for (int id : edited) {
                const auto *im = t.document.image(id);
                ok &= im && std::none_of(im->pix.begin(), im->pix.end(), [](uint8_t pixel) { return pixel != 0; });
            }
        }
        if (frame == 32) ok &= t.document.state().assets == imported;
        if (!ok) std::fprintf(stderr, "Batch import UI failed at %d: %s | %s\n", frame, app.error.c_str(), t.batch_error.c_str());
        if (frame == 32 && ok) std::fprintf(stderr, "Batch import: picked files, atomic review/import, PNG export and replacement, and undo passed at 900x640.\n");
        return ok;
    }
};
