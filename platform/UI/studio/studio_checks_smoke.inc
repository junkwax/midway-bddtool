struct ChecksSmoke {
    ObjectId target = 0;
    bool was_dirty = false;
    std::shared_ptr<const AssetBank> original;
    void input(App &app, int frame) {
        auto &t = *app.tab(); auto &io = ImGui::GetIO();
        io.ConfigInputTrickleEventQueue = false; io.AddFocusEvent(true);
        auto move = [&](Point p) { io.AddMousePosEvent(float(p.x), float(p.y)); };
        if (frame == 0) {
            SDL_SetWindowSize(app.window, 900, 640);
            auto &s = const_cast<State &>(t.document.state());
            auto bank = std::make_shared<AssetBank>(*s.assets);
            auto &im = bank->data.images.front(); im.w = 252; im.pix.resize(size_t(im.w) * im.h, 1);
            for (int y = 0; y < im.h; ++y)
                std::fill_n(im.pix.begin() + y * im.w + 248, 4, 0);
            s.assets = bank; original = bank; s.planes.back().bound = false;
            target = s.objects.front().id; was_dirty = t.document.dirty(); app.page = 2;
        }
        if (frame == 2 || frame == 3) move(app.check_locate_point);
        if (frame == 3 || frame == 4) io.AddMouseButtonEvent(0, frame == 3);
        if (frame == 6) { app.page = 2; t.check_group = 3; }
        if (frame == 8 || frame == 9) move(app.check_artwork_point);
        if (frame == 9 || frame == 10) io.AddMouseButtonEvent(0, frame == 9);
        if (frame == 12) { app.page = 2; t.check_group = 0; t.check_severity = 2; }
        if (frame == 14) {
            std::snprintf(t.check_filter.InputBuf, sizeof t.check_filter.InputBuf, "no-matching-issue"); t.check_filter.Build();
        }
        if (frame == 17) {
            t.check_filter.Clear(); t.check_severity = 0;
            // An earlier smoke run's report must not make a missed click pass.
            ImGui::SetClipboardText("bddtool checks smoke: awaiting report");
        }
        if (frame == 19 || frame == 20) move(app.check_report_point);
        if (frame == 20 || frame == 21) io.AddMouseButtonEvent(0, frame == 20);
        if (frame == 22 || frame == 23) move(app.check_fix_point);
        if (frame == 23 || frame == 24) io.AddMouseButtonEvent(0, frame == 23);
        if (frame == 25) t.document.undo();
        if (frame == 27) app.page = 0;
        if (frame == 28 || frame == 29) move(app.smoke_stage_checks);
        if (frame == 29 || frame == 30) io.AddMouseButtonEvent(0, frame == 29);
    }
    bool check(App &app, int frame) {
        auto &t = *app.tab(); bool ok = app.error.empty();
        if (frame == 24) ok &= t.document.state().assets->data.images.front().w == 248;
        else ok &= t.document.state().assets == original;
        if (frame == 1) ok &= t.info_errors == 1 && t.info_warnings >= 1;
        if (frame == 5) {
            ok &= app.page == 0 && t.selected == std::vector<ObjectId>{target} && !t.camera_preview && !t.source && !t.focus_object;
            auto items = t.document.scene();
            for (const auto &item : items) if (item.id == target) {
                Point center = t.view.to_screen({item.rect.x + item.rect.w/2, item.rect.y + item.rect.h/2},
                                               {app.canvas_rect.x, app.canvas_rect.y});
                ok &= app.canvas_rect.contains(center);
            }
        }
        if (frame == 7) ok &= app.check_visible_count == 1;
        if (frame == 11) ok &= app.page == 1 && t.asset == 0 && !t.reveal_asset;
        if (frame == 13) ok &= app.check_visible_count == t.info_warnings;
        if (frame == 15) ok &= app.check_visible_count == 0;
        if (frame == 22) {
            const char *clipboard = ImGui::GetClipboardText();
            ok &= clipboard && std::string(clipboard).find("250-pixel") != std::string::npos;
        }
        if (frame == 26) ok &= t.check_revision == t.document.state().revision;
        if (frame == 26) ok &= t.document.dirty() == was_dirty;
        if (frame == 31) ok &= app.smoke_hud_findings == 3;
        if (!ok) std::fprintf(stderr, "Checks UI failed at frame %d: %s (errors %d, warnings %d, visible %d, page %d)\n",
            frame, app.error.c_str(), t.info_errors, t.info_warnings, app.check_visible_count, app.page);
        if (frame == 31 && ok) std::fprintf(stderr, "Checks UI: filters, locate framing, artwork navigation, report, canvas repair, undo cache and Stage HUD passed at 900x640.\n");
        return ok;
    }
};
