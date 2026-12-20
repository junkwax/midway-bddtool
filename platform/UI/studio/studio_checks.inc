    static const char *issue_group_name(IssueGroup group) {
        switch (group) {
        case IssueGroup::References: return "References";
        case IssueGroup::Artwork: return "Artwork / palettes";
        case IssueGroup::Load2: return "LOAD2";
        case IssueGroup::Layers: return "Layers";
        case IssueGroup::Camera: return "Camera / resources";
        case IssueGroup::Export: return "Export / sources";
        }
        return "Authoring";
    }
    void locate_issue(Tab &t, const Issue &issue) {
        cancel_gesture();
        t.source = false; t.camera_preview = false; t.solo = -1;
        if (issue.object) {
            t.selected = {issue.object}; t.focus_object = issue.object;
            if (auto *p = t.document.object(issue.object)) {
                if (p->plane >= 0 && p->plane < (int)t.document.state().planes.size()) t.plane = p->plane;
                if (p->hidden || (p->plane >= 0 && p->plane < (int)t.document.state().planes.size() &&
                                  t.document.state().planes[p->plane].hidden))
                    toast("Selected artwork is hidden. Use the layer controls to reveal it.");
            }
            t.fit = false;
        } else if (issue.plane >= 0) {
            t.selected.clear(); t.plane = issue.plane; t.fit = true;
        }
        page = 0;
    }
    void view_issue_camera(Tab &t, const Issue &issue) {
        cancel_gesture(); t.selected.clear(); t.focus_object = 0;
        t.source = false; t.solo = -1; t.camera_preview = true;
        t.camera = issue.camera; t.fit = true; page = 0;
    }
    void canvas_fix_button(Tab &t, int slot = -1) {
        if (slot < 0 && std::none_of(t.check_issues.begin(), t.check_issues.end(),
            [](const Issue &issue) { return issue.repair_canvas; })) return;
        if (ImGui::SmallButton(slot < 0 ? "Auto-fix all canvases" : "Auto-fix canvas")) {
            std::string report;
            t.document.repair_canvases(slot, report);
            toast(report);
        }
        if (slot < 0 && !smoke_dir.empty()) check_fix_point = item_center();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Pad to a multiple of four or trim transparent margins to meet LOAD2 limits.\n"
                              "Includes all uses, even hidden artwork. Undo restores the previous canvases.");
    }
    void stage_checks_hud(Tab &t) {
        const auto &s = t.document.state();
        const std::string button = "Checks " + std::to_string(t.info_errors) + " / " +
            std::to_string(t.info_warnings) + "###stage-checks";
        if (t.info_errors || t.info_warnings)
            ImGui::PushStyleColor(ImGuiCol_Text, t.info_errors ? ImVec4(.98f, .48f, .42f, 1)
                                                             : ImVec4(.85f, .73f, .47f, 1));
        if (ImGui::Button(button.c_str())) ImGui::OpenPopup("Stage checks");
        if (!smoke_dir.empty()) {
            smoke_stage_checks = item_center();
            smoke_hud_findings = 0;
        }
        if (t.info_errors || t.info_warnings) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%d errors, %d warnings. Open to see what to fix first.", t.info_errors, t.info_warnings);
        if (!ImGui::BeginPopup("Stage checks")) return;
        if (!smoke_dir.empty()) smoke_hud_findings = std::min<size_t>(3, t.check_issues.size());
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 430);
        ImGui::Text("%d errors  |  %d warnings", t.info_errors, t.info_warnings);
        canvas_fix_button(t);
        if (t.check_issues.empty()) ImGui::TextDisabled("No current static findings");
        for (size_t i = 0; i < std::min<size_t>(3, t.check_issues.size()); ++i) {
            const auto &issue = t.check_issues[i];
            ImGui::PushID((int)i);
            ImGui::Separator();
            ImGui::TextColored(issue.error ? ImVec4(.98f, .48f, .42f, 1) : ImVec4(.85f, .73f, .47f, 1),
                               "%s / %s", issue.error ? "Error" : "Review", issue_group_name(issue.group));
            ImGui::TextWrapped("%s", issue.message.c_str());
            ImGui::TextWrapped("%s", issue.next_step.c_str());
            if (issue.repair_canvas) canvas_fix_button(t, issue.image_slot);
            if (issue.has_camera && ImGui::SmallButton("View camera")) {
                view_issue_camera(t, issue);
                ImGui::CloseCurrentPopup();
            }
            if ((issue.object || issue.plane >= 0) && ImGui::SmallButton(issue.object ? "Locate placement" : "Open layer")) {
                locate_issue(t, issue);
                ImGui::CloseCurrentPopup();
            }
            if (issue.image_slot >= 0 && ImGui::SmallButton("Open artwork")) {
                t.asset = issue.image_slot; t.reveal_asset = true; search[0] = 0; page = 1;
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopID();
        }
        const bool scan_current = t.camera_check && camera_check_current(*t.camera_check, s, t.camera_check_options);
        ImGui::Separator();
        if (s.has_bdb) {
            ImGui::TextDisabled("%s", t.camera_check_job.valid() ? "Camera scan running" :
                 scan_current ? "Camera range checked" : "Camera range needs a fresh scan");
            ImGui::BeginDisabled(t.camera_check_job.valid());
            if (ImGui::SmallButton("Scan camera range")) start_camera_check(t);
            ImGui::EndDisabled();
            ImGui::SameLine();
        }
        if (ImGui::SmallButton("Open Build & Check")) {
            t.check_filter.Clear(); t.check_group = t.check_severity = 0; page = 2;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
    }
    bool export_check_current(const Tab &t) const {
        if (!t.game_export || !t.export_check) return false;
        const auto &p = *t.game_export; const auto &c = *t.export_check;
        return c.root == p.root && c.folder == p.folder && c.revision == p.revision && c.applied == p.applied &&
            game_export_context_matches(p, t.document.state().revision, t.game_root, t.game_label);
    }
    void start_export_check(Tab &t) {
        if (!t.game_export) return;
        ++t.export_check_version;
        t.export_check_pending = t.export_check_job.valid();
        if (t.export_check_pending) return;
        t.export_job_version = t.export_check_version;
        auto package = *t.game_export;
        t.export_check_job = std::async(std::launch::async, [package] { return inspect_game_export(package); });
    }
    bool start_checked_game_build(Tab &t) {
        if (!t.game_export || !t.game_export->applied || game_build_running() || t.receipt_job.valid() ||
            !game_export_context_matches(*t.game_export, t.document.state().revision, t.game_root, t.game_label)) {
            error = "Apply a current reviewed export and wait for active work before building.";
            return false;
        }
        auto &package = *t.game_export;
        // A displayed observation can age; re-read at the actual build action.
        ++t.export_check_version; t.export_check_pending = false;
        t.export_check = std::make_unique<ExportFreshness>(inspect_game_export(package));
        if (!t.export_check->matches()) {
            error = "Export/source check failed: " + t.export_check->issues.front().message;
            return false;
        }
        if (!t.game_build.start(package.root, (fs::u8path(package.folder) / "build.log").u8string(), error, package.build_script)) return false;
        t.reviewed_build = false; t.receipt_after.reset();
        toast("Game build started. The log is shown below.");
        return true;
    }
    void export_check_controls(Tab &t) {
        if (!t.game_export) return;
        bool busy = t.export_check_job.valid() || game_build_running();
        ImGui::BeginDisabled(busy);
        if (ImGui::SmallButton("Recheck export files")) start_export_check(t);
        export_check_point = item_center();
        ImGui::EndDisabled(); ImGui::SameLine();
        if (t.export_check_job.valid()) ImGui::TextDisabled("Reading reviewed sources and dependencies...");
        else if (!export_check_current(t)) ImGui::TextDisabled("No matching disk check for this export/context.");
        else ImGui::TextDisabled("Last check: %zu file checks, %zu findings", t.export_check->files_checked, t.export_check->issues.size());
        if (ImGui::IsItemHovered() && export_check_current(t))
            ImGui::SetTooltip("Checked %s. Results describe that observation; Recheck reads the files again.", t.export_check->checked_at.c_str());
        ImGui::TextDisabled("Files rechecked before Apply/Build. ROM source freshness remains unverified.");
    }
    void start_camera_check(Tab &t) {
        if (t.camera_check_job.valid()) return;
        t.camera_check_error.clear();
        t.camera_check_progress = std::make_shared<OptimizeProgress>();
        auto state = t.document.state(); auto options = t.camera_check_options;
        auto progress = t.camera_check_progress;
        t.camera_check_job = std::async(std::launch::async, [state, options, progress] {
            return check_camera_range(state, options, progress.get());
        });
    }
    void camera_check_controls(Tab &t) {
        bool busy = t.camera_check_job.valid();
        const bool current = t.camera_check &&
            camera_check_current(*t.camera_check, t.document.state(), t.camera_check_options);
        ImGui::BeginDisabled(busy || !t.document.state().has_bdb);
        if (ImGui::Button("Scan camera range")) start_camera_check(t);
        camera_scan_point = item_center();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (busy) {
            if (ImGui::SmallButton("Cancel scan")) t.camera_check_progress->cancel = true;
        } else if (!t.camera_check) ImGui::TextDisabled("Camera / resource estimates: not scanned");
        else if (t.camera_check->complete && !current)
            ImGui::TextColored(accent, "Scan is stale. Run again for this document/range.");
        else if (t.camera_check->complete)
            ImGui::TextDisabled("%d samples | peak %d objects + %d reserve | %d palettes",
                t.camera_check->samples, t.camera_check->peak_objects, t.camera_check->options.reserve, t.camera_check->peak_palettes);
        else ImGui::TextDisabled("Scan incomplete");
        if (current && !busy) {
            for (int board = 0; board < 2; ++board) {
                double ms = t.camera_check->budget[board].ms;
                float used = float(ms / kStageArtWarnMs);
                ImVec4 color = ms > kStageArtOverMs ? ImVec4(.98f, .48f, .42f, 1) : ms > kStageArtWarnMs ? ImVec4(.85f, .73f, .47f, 1) : ImVec4(.45f, .78f, .52f, 1);
                char label[96];
                snprintf(label, sizeof label, "%s peak %.2f ms | target %.1f ms",
                         kStageBudgetBoards[board].name, ms, kStageArtWarnMs);
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, color);
                ImGui::ProgressBar(used > 1 ? 1 : used, ImVec2(-FLT_MIN, 0), label);
                ImGui::PopStyleColor();
            }
            ImGui::TextDisabled("Static art estimate | late frames from about %.1f ms", kStageArtOverMs);
        }
        if (!t.camera_check_error.empty()) ImGui::TextWrapped("%s", t.camera_check_error.c_str());
        if (t.camera_check && !t.camera_check->error.empty()) ImGui::TextWrapped("%s", t.camera_check->error.c_str());
        if (t.camera_check && t.camera_check->cancelled) ImGui::TextDisabled("Scan cancelled; no partial findings used.");
        if (ImGui::TreeNode("Camera range and assumptions")) {
            auto &o = t.camera_check_options;
            ImGui::BeginDisabled(busy);
            int x[] = {o.min_x, o.max_x}, y[] = {o.min_y, o.max_y};
            ImGui::SetNextItemWidth(240);
            if (ImGui::InputInt2("Camera X min / max", x)) { o.min_x = x[0]; o.max_x = x[1]; }
            ImGui::SetNextItemWidth(240);
            if (ImGui::InputInt2("Camera Y min / max", y)) { o.min_y = y[0]; o.max_y = y[1]; }
            ImGui::SetNextItemWidth(160); ImGui::InputInt("Sample step (px)", &o.step);
            ImGui::SetNextItemWidth(160); ImGui::InputInt("Reserve for fighters / effects / actors", &o.reserve);
            ImGui::Checkbox("Assume all stage blocks are packed raw", &o.all_raw);
            ImGui::EndDisabled();
            ImGui::TextWrapped("The initial range uses the authored start, world width and %d px of jump headroom. Samples include both endpoints (up to 2048 positions). Timing charges full visible block rectangles, including editor-hidden placements. Use the default zero-compressed rate for mixed or unknown packing. Runtime actors and animation require a packed-build check.", BDD_CORE_MK2_STAGE_JUMP_HEADROOM);
            ImGui::TreePop();
        }
        // Option edits invalidate findings immediately, not one render later.
        refresh_checks(t);
    }
    void authoring_checks(Tab &t) {
        refresh_checks(t);
        ImGui::SeparatorText("Authoring checks");
        camera_check_controls(t);
        export_check_controls(t);
        ImGui::Text("%d errors  /  %d warnings", t.info_errors, t.info_warnings);
        ImGui::SameLine();
        if (ImGui::SmallButton("Copy report")) {
            std::string report = "bddtool authoring checks: " + t.document.state().name + "\n";
            report += "Static source checks only; not runtime or packed-build verification.\n";
            if (t.camera_check && camera_check_current(*t.camera_check, t.document.state(), t.camera_check_options))
                report += camera_check_report(*t.camera_check);
            else report += "Camera/resource scan not current (not run, incomplete or stale).\n";
            if (export_check_current(t)) {
                report += "Export/source disk check: " + t.export_check->checked_at + "\n";
                report += t.export_check->matches() ? "Reviewed file bytes matched at check time.\n" : "Reviewed file check has findings.\n";
            } else report += "Export/source disk check: no matching observation.\n";
            report += "Generated tables, program/video ROM source freshness and emulator appearance are not established by source checks.\n";
            for (const auto &issue : t.check_issues) {
                report += std::string(issue.error ? "ERROR" : "WARNING") + " [" + issue_group_name(issue.group) + "] " + issue.message;
                if (issue.object) report += " [placement " + std::to_string(issue.object) + "]";
                if (issue.has_camera) report += " [camera " + std::to_string((int)issue.camera.x) + "," + std::to_string((int)issue.camera.y) + "]";
                report += "\n  Next: " + issue.next_step + "\n";
            }
            if (t.check_issues.empty()) report += "No current authoring issues.\n";
            ImGui::SetClipboardText(report.c_str()); toast("All authoring findings copied");
        }
        check_report_point = item_center();
        ImGui::SameLine(); ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Findings include hidden artwork and unplaced assets.\nSave maintains counts, companions and backups, then verifies file readback.\nGame export prepares X-order on its own copy.");
        canvas_fix_button(t);
        ImGui::SetNextItemWidth(130);
        ImGui::Combo("##check-severity", &t.check_severity, "All severities\0Errors\0Warnings\0");
        ImGui::SameLine(); ImGui::SetNextItemWidth(170);
        ImGui::Combo("##check-group", &t.check_group, "All categories\0References\0Artwork / palettes\0LOAD2\0Layers\0Camera / resources\0Export / sources\0");
        t.check_filter.Draw("Search findings", std::min(260.0f, ImGui::GetContentRegionAvail().x - 130));
        // Keep export controls reachable even when a file has hundreds of bad references.
        float height = std::clamp(ImGui::GetContentRegionAvail().y * .55f, 150.0f, 360.0f);
        ImGui::BeginChild("authoring-findings", ImVec2(0, height), ImGuiChildFlags_Border);
        int shown = 0;
        for (size_t i = 0; i < t.check_issues.size(); ++i) {
            const auto &issue = t.check_issues[i];
            if (t.check_severity == 1 && !issue.error) continue;
            if (t.check_severity == 2 && issue.error) continue;
            if (t.check_group && t.check_group != (int)issue.group + 1) continue;
            std::string searchable = issue.message + " " + issue.next_step + " " + issue_group_name(issue.group);
            if (!t.check_filter.PassFilter(searchable.c_str())) continue;
            ++shown; ImGui::PushID((int)i);
            ImGui::TextColored(issue.error ? ImVec4(.98f, .48f, .42f, 1) : ImVec4(.85f, .73f, .47f, 1),
                               "%s / %s", issue.error ? "ERROR" : "REVIEW", issue_group_name(issue.group));
            ImGui::TextWrapped("%s", issue.message.c_str());
            ImGui::TextWrapped("%s", issue.next_step.c_str());
            if (issue.repair_canvas) canvas_fix_button(t, issue.image_slot);
            if (issue.group == IssueGroup::Export) {
                if (ImGui::SmallButton("Review game export")) t.jump_to_export = true;
                if (shown == 1) export_review_point = item_center();
            }
            if (issue.has_camera) {
                ImGui::TextDisabled("Sample camera: %.0f, %.0f", issue.camera.x, issue.camera.y);
                if (ImGui::SmallButton("View camera")) {
                    view_issue_camera(t, issue);
                    toast("Sampled camera selected. Hidden artwork remains hidden in the editor.");
                }
                if (shown == 1) camera_jump_point = item_center();
            }
            if (issue.object || issue.plane >= 0) {
                if (ImGui::SmallButton(issue.object ? "Locate placement" : "Open layer")) locate_issue(t, issue);
                if (shown == 1) check_locate_point = item_center();
            }
            if (issue.image_slot >= 0) {
                if (issue.object || issue.plane >= 0) ImGui::SameLine();
                if (ImGui::SmallButton("Open artwork")) {
                    t.asset = issue.image_slot; t.reveal_asset = true; search[0] = 0; page = 1;
                }
                if (shown == 1) check_artwork_point = item_center();
            }
            if (issue.palette >= 0 && issue.image_slot >= 0 &&
                t.document.state().assets->data.palettes[issue.palette].count >= 1 &&
                t.document.state().assets->data.palettes[issue.palette].count <= 256) {
                if (issue.object || issue.plane >= 0 || issue.image_slot >= 0) ImGui::SameLine();
                if (ImGui::SmallButton("Inspect palette")) {
                    if (issue.image_slot >= 0) t.asset = issue.image_slot;
                    open_palette_editor(t, issue.palette);
                }
            }
            ImGui::Spacing(); ImGui::Separator(); ImGui::PopID();
        }
        check_visible_count = shown;
        if (!shown) ImGui::TextWrapped(t.check_issues.empty()
            ? "No current authoring issues. Runtime appearance, animation and packed output still need build/game validation."
            : "No findings match these filters.");
        ImGui::EndChild();
    }
