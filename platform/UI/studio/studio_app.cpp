#include "UI/studio/studio_app.h"
#include "UI/assets/app_icon.h"
#include "UI/dialogs/native_file_dialogs.h"
#include "Core/editor_project_storage.h"
#include "Core/studio_game_export.h"
#include "Core/studio_game_build.h"
#include "Core/studio_animation.h"
#include "Core/studio_floor.h"
#include "Core/img_format.h"
#include "Core/studio_mk3_layout.h"
#include "Core/studio_animation_optimizer.h"
#include "Core/studio_optimizer.h"
#include "Core/studio_rom_receipt.h"
#include "Core/studio_art_audit.h"
#include "Core/studio_visibility.h"
#include "Core/studio_camera_checks.h"
#include "Core/studio_share.h"
#include "Core/studio_composite.h"
#include "Core/studio_palette_adjust.h"
#include "Core/studio_sprite_sheet.h"
#include "Core/studio_tga_export.h"
#include "Core/studio_palette_file.h"
#include "Core/studio_image_replace.h"
#include "Core/studio_palette_usage.h"
#include "Core/studio_view_compare.h"
#include "Core/studio_runtime_actors.h"
#include "Core/studio_library_audit.h"
#include "Core/studio_recent_files.h"
#include "Core/studio_palette_cycle.h"
#include "Core/app_version.h"
#include <future>
#include <fstream>
#include "libs/stb_image.h"
#include "libs/stb_image_write.h"
#include "imgui.h"
#include "imgui_impl_sdl2.h"
#include "imgui_impl_sdlrenderer2.h"
#include <SDL.h>
#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

namespace studio {
namespace fs = std::filesystem;
namespace {
// Dominant blue sampled from appicon.png (#2580DE).
const ImVec4 accent(37.0f / 255, 128.0f / 255, 222.0f / 255, 1.0f);
const ImU32 selection_color = IM_COL32(37, 128, 222, 255);
ImVec4 accent_surface(float strength) {
    return ImVec4(.084f + (accent.x - .084f) * strength, .102f + (accent.y - .102f) * strength,
                  .123f + (accent.z - .123f) * strength, 1);
}
const char *stage_filter = "Midway backgrounds\0*.BDB;*.BDD;*.bdb;*.bdd\0All files\0*.*\0";
ImVec2 vec(Point p) { return ImVec2((float)p.x, (float)p.y); }
Point point(ImVec2 p) { return {p.x, p.y}; }
Point item_center() {
    auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    return {(a.x + b.x) / 2, (a.y + b.y) / 2};
}
bool has(const std::vector<ObjectId> &ids, ObjectId id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}
std::string document_title(const Document &document) {
    return document.path().empty() ? document.state().name :
           fs::u8path(document.path()).stem().u8string();
}
// Before/after review settings shared by stage comparison and artwork replacement.
enum class CompareMode { SideBySide, Wipe, Toggle, Blink, Overlay, Difference };
struct CompareView {
    CompareMode mode = CompareMode::Wipe;
    bool after = true;
    float split = .5f, blink = .5f, opacity = .5f;
};
struct Tab {
    struct ImportFile {
        std::string path, problem;
        int width = 0, height = 0;
        bool selected = false;
        int image = -1, palette = -1;
        uint64_t original = 0;
    };
    std::vector<ImportFile> batch_files;
    std::string batch_folder, batch_error;
    bool batch_replacing = false;
    std::vector<std::pair<int, std::vector<uint8_t>>> batch_replacements;
    bool batch_requested = false, batch_reuse = true;
    AssetBank batch_input;
    std::shared_ptr<const AssetBank> batch_before, batch_preview;
    uint64_t batch_revision = 0;
    uint64_t id = 0;
    Document document;
    bool backdrop_preview = false, backdrop_enabled = false;
    float backdrop_rgb[3] = {};
    char share_name[64] = {}, share_author[96] = {}, share_description[512] = {}, share_sources[512] = {}, share_license[128] = {}, share_tested[256] = {};
    bool share_requested = false, share_show_result = false;
    bool composite_requested = false, composite_metadata = true, composite_backdrop = false;
    int composite_scope = 2;
    bool sheet_requested = false, sheet_metadata = true, sheet_selection_metadata = false;
    int sheet_scope = 2, sheet_columns = 8, sheet_padding = 2;
    std::vector<int> sheet_image_ids;
    std::future<ShareBundle> share_job;
    std::unique_ptr<ShareBundle> share_bundle;
    std::shared_ptr<const AssetBank> info_assets;
    OptimizeBudget info_budget;
    uint64_t info_revision = UINT64_MAX;
    int info_errors = 0, info_warnings = 0;
    std::vector<Issue> check_issues, authoring_issues;
    CameraCheckOptions camera_check_options;
    std::future<CameraCheck> camera_check_job;
    std::shared_ptr<OptimizeProgress> camera_check_progress;
    std::unique_ptr<CameraCheck> camera_check;
    std::string camera_check_error;
    std::shared_ptr<const AssetBank> check_assets;
    uint64_t check_revision = UINT64_MAX;
    ImGuiTextFilter check_filter;
    int check_severity = 0, check_group = 0;
    ObjectId focus_object = 0;
    bool reveal_asset = false;
    std::vector<std::pair<std::string, std::string>> info_files;
    Viewport view;
    std::vector<ObjectId> selected;
    int plane = 0, solo = -1, asset = 0;
    bool focus_layer_name = false;
    std::set<int> selected_assets;
    int asset_anchor = -1;
    std::vector<int> delete_assets;
    bool request_asset_delete = false;
    ObjectId remove_placement = 0;
    std::unique_ptr<AnimationLibrary> import_library;
    std::vector<uint8_t> import_selected;
    ImGuiTextFilter import_filter;
    bool import_requested = false, palette_requested = false, block_requested = false;
    bool replace_requested = false;
    bool canvas_requested = false;
    int canvas_image_id = -1, canvas_edges[4] = {};
    bool resize_requested = false, resize_keep_ratio = true;
    ResizeTarget resize_target;
    Rect resize_original;
    int resize_width = 0, resize_height = 0;
    uint64_t resize_revision = 0;
    ObjectId canvas_context_placement = 0;
    State replace_draft;
    std::shared_ptr<const AssetBank> replace_original;
    uint64_t replace_revision = 0;
    int replace_image_id = -1, replace_palette = -1;
    CompareView replace_compare{CompareMode::SideBySide};
    bool group_requested = false, group_on_layer = false;
    char group_name[49] = {};
    GroupPlacement group_options;
    // Runtime actor sidecar: editor-side only, never part of the document or its save.
    RuntimeActorSet actors, actors_pending_base;
    std::vector<RuntimeActorSet> actors_undo, actors_redo;
    std::shared_ptr<RuntimeArtIndex> actor_index;
    std::shared_ptr<RuntimeArt> actor_art;
    std::set<std::string> actor_art_labels;
    std::string actors_path, actors_status, actor_index_dir;
    bool actors_loaded = false, actors_dirty = false, actors_open = false, actors_pending = false;
    bool actors_show = true, actors_simulate = false, actors_labels = true, actors_playing = true;
    bool actors_onion = false, actors_isolate = false;
    int actor_selected = -1;
    double actor_ticks = 0;
    float actor_speed = 1, actor_onion_alpha = .28f;
    char actor_frame_label[64] = {};
    std::string replace_source;
    int edit_palette = 0, edit_color = 1, edit_image = -1, block_zoom = 8;
    bool block_grid = true, block_painting = false, block_dirty = false;
    int block_last_x = 0, block_last_y = 0;
    BddCorePalette palette_draft{};
    BddCorePalette palette_adjust_base{};
    PaletteAdjustment palette_adjustment;
    int palette_blend_target = -1;
    float palette_blend_amount = 0.0f;
    bool palette_cycle = false;
    int palette_cycle_first = 1, palette_cycle_last = 1;
    float palette_cycle_hz = 8.f;
    double palette_cycle_seconds = 0;
    uint64_t palette_cycle_revision = 1;
    std::shared_ptr<const AssetBank> edit_original;
    State block_draft;
    std::vector<std::vector<uint8_t>> block_undo, block_redo;
    bool fit = true, source = false, camera_preview = false, move_layer = false, hand_tool = false;
    bool show_budget = false;
    Point camera;
    int camera_ground = 230;
    double next_recovery = 0;
    uint64_t recovered_revision = 0;
    char game_root[1024] = {}, game_label[96] = {};
    ImGuiTextFilter rom_slot_filter;
    std::unique_ptr<GameExport> game_export;
    std::future<ExportFreshness> export_check_job;
    std::unique_ptr<ExportFreshness> export_check;
    bool jump_to_export = false, export_check_pending = false;
    uint64_t export_check_version = 0, export_job_version = 0;
    GameBuild game_build;
    char reviewed_job[2048] = {};
    bool reviewed_build = false;
    std::string reviewed_output;
    AnimationPreview animation;
    FloorPreview floor;
    FloorPreview floor_alternative;
    FloorLibrary floor_library;
    uint64_t floor_library_generation = 0;
    FloorLibraryDiscovery floor_libraries;
    FloorComparison floor_comparison;
    std::shared_ptr<const AssetBank> floor_compared_art, floor_compared_runtime;
    ImGuiTextFilter floor_filter;
    int floor_choice = -1;
    bool floor_use_library = false, floor_library_open = false;
    std::string floor_library_root, floor_library_error;
    Mk3Layout mk3_layout;
    bool layout_requested = false, layout_remember = true;
    char layout_source[1024] = {};
    std::string floor_root, floor_error;
    bool show_floor = true, floor_requested = false;
    State floor_draft;
    int floor_x = 0, floor_y = 230, floor_width = 800;
    std::string animation_root;
    std::future<AnimationAnalysis> animation_analysis_job;
    std::shared_ptr<OptimizeProgress> animation_analysis_progress;
    std::unique_ptr<AnimationAnalysis> animation_analysis;
    std::string animation_analysis_root;
    std::unique_ptr<AnimationLibrary> animation_library;
    std::vector<uint8_t> animation_library_selected;
    char animation_library_filter[64] = {};
    int animation_library_ticks = 5;
    bool animation_library_open = false;
    int animation_alternative = 0, animation_analysis_step = 0;
    bool animation_analysis_play = true, animation_piece_outlines = false;
    double animation_analysis_time = 0;

    bool show_animation = true, play_animation = true;
    double animation_seconds = 0;
    OptimizeOptions optimize_options;
    bool audit_review = false;
    std::string audit_review_file, audit_review_mode;
    int64_t audit_review_saved = -1, audit_review_preserve_saved = -1;
    std::shared_ptr<OptimizeProgress> optimize_progress;
    std::future<OptimizationPlan> optimize_job;
    std::unique_ptr<OptimizationPlan> optimize_plan;
    std::unique_ptr<PaletteConsolidation> palette_plan;
    int optimize_choice = 0, optimize_palette = 0, optimize_family_image = -1;
    bool optimize_static_palettes = false, palette_slots_reviewed = false, optimize_cuts = true;
    bool manual_split_plan = false;
    bool manual_split_reuse = true;
    std::vector<int> manual_split_x_cuts, manual_split_y_cuts;
    std::string manual_split_error;
    std::future<ManualSplitSuggestion> manual_split_job;
    std::shared_ptr<OptimizeProgress> manual_split_progress;
    bool compare_open = false, compare_pattern = false;
    CompareView compare;
    Point compare_camera;
    Viewport heat_view;
    bool heat_fit = true;
    int heat_kind = 0;
    std::vector<OptimizeRegion> heat_regions;
    std::future<RomReceipt> receipt_job;
    bool receipt_to_baseline = false;
    std::unique_ptr<RomReceipt> receipt_before, receipt_after;
    std::future<ArtAudit> audit_job;
    std::shared_ptr<OptimizeProgress> audit_progress;
    std::unique_ptr<ArtAudit> art_audit;
    int audit_choice = -1;
    bool audit_unplaced_only = true;
    VisibilityOptions visibility_options;
    std::future<VisibilityPlan> visibility_job;
    std::shared_ptr<OptimizeProgress> visibility_progress;
    std::unique_ptr<VisibilityPlan> visibility_plan;
    State visibility_masks;
    Viewport visibility_view;
    Point visibility_camera;
    Point visibility_size;
    bool visibility_fit = true, visibility_confirmed = false, compare_visibility = false;
    int visibility_filter = 0, visibility_choice = -1;
    int optimize_mode = 0, pattern_palette = 0;
    PatternOptions pattern_options;
    std::future<PatternPlan> pattern_job;
    std::unique_ptr<PatternPlan> pattern_plan;
    std::future<PatternSearch> pattern_search_job;
    std::shared_ptr<OptimizeProgress> pattern_progress;
    std::unique_ptr<PatternSearch> pattern_search;
    int pattern_proposal = 0;
    bool pattern_differences = false;
    float pattern_zoom = 1.0f;
    State pattern_source_cache;
    std::shared_ptr<const AssetBank> pattern_input;
    uint64_t pattern_revision = 0;
    int pattern_source_plane = -2;
    std::string pattern_source_error;
    ~Tab() {
        if (camera_check_progress) camera_check_progress->cancel = true;
        if (animation_analysis_progress) animation_analysis_progress->cancel = true;
        if (optimize_progress)
            optimize_progress->cancel = true;
        if (pattern_progress)
            pattern_progress->cancel = true;
        if (audit_progress)
            audit_progress->cancel = true;
        if (visibility_progress)
            visibility_progress->cancel = true;
    }
};
struct AssetPayload {
    uint64_t tab;
    int slot;
};
struct TextureCache {
    SDL_Renderer *renderer = nullptr;
    bool palette_alpha = false; // Overlay masks only; authored indexed art stays opaque above zero.
    std::shared_ptr<const AssetBank> bank;
    std::map<std::tuple<int, int, uint64_t>, SDL_Texture *> values;
    void clear() {
        for (auto kv : values)
            SDL_DestroyTexture(kv.second);
        values.clear();
        bank.reset();
    }
    SDL_Texture *get(const State &s, int slot, int palette,
                     const BddCorePalette *override_palette = nullptr, uint64_t variant = 0) {
        if (bank != s.assets) {
            clear();
            bank = s.assets;
        }
        if (!bank || slot < 0 || slot >= (int)bank->data.images.size())
            return nullptr;
        if (palette < 0 || palette >= (int)bank->data.palettes.size())
            return nullptr;
        auto key = std::make_tuple(slot, palette, variant);
        auto found = values.find(key);
        if (found != values.end())
            return found->second;
        const auto &im = bank->data.images[slot];
        const auto &pal = override_palette ? *override_palette : bank->data.palettes[palette];
        std::vector<uint8_t> rgba((size_t)im.w * im.h * 4);
        if (!bdd_core_indexed_to_rgba(im.pix.data(), im.w, im.h, pal.argb, pal.count, rgba.data(),
                                      rgba.size()))
            return nullptr;
        if (palette_alpha)
            for (size_t i = 0; i < im.pix.size(); i++)
                rgba[i * 4 + 3] = im.pix[i] < pal.count ? (uint8_t)(pal.argb[im.pix[i]] >> 24) : 0;
        SDL_Texture *tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
                                             SDL_TEXTUREACCESS_STATIC, im.w, im.h);
        if (!tex)
            return nullptr;
        SDL_UpdateTexture(tex, nullptr, rgba.data(), im.w * 4);
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        values[key] = tex;
        return tex;
    }
};
// One rendered comparison texture, rebuilt only when its inputs change.
struct DiffTexture {
    SDL_Renderer *renderer = nullptr;
    SDL_Texture *texture = nullptr;
    std::vector<uint64_t> key;
    ViewDifference diff;
    void clear() {
        if (texture) SDL_DestroyTexture(texture);
        texture = nullptr; key.clear(); diff = {};
    }
    template <class Build> SDL_Texture *get(std::vector<uint64_t> next, Build build) {
        if (!key.empty() && next == key) return texture;
        clear(); key = std::move(next); diff = build();
        if (diff.width <= 0) return nullptr;
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC,
                                    diff.width, diff.height);
        if (!texture) return nullptr;
        SDL_UpdateTexture(texture, nullptr, diff.rgba.data(), diff.width * 4);
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        return texture;
    }
};
class App {
  public:
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    float canvas_rgb[3] = {20.f / 255, 25.f / 255, 31.f / 255};
    TextureCache textures;
    TextureCache block_textures;
    TextureCache replace_textures;
    TextureCache animation_textures;
    TextureCache floor_textures, floor_draft_textures;
    struct FloorThumbnail {
        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture{nullptr, SDL_DestroyTexture};
        std::string error;
        int width = 0, height = 0, last_frame = -1;
    };
    std::map<int, FloorThumbnail> floor_thumbnails;
    uint64_t floor_thumbnail_tab = 0, floor_thumbnail_generation = 0;
    int floor_thumbnail_budget = 0;
    TextureCache animation_analysis_before, animation_analysis_after;
    TextureCache optimize_before_textures, optimize_after_textures;
    TextureCache compare_before_textures, compare_after_textures;
    DiffTexture compare_diff, compare_overlay, replace_diff;
    std::vector<TextureCache> actor_textures; // One per runtime actor art source.
    TextureCache visibility_textures, visibility_before_textures;
    std::vector<std::unique_ptr<Tab>> tabs;
    int active = -1, page = 0, select_tab = -1;
    uint64_t next_tab = 1;
    bool running = true, grid = false, snap = true, tray = true, quit_pending = false;
    float tray_height = 0, tray_drag_start = 0;
    Point smoke_delete_assets, smoke_tray_grip, smoke_sheet_button, smoke_sheet_export;
    std::map<int, Point> smoke_asset_tiles;
    int close_pending = -1;
    bool show_recovery = false;
    bool library_audit_open = false, library_audit_incomplete = false, library_audit_active = false;
    bool library_audit_runner_open = false, library_audit_completion_handled = false;
    LibraryAuditReport library_audit;
    GameBuild library_audit_job;
    std::string library_audit_output, library_audit_log;
    char library_audit_game[1024] = {}, library_audit_parent[1024] = {};
    int library_audit_selected = -1;
    char library_audit_filter[96] = {};
    RecentStages recent_stages;
    std::string recent_stages_file;
    std::string error, message, smoke_dir;
    char search[96] = {};
    double message_until = 0;
    bool dragging = false, marquee = false, moved = false;
    bool panning = false, pan_moved = false, pan_clear_click = false;
    int pan_button = 0;
    Point pan_mouse, pan_origin;
    struct ScrollDrag { double low = 0, high = 0, offset = 0; } scroll_drag[2];
    Rect canvas_scrollbars[2];
    int drag_plane = -1;
    ObjectId clicked_object = 0;
    Point drag_start, drag_last;
    std::vector<ObjectId> drag_selection;
    Rect canvas_rect;
    Point animation_pause_point, animation_next_point, animation_library_edit_point, animation_library_close_point;
    Point block_paint_point, block_apply_point, palette_apply_point, import_apply_point;
    Point batch_review_point, batch_import_point, batch_cancel_point;
    bool about_requested = false;
    Point help_menu_point, about_open_point, share_open_point, share_close_point, share_build_point, share_copy_point, about_close_point;
    bool share_submission_enabled = false;
    Point export_check_point, export_review_point;
    float export_section_y = 0;
    Point check_fix_point, check_locate_point, check_artwork_point, check_report_point, camera_scan_point, camera_jump_point;
    Point smoke_budget_toggle;
    Point smoke_stage_checks;
    size_t smoke_hud_findings = 0;
    Point smoke_canvas_resize, smoke_apply_resize;
    double smoke_budget_ms = 0;
    size_t smoke_budget_outlines = 0;
    std::map<int, Point> smoke_layer_rows;
    std::map<ObjectId, Point> smoke_placement_rows, smoke_outside_rows;
    Point floor_open_point, floor_asset_point, floor_add_point, floor_close_point;
    Point floor_library_next_point, floor_library_restore_point, floor_library_art_point;
    Point floor_library_selector_point, floor_library_second_point;
    Point floor_library_first_row_point;
    Point background_open_point, background_apply_point, background_cancel_point;
    Point layout_open_point, layout_review_point, layout_apply_point, layout_close_point;
    std::map<std::string, std::string> layout_sources;
    int check_visible_count = 0;
    Tab *tab() { return active >= 0 && active < (int)tabs.size() ? tabs[active].get() : nullptr; }
    void toast(const std::string &text) {
        message = text;
        message_until = ImGui::GetTime() + 5;
    }
    void add(Document d) {
        cancel_gesture();
        auto t = std::make_unique<Tab>();
        t->id = next_tab++;
        t->document = std::move(d);
        auto folder = fs::u8path(t->document.path()).parent_path().u8string();
        auto remembered = layout_sources.find(folder);
        if (!folder.empty() && remembered != layout_sources.end()) {
            std::snprintf(t->layout_source, sizeof t->layout_source, "%s", remembered->second.c_str());
            if (!t->document.has_layout() && t->document.notice().empty() && !t->document.dirty()) {
                t->mk3_layout = read_mk3_layout(t->document, remembered->second);
                if (t->mk3_layout.valid()) t->document.seed_runtime(t->mk3_layout.planes, t->mk3_layout.start_x, t->mk3_layout.start_y, t->mk3_layout.ground, t->mk3_layout.backdrop);
            }
        }
        if (t->document.state().runtime_profile == "mk3cave") {
            t->optimize_options.compact_palettes = false;
            t->optimize_options.max_added_objects = 24;
        }
        t->camera = {(double)t->document.state().start_x, (double)t->document.state().start_y};
        t->camera_ground = t->document.state().ground;
        t->camera_check_options.min_x = std::min(0, t->document.state().start_x);
        t->camera_check_options.max_x = std::max(t->document.state().start_x, t->document.state().world_w - 400);
        t->camera_check_options.max_y = t->document.state().start_y;
        t->camera_check_options.min_y = t->camera_check_options.max_y - BDD_CORE_MK2_STAGE_JUMP_HEADROOM;
        t->visibility_options = {t->document.state().start_x,
            std::max(t->document.state().start_x, t->document.state().world_w - 400),
            t->document.state().start_y, t->document.state().start_y};
        t->visibility_camera = t->camera;
        // Runtime bindings improve fidelity, but standalone/unfinished maps still get an
        // editable 1:1 camera instead of losing camera authoring entirely.
        t->camera_preview = t->document.state().has_bdb && !t->document.state().objects.empty();
        t->next_recovery = ImGui::GetTime() + 60;
        if (!t->document.path().empty()) {
            auto root = fs::u8path(t->document.path()).parent_path().parent_path();
            if (fs::is_regular_file(root / "src" / "BGND.ASM") ||
                fs::is_regular_file(root / "src-refactor" / "src" / "BGND.ASM"))
                std::snprintf(t->game_root, sizeof t->game_root, "%s", root.u8string().c_str());
        }
        if (t->document.state().planes.empty())
            t->plane = -1;
        t->animation = load_animation_preview(t->document, t->game_root);
        t->animation_root = t->game_root;
        load_runtime_actors(*t);
        if (!t->layout_source[0] && !t->document.path().empty()) {
            auto parent = fs::u8path(t->document.path()).parent_path();
            for (const auto &candidate : {parent / "MKBT.ASM", parent.parent_path() / "src" / "MKBT.ASM"})
                if (fs::is_regular_file(candidate)) {
                    std::snprintf(t->layout_source, sizeof t->layout_source, "%s", candidate.u8string().c_str()); break;
                }
        }
        reload_floor(*t);
        bool assets = !t->document.state().has_bdb;
        tabs.push_back(std::move(t));
        active = (int)tabs.size() - 1;
        select_tab = active;
        page = assets ? 1 : 0;
    }
    void open(const std::string &path) {
        try {
            Document d;
            if (!d.load(path, error))
                return;
            for (size_t i = 0; i < tabs.size(); i++) {
                std::error_code ec;
                if (!tabs[i]->document.path().empty() &&
                    fs::equivalent(fs::u8path(d.path()), fs::u8path(tabs[i]->document.path()),
                                   ec)) {
                    cancel_gesture();
                    active = (int)i;
                    select_tab = active;
                    return;
                }
            }
            read_runtime_defaults(d);
            add(std::move(d));
            remember_stage(path);
        } catch (const std::exception &e) {
            error = e.what();
        }
    }
    void remember_stage(const std::string &path) {
        if (path.empty() || recent_stages_file.empty() || !smoke_dir.empty()) return;
        recent_stages.add(path);
        std::string why;
        if (!recent_stages.save(recent_stages_file, why)) error = why;
    }
    void forget_stage(size_t index) {
        recent_stages.erase(index);
        std::string why;
        if (!recent_stages.save(recent_stages_file, why)) error = why;
    }
    void open_dialog() {
        char path[1024] = {};
        if (file_dialog_open("Open background", stage_filter, path, sizeof path))
            open(path);
    }
    bool save(Tab &t, bool save_as = false) {
        if (t.document.transaction_active()) {
            error = "Finish or cancel the current drag before saving.";
            return false;
        }
        std::string path = t.document.path();
        if (path.empty() || save_as) {
            char selected_path[1024] = {};
            std::snprintf(selected_path, sizeof selected_path, "%s",
                          path.empty() ? (t.document.state().name +
                                          (t.document.state().has_bdb ? ".BDB" : ".BDD"))
                                             .c_str()
                                       : path.c_str());
            if (!file_dialog_save_ext("Save background", stage_filter,
                                      t.document.state().has_bdb ? "BDB" : "BDD", selected_path,
                                      sizeof selected_path))
                return false;
            path = selected_path;
        }
        for (const auto &other : tabs)
            if (other.get() != &t && !other->document.path().empty()) {
                std::error_code ec;
                auto target = fs::weakly_canonical(fs::u8path(path));
                target.replace_extension();
                auto other_path = fs::weakly_canonical(fs::u8path(other->document.path()));
                other_path.replace_extension();
                if (target == other_path ||
                    fs::equivalent(fs::u8path(path), fs::u8path(other->document.path()), ec)) {
                    error = "That file is open in another tab. Choose another save location.";
                    return false;
                }
            }
        if (!t.document.save(path, error))
            return false;
        remember_stage(path);
        toast("Saved background and local layer layout");
        return true;
    }
    void import_image(const std::string &path) {
        error.clear();
        if (!tab())
            add(Document::empty());
        cancel_gesture();
        auto ext = fs::u8path(path).extension().u8string();
        for (auto &c : ext) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (ext == ".img") {
            auto library = inspect_animation_library(path);
            if (!library.error.empty()) { error = library.error; return; }
            tab()->import_selected.assign(library.images.size(), 0);
            tab()->import_library = std::make_unique<AnimationLibrary>(std::move(library));
            tab()->import_filter.Clear(); tab()->import_requested = true;
            return;
        }
        int w = 0, h = 0, n = 0;
        if (!stbi_info(path.c_str(), &w, &h, &n) || w > 4096 || h > 4096) {
            error = "Cannot import this image; maximum dimensions are 4096 x 4096.";
            return;
        }
        auto *rgba = stbi_load(path.c_str(), &w, &h, &n, 4);
        if (!rgba) {
            error = "Could not decode the image.";
            return;
        }
        int id = 0;
        bool ok =
            tab()->document.import_rgba(fs::u8path(path).stem().u8string(), w, h, rgba, error, id);
        stbi_image_free(rgba);
        if (ok) {
            tab()->asset = (int)tab()->document.state().assets->data.images.size() - 1;
            page = 1; search[0] = 0;
            tray = true;
            toast("Image imported. Drag it from Assets into a layer.");
        }
    }
    void import_dialog() {
        auto paths = file_dialog_open_multiple("Import PNG or IMG artwork",
            "Artwork (PNG, IMG, TGA, BMP)\0*.png;*.PNG;*.img;*.IMG;*.tga;*.TGA;*.bmp;*.BMP\0");
        import_selected_files(paths);
    }
    void import_selected_files(const std::vector<std::string> &paths) {
        if (paths.empty()) return;
        std::vector<fs::path> rasters;
        std::vector<std::string> libraries;
        std::set<std::string> seen;
        for (const auto &chosen : paths) {
            if (!seen.insert(chosen).second) continue;
            auto path = fs::u8path(chosen);
            auto ext = path.extension().u8string();
            for (auto &c : ext) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
            if (ext == ".img") libraries.push_back(chosen);
            else if (ext == ".png" || ext == ".tga" || ext == ".bmp") rasters.push_back(path);
            else { error = "Choose PNG, TGA, BMP or IMG artwork."; return; }
        }
        if (rasters.size() > 2048 || libraries.size() > 256) {
            error = "Select up to 2048 raster files and 256 IMG libraries at a time.";
            return;
        }
        if (rasters.size() + libraries.size() == 1) {
            import_image(rasters.empty() ? libraries.front() : rasters.front().u8string());
            return;
        }
        if (!rasters.empty()) open_import_files(rasters, "Files selected in the artwork picker", true);
        if (libraries.empty()) return;
        if (!tab()) add(Document::empty());
        cancel_gesture();
        AnimationLibrary combined;
        combined.path = std::to_string(libraries.size()) + " selected IMG libraries";
        for (const auto &path : libraries) {
            auto library = inspect_animation_library(path);
            if (!library.error.empty())
                combined.images.push_back({fs::u8path(path).filename().u8string(), library.error,
                                           0, 0, 0, 0, 0, path, false});
            else
                for (auto &image : library.images) combined.images.push_back(std::move(image));
            if (combined.images.size() > 4096) {
                error = "Select fewer IMG libraries. Review supports up to 4096 entries.";
                return;
            }
        }
        auto &t = *tab();
        t.import_selected.assign(combined.images.size(), 0);
        t.import_library = std::make_unique<AnimationLibrary>(std::move(combined));
        t.import_filter.Clear();
        t.import_requested = true;
    }
    void import_img_folder_dialog() {
        char path[2048] = {};
        if (!folder_dialog_open("Import IMG folder", path, sizeof path)) return;
        if (!tab()) add(Document::empty());
        auto library = inspect_animation_folder(path);
        if (!library.error.empty()) { error = library.error; return; }
        auto &t = *tab();
        t.import_selected.assign(library.images.size(), 0);
        t.import_library = std::make_unique<AnimationLibrary>(std::move(library));
        t.import_filter.Clear(); t.import_requested = true;
    }
    void import_lod_dialog() {
        char path[2048] = {};
        if (!file_dialog_open("Review IMG dependencies from LOD",
                              "LOAD2 LOD files\0*.LOD;*.lod\0All files\0*.*\0",
                              path, sizeof path)) return;
        if (!tab()) add(Document::empty());
        auto library = inspect_animation_lod(path);
        if (!library.error.empty()) { error = library.error; return; }
        auto &t = *tab(); t.import_selected.assign(library.images.size(), 0);
        size_t selected = 0;
        for (size_t i = 0; i < library.images.size() && selected < 128; ++i)
            if (library.images[i].lod_referenced && library.images[i].problem.empty()) {
                t.import_selected[i] = 1; ++selected;
            }
        t.import_library = std::make_unique<AnimationLibrary>(std::move(library));
        t.import_filter.Clear(); t.import_requested = true;
    }
    void cancel_gesture() {
        if (tab())
            tab()->document.cancel();
        dragging = marquee = moved = panning = false;
        drag_plane = -1;
        clicked_object = 0;
        drag_last = {};
    }
    void clean_selection() {
        if (!tab())
            return;
        auto &t = *tab();
        t.selected.erase(std::remove_if(t.selected.begin(), t.selected.end(),
                                        [&](ObjectId id) { return !t.document.object(id); }),
                         t.selected.end());
        if (t.plane >= (int)t.document.state().planes.size())
            t.plane = (int)t.document.state().planes.size() - 1;
        if (t.solo >= (int)t.document.state().planes.size())
            t.solo = -1;
    }
    void delete_selection(Tab &t) {
        if (dragging && !moved && clicked_object)
            t.selected = {clicked_object};
        if (t.selected.empty())
            return;
        cancel_gesture();
        if (t.document.erase(t.selected)) {
            clean_selection();
            toast(t.selected.empty() ? "Removed placements. Artwork remains in Assets."
                                     : "Removed unlocked placements. Locked placements remain.");
        } else toast("Unlock the selected placements and layers first.");
    }
    void shortcuts() {
        auto &io = ImGui::GetIO();
        if (io.WantTextInput || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId))
            return;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            if (dragging || marquee || panning)
                cancel_gesture();
            else if (tab())
                tab()->selected.clear();
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_O))
            open_dialog();
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_N))
            add(Document::empty());
        auto *t = tab();
        if (!t)
            return;
        if ((page == 0 || page == 1) && !io.KeyCtrl && !io.KeyAlt && !io.KeyShift &&
            !ImGui::GetDragDropPayload() && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
            if (page == 0) delete_selection(*t);
            else request_asset_removal(*t);
            return;
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S))
            save(*t, io.KeyShift);
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z)) {
            cancel_gesture();
            if (io.KeyShift)
                t->document.redo();
            else
                t->document.undo();
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y)) {
            cancel_gesture();
            t->document.redo();
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D)) {
            cancel_gesture();
            t->selected = t->document.duplicate(t->selected);
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A)) {
            t->selected.clear();
            for (const auto &p : t->document.scene({}, t->source, t->solo))
                if (!p.locked)
                    t->selected.push_back(p.id);
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_0))
            t->fit = true;
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_W))
            close_pending = active;
        if (!dragging && !t->source) {
            int dx = (ImGui::IsKeyPressed(ImGuiKey_RightArrow) ? 1 : 0) -
                     (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) ? 1 : 0);
            int dy = (ImGui::IsKeyPressed(ImGuiKey_DownArrow) ? 1 : 0) -
                     (ImGui::IsKeyPressed(ImGuiKey_UpArrow) ? 1 : 0);
            if (dx || dy) {
                int step = io.KeyShift ? 10 : 1;
                if (!t->selected.empty())
                    t->document.move(t->selected, dx * step, dy * step);
                else if (t->plane >= 0) {
                    t->document.begin("Move layer");
                    t->document.preview_plane(t->plane, dx * step, dy * step);
                    t->document.commit();
                }
            }
        }
        clean_selection();
    }
    void image(ImDrawList *draw, Tab &t, int slot, int palette, ImVec2 a, ImVec2 b,
               bool flipx = false, bool flipy = false, ImU32 tint = IM_COL32_WHITE) {
        BddCorePalette animated{}; const BddCorePalette *override_palette = nullptr;
        uint64_t variant = 0;
        if (t.palette_cycle && palette == t.edit_palette && palette >= 0 &&
            palette < (int)t.document.state().assets->data.palettes.size()) {
            uint64_t step = (uint64_t)std::max(0.0, std::floor(t.palette_cycle_seconds * t.palette_cycle_hz));
            uint64_t phase = step % (uint64_t)std::max(1, t.palette_cycle_last - t.palette_cycle_first + 1);
            std::string why;
            if (palette_cycle_preview(t.document.state().assets->data.palettes[palette],
                                      t.palette_cycle_first, t.palette_cycle_last, step,
                                      animated, why)) {
                override_palette = &animated;
                variant = (t.palette_cycle_revision << 32) ^ (phase + 1);
            }
        }
        auto *tex = textures.get(t.document.state(), slot, palette, override_palette, variant);
        if (!tex)
            return;
        draw->AddImage((ImTextureID)tex, a, b, ImVec2(flipx ? 1.0f : 0.0f, flipy ? 1.0f : 0.0f),
                       ImVec2(flipx ? 0.0f : 1.0f, flipy ? 0.0f : 1.0f), tint);
    }
    std::string image_name(const Tab &t, int slot) const {
        const auto &assets = *t.document.state().assets;
        if (slot < 0 || slot >= (int)assets.data.images.size())
            return "Missing image";
        if (slot < (int)assets.metadata.size() && assets.metadata[slot].label[0])
            return assets.metadata[slot].label;
        return "Image " + std::to_string(assets.data.images[slot].idx);
    }
    int asset_palette(const Tab &t, int slot) {
        int id = t.document.state().assets->data.images[slot].idx;
        for (const auto &p : t.document.state().objects)
            if (p.object.ii == id)
                return p.object.fl;
        const auto &defaults = t.document.state().assets->default_palettes;
        return slot < (int)defaults.size() ? defaults[slot] : 0;
    }
    void heading(const char *title, const char *subtitle = nullptr) {
        ImGui::TextUnformatted(title);
        if (subtitle)
            ImGui::TextDisabled("%s", subtitle);
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
    }
    void refresh_checks(Tab &t) {
        if (t.export_check_job.valid() && t.export_check_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try {
                auto observation = t.export_check_job.get();
                if (t.export_job_version == t.export_check_version) t.export_check = std::make_unique<ExportFreshness>(std::move(observation));
            } catch (const std::exception &e) { error = e.what(); }
        }
        if (t.export_check_pending && !t.export_check_job.valid()) start_export_check(t);
        const auto &s = t.document.state();
        if (t.camera_check_job.valid() && t.camera_check_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try { t.camera_check = std::make_unique<CameraCheck>(t.camera_check_job.get()); }
            catch (const std::exception &e) { t.camera_check_error = e.what(); }
        }
        if (t.check_assets != s.assets || t.check_revision != s.revision) {
            t.check_assets = s.assets; t.check_revision = s.revision;
            t.authoring_issues = t.document.validate();
        }
        t.check_issues = t.authoring_issues;
        if (t.camera_check && camera_check_current(*t.camera_check, s, t.camera_check_options))
            t.check_issues.insert(t.check_issues.end(), t.camera_check->issues.begin(), t.camera_check->issues.end());
        if (t.game_export) {
            if (!game_export_context_matches(*t.game_export, s.revision, t.game_root, t.game_label)) {
                Issue issue; issue.group = IssueGroup::Export;
                issue.message = "Reviewed export no longer matches the document, checkout or stage label";
                issue.next_step = "Review the destination and prepare a new export for the current edits.";
                t.check_issues.push_back(std::move(issue));
            } else if (export_check_current(t)) {
                t.check_issues.insert(t.check_issues.end(), t.export_check->issues.begin(), t.export_check->issues.end());
            }
        }
        std::stable_sort(t.check_issues.begin(), t.check_issues.end(), [](const Issue &a, const Issue &b) {
            return a.error != b.error ? a.error > b.error : a.group < b.group;
        });
        t.info_errors = t.info_warnings = 0;
        for (const auto &issue : t.check_issues)
            issue.error ? ++t.info_errors : ++t.info_warnings;
    }
    void file_info(Tab &t) {
        const auto &s = t.document.state();
        bool assets_changed = t.info_assets != s.assets;
        // Pixel compression estimates only change when the immutable artwork bank changes.
        if (assets_changed) {
            t.info_assets = s.assets;
            t.info_budget = optimization_budget(s);
        }
        t.info_revision = s.revision;
        refresh_checks(t);
        auto &b = t.info_budget;
        b.objects = (int)s.objects.size();
        b.table_bytes =
            (uint64_t)b.images * 10 + (uint64_t)b.objects * 8 + (uint64_t)s.planes.size() * 8;
        std::string checks = t.info_errors     ? std::to_string(t.info_errors) + " errors"
                             : t.info_warnings ? std::to_string(t.info_warnings) + " warnings"
                                               : "Checks clear";
        char detail[240];
        std::snprintf(
            detail, sizeof detail, "%zu objects  %d images  %d palettes  |  ROM ~%.1f KiB  |  %s",
            s.objects.size(), b.images, b.palettes, b.video_bits / 8192.0, checks.c_str());
        std::string label = (t.document.dirty() ? "* " : "") + s.name + "  |  " + detail;
        float right = ImGui::GetWindowContentRegionMax().x;
        float available = right - ImGui::GetCursorPosX() - 24;
        if (ImGui::CalcTextSize(label.c_str()).x > available)
            label = detail;
        if (ImGui::CalcTextSize(label.c_str()).x > available) {
            std::snprintf(detail, sizeof detail,
                          "File info  |  %zu obj  %d img  %d pal  |  ~%.1f KiB", s.objects.size(),
                          b.images, b.palettes, b.video_bits / 8192.0);
            label = detail;
        }
        if (ImGui::CalcTextSize(label.c_str()).x > available)
            label = "File info";
        float width = ImGui::CalcTextSize(label.c_str()).x;
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), right - width - 12));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.60f, .78f, 1.0f, 1));
        bool open = ImGui::BeginMenu((label + "###file-info").c_str());
        ImGui::PopStyleColor();
        if (!open) {
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("File information and estimated video ROM. Click for details.");
            return;
        }
        if (ImGui::IsWindowAppearing()) {
            t.info_files.clear();
            if (!t.document.path().empty()) {
                for (const char *ext : {".BDB", ".BDD"}) {
                    if (!s.has_bdb && std::string(ext) == ".BDB")
                        continue;
                    auto path = fs::u8path(t.document.path());
                    path.replace_extension(ext);
                    std::error_code ec;
                    if (!fs::exists(path, ec))
                        path.replace_extension(std::string(ext) == ".BDB" ? ".bdb" : ".bdd");
                    auto bytes = fs::file_size(path, ec);
                    char size[80];
                    if (ec)
                        std::snprintf(size, sizeof size, "Unavailable");
                    else
                        std::snprintf(size, sizeof size, "%.1f KiB (%llu bytes)", bytes / 1024.0,
                                      (unsigned long long)bytes);
                    t.info_files.emplace_back(path.u8string(), size);
                }
            }
        }
        ImGui::TextUnformatted(s.name.c_str());
        ImGui::TextDisabled("%s  |  %s", s.has_bdb ? "BDB + BDD stage" : "BDD artwork",
                            t.document.dirty() ? "Unsaved changes" : "Saved");
        ImGui::Separator();
        ImGui::Text("%zu objects   %d images   %d palettes   %zu layers", s.objects.size(),
                    b.images, b.palettes, s.planes.size());
        if (s.has_bdb)
            ImGui::Text("World %d x %d   |   Start %d, %d   |   Ground %d", s.world_w, s.world_h,
                        s.start_x, s.start_y, s.ground);
        ImGui::Separator();
        ImGui::Text("Video ROM estimate: %.1f KiB", b.video_bits / 8192.0);
        ImGui::TextDisabled("Before compression: %.1f KiB", b.raw_bits / 8192.0);
        ImGui::TextDisabled("Palettes: %.1f KiB   |   Tables: %.1f KiB", b.palette_bytes / 1024.0,
                            b.table_bytes / 1024.0);
        ImGui::TextDisabled("Current document estimates; measured builds are in ROM receipts.");
        if (ImGui::MenuItem("Explore savings")) {
            cancel_gesture();
            page = 3;
        }
        ImGui::Separator();
        ImGui::Text("Document checks: %d errors, %d warnings", t.info_errors, t.info_warnings);
        if (ImGui::MenuItem("Open Build & Check")) {
            cancel_gesture();
            page = 2;
        }
        ImGui::Separator();
        ImGui::TextDisabled("Files on disk (size when this panel opened)");
        if (t.info_files.empty())
            ImGui::TextDisabled("No saved files yet.");
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 480);
        for (const auto &file : t.info_files) {
            ImGui::TextWrapped("%s", file.first.c_str());
            ImGui::TextDisabled("%s", file.second.c_str());
        }
        ImGui::PopTextWrapPos();
        if (!t.document.path().empty() && ImGui::MenuItem("Copy file path"))
            ImGui::SetClipboardText(t.document.path().c_str());
        ImGui::EndMenu();
    }
    void menu() {
        if (ImGui::BeginMenuBar()) {
            ImGui::TextColored(accent, "bddtool");
            ImGui::Separator();
            if (ImGui::BeginMenu("File")) {
                if (ImGui::MenuItem("New stage", "Ctrl+N"))
                    add(Document::empty());
                if (ImGui::MenuItem("Open...", "Ctrl+O"))
                    open_dialog();
                if (!recent_stages.paths().empty() && ImGui::BeginMenu("Open recent")) {
                    auto recent_copy = recent_stages.paths();
                    for (const auto &path : recent_copy) {
                        std::error_code ec; bool exists = fs::is_regular_file(fs::u8path(path), ec);
                        if (ImGui::MenuItem(path.c_str(), nullptr, false, exists)) open(path);
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::MenuItem("Import artwork files..."))
                    import_dialog();
                if (ImGui::MenuItem("Import artwork folder...")) import_folder_dialog();
                if (ImGui::MenuItem("Import IMG folder...")) import_img_folder_dialog();
                if (ImGui::MenuItem("Review IMG dependencies from LOD...")) import_lod_dialog();
                if (ImGui::MenuItem("Save", "Ctrl+S", false, tab() != nullptr))
                    save(*tab());
                if (ImGui::MenuItem("Save as...", "Ctrl+Shift+S", false, tab() != nullptr))
                    save(*tab(), true);
                if (ImGui::MenuItem("Export composite PNG...", nullptr, false,
                                    tab() && tab()->document.state().has_bdb))
                    request_composite(*tab());
                if (ImGui::MenuItem("Share stage...", nullptr, false, tab() && tab()->document.state().has_bdb)) tab()->share_requested = true;
                if (ImGui::MenuItem("Recovery copies..."))
                    show_recovery = true;
                if (ImGui::MenuItem("Open library savings audit...")) open_library_audit_dialog();
                if (ImGui::MenuItem("Run library savings audit...")) library_audit_runner_open = true;
                ImGui::Separator();
                if (ImGui::MenuItem("Explore sample stage"))
                    add(Document::demo());
                if (ImGui::MenuItem("Close tab", "Ctrl+W", false, tab() != nullptr))
                    close_pending = active;
                if (ImGui::MenuItem("Quit"))
                    quit_pending = true;
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Edit")) {
                auto *t = tab();
                if (ImGui::MenuItem("Undo", "Ctrl+Z", false, t && t->document.undo_label())) {
                    cancel_gesture();
                    t->document.undo();
                }
                if (ImGui::MenuItem("Redo", "Ctrl+Shift+Z", false, t && t->document.redo_label())) {
                    cancel_gesture();
                    t->document.redo();
                }
                if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, t && !t->selected.empty()))
                    t->selected = t->document.duplicate(t->selected);
                if (page == 1) {
                    if (ImGui::MenuItem("Delete selected assets...", "Delete", false, t && !t->selected_assets.empty()))
                        request_asset_removal(*t);
                } else if (ImGui::MenuItem("Remove placements", "Delete", false, page == 0 && t && !t->selected.empty()))
                    delete_selection(*t);
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("View")) {
                ImGui::MenuItem("Asset tray", nullptr, &tray);
                ImGui::MenuItem("Grid", nullptr, &grid);
                ImGui::MenuItem("Smart snap", nullptr, &snap);
                if (ImGui::MenuItem("Fit stage", "Ctrl+0", false, tab() != nullptr))
                    tab()->fit = true;
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Assets")) {
                if (ImGui::MenuItem("Import artwork files...")) import_dialog();
                if (ImGui::MenuItem("Import artwork folder...")) import_folder_dialog();
                if (ImGui::MenuItem("Import IMG folder...")) import_img_folder_dialog();
                if (ImGui::MenuItem("Review IMG dependencies from LOD...")) import_lod_dialog();
                auto *t = tab();
                bool available = t && !t->document.state().assets->data.images.empty();
                if (ImGui::MenuItem("Edit block pixels...", nullptr, false, available)) open_block_editor(*t);
                if (ImGui::MenuItem("Edit palette...", nullptr, false, available)) open_palette_editor(*t);
                if (ImGui::MenuItem("Replace selected artwork...", nullptr, false, available)) open_replace_artwork(*t);
                if (ImGui::MenuItem("Trim or pad selected canvas...", nullptr, false, available)) open_canvas_resize(*t);
                if (ImGui::MenuItem("Export selected artwork as PNG...", nullptr, false,
                                    available && (page != 0 || t->selected.size() <= 1)))
                    export_current_artwork_png(*t);
                if (ImGui::MenuItem("Export selected artwork as indexed TGA...", nullptr, false, available)) export_asset_tga(*t);
                if (ImGui::MenuItem("Export artwork sheet...", nullptr, false, available)) request_sprite_sheet(*t);
                if (ImGui::MenuItem("Export selected PNGs...", nullptr, false, available && !t->selected_assets.empty()))
                    export_png_batch(*t);
                if (ImGui::MenuItem("Reimport edited PNGs...", nullptr, false, available)) reimport_png_batch(*t);
                ImGui::EndMenu();
            }
            bool help_menu = ImGui::BeginMenu("Help");
            help_menu_point = item_center();
            if (help_menu) {
                if (ImGui::MenuItem("About bddtool / build information...")) about_requested = true;
                about_open_point = item_center();
                if (ImGui::MenuItem("GitHub wiki")) open_link(wiki_url);
                if (ImGui::MenuItem("Stage catalog")) open_link(std::string(wiki_url) + "/Stage-Catalog");
                if (ImGui::MenuItem("Share a stage...", nullptr, false, tab() && tab()->document.state().has_bdb)) tab()->share_requested = true;
                share_open_point = item_center();
                ImGui::Separator();
                if (ImGui::BeginMenu("Editing shortcuts")) {
                    ImGui::TextUnformatted("Drag artwork to move. Shift-click selects more. Ctrl+D duplicates.");
                    ImGui::TextUnformatted("Drag empty space to pan; Shift-drag box-selects.");
                    ImGui::TextUnformatted("Hand mode, middle-drag or Space-drag pans anywhere; wheel zooms.");
                    ImGui::TextUnformatted("Arrows nudge 1 pixel; Shift nudges 10. Escape cancels.");
                    ImGui::TextUnformatted("Ctrl+S saves; Ctrl+Z undoes; Ctrl+Y redoes.");
                    ImGui::EndMenu();
                }
                ImGui::EndMenu();
            }
            if (auto *t = tab())
                file_info(*t);
            ImGui::EndMenuBar();
        }
    }
    void toolbar() {
        if (ImGui::Button("Open", ImVec2(64, 30)))
            open_dialog();
        ImGui::SameLine();
        ImGui::BeginDisabled(!tab());
        if (ImGui::Button("Save", ImVec2(64, 30)) && tab())
            save(*tab());
        ImGui::EndDisabled();
        ImGui::SameLine();
        auto *t = tab();
        ImGui::BeginDisabled(!t || !t->document.undo_label());
        if (ImGui::Button("Undo", ImVec2(60, 30)) && t) {
            cancel_gesture();
            t->document.undo();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!t || !t->document.redo_label());
        if (ImGui::Button("Redo", ImVec2(60, 30)) && t) {
            cancel_gesture();
            t->document.redo();
        }
        ImGui::EndDisabled();
        float right = ImGui::GetWindowWidth() - 425;
        if (right > ImGui::GetCursorPosX() + 320)
            ImGui::SameLine(right);
        else
            ImGui::SameLine(0, 22);
        const char *pages[] = {"Stage", "Assets", "Optimize", "Build & Check"};
        const int page_ids[] = {0, 1, 3, 2};
        for (int i = 0; i < 4; i++) {
            if (i)
                ImGui::SameLine(0, 4);
            bool selected = page == page_ids[i];
            if (selected)
                ImGui::PushStyleColor(ImGuiCol_Button, accent_surface(.45f));
            if (ImGui::Button(pages[i], ImVec2(i == 3 ? 126.0f : 80.0f, 30))) {
                cancel_gesture();
                page = page_ids[i];
            }
            if (selected)
                ImGui::PopStyleColor();
        }
    }
    void document_tabs() {
        if (tabs.empty())
            return;
        if (ImGui::BeginTabBar("documents", ImGuiTabBarFlags_FittingPolicyScroll |
                                                ImGuiTabBarFlags_AutoSelectNewTabs)) {
            for (size_t i = 0; i < tabs.size(); i++) {
                auto &t = *tabs[i];
                bool open = true;
                const auto &path = t.document.path();
                std::string name = document_title(t.document) + "###doc" + std::to_string(t.id);
                ImGuiTabItemFlags flags =
                    t.document.dirty() ? ImGuiTabItemFlags_UnsavedDocument : 0;
                if (select_tab == (int)i)
                    flags |= ImGuiTabItemFlags_SetSelected;
                if (ImGui::BeginTabItem(name.c_str(), &open, flags)) {
                    if (active != (int)i) {
                        cancel_gesture();
                        active = (int)i;
                    }
                    ImGui::EndTabItem();
                }
                if (!path.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                    ImGui::SetTooltip("%s", path.c_str());
                if (!open)
                    close_pending = (int)i;
            }
            select_tab = -1;
            ImGui::EndTabBar();
        }
    }
    void focus_placement(Tab &t, const Placement &p) {
        t.selected = {p.id};
        t.plane = p.plane;
        t.solo = -1;
        t.camera_preview = false;
        t.source = false;
        t.move_layer = false;
        t.focus_object = p.id;
    }
    struct LayerDrop {
        int target = -1, moved_layer = -1, asset = -1;
        ObjectId moved_object = 0;
    };
    void layer_target(Tab &t, int plane, LayerDrop &drop, bool header = false) {
        if (!ImGui::BeginDragDropTarget()) return;
        if (const auto *payload = ImGui::AcceptDragDropPayload("STUDIO_PLACEMENT")) {
            drop.moved_object = *static_cast<const ObjectId *>(payload->Data);
            drop.target = plane;
        }
        if (const auto *payload = ImGui::AcceptDragDropPayload("STUDIO_ASSET")) {
            const auto &art = *static_cast<const AssetPayload *>(payload->Data);
            if (art.tab == t.id) {
                drop.asset = art.slot;
                drop.target = plane;
            } else toast("Import artwork into this stage first.");
        }
        if (header) {
            if (const auto *payload = ImGui::AcceptDragDropPayload("STUDIO_LAYER")) {
                drop.moved_layer = *static_cast<const int *>(payload->Data);
                drop.target = plane;
            }
        }
        ImGui::EndDragDropTarget();
    }
    void duplicate_layer(Tab &t, int index) {
        int copy = t.document.add_plane(index);
        if (copy < 0) {
            toast("Cannot duplicate layer. Check locks, custom layout and module/object limits.");
            return;
        }
        t.plane = copy;
        t.selected.clear();
        if (t.solo >= 0) t.solo = copy;
        t.move_layer = true;
        toast("Created " + t.document.state().planes[copy].name + ". Review its game-plane binding.");
    }
    void placement_row(Tab &t, const Placement &p, bool locate_on_click, LayerDrop &drop) {
        size_t slot = 0;
        auto *im = t.document.image(p.object.ii, &slot);
        std::string label = im ? image_name(t, (int)slot) : "Missing image";
        if (locate_on_click)
            label += " #" + std::to_string(p.id);
        label += "###placement";
        ImGui::PushID((int)p.id);
        bool clicked = ImGui::Selectable(label.c_str(), has(t.selected, p.id), ImGuiSelectableFlags_AllowDoubleClick);
        if (!smoke_dir.empty())
            (locate_on_click ? smoke_outside_rows : smoke_placement_rows)[p.id] = item_center();
        if (clicked) {
            const auto &io = ImGui::GetIO();
            if (locate_on_click || ImGui::IsMouseDoubleClicked(0))
                focus_placement(t, p);
            else {
                if (!io.KeyCtrl && !io.KeyShift)
                    t.selected.clear();
                if (!has(t.selected, p.id))
                    t.selected.push_back(p.id);
                t.plane = p.plane;
                t.move_layer = false;
            }
        }
        const auto &planes = t.document.state().planes;
        const bool locked = p.locked || (p.plane >= 0 && p.plane < (int)planes.size() && planes[p.plane].locked);
        if (!locked && ImGui::BeginDragDropSource()) {
            if (!has(t.selected, p.id))
                t.selected = {p.id};
            ImGui::SetDragDropPayload("STUDIO_PLACEMENT", &p.id, sizeof p.id);
            ImGui::Text("%zu placement%s", t.selected.size(), t.selected.size() == 1 ? "" : "s");
            ImGui::EndDragDropSource();
        }
        if (!locate_on_click) layer_target(t, p.plane, drop);
        if (ImGui::BeginPopupContextItem()) {
            if (ImGui::MenuItem("Resize...", nullptr, false, !locked))
                open_resize(t, {ResizeKind::Placement, p.id});
            if (ImGui::MenuItem("Locate on canvas"))
                focus_placement(t, p);
            if (ImGui::MenuItem("Remove placement", nullptr, false, !locked))
                t.remove_placement = p.id;
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    void tree(Tab &t) {
        smoke_layer_rows.clear();
        smoke_placement_rows.clear();
        smoke_outside_rows.clear();
        heading("STAGE", "Layers and artwork");
        if (ImGui::Button("+ Layer")) {
            t.plane = t.document.add_plane();
            t.selected.clear();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Show all")) {
            for (size_t i = 0; i < t.document.state().planes.size(); i++) {
                auto p = t.document.state().planes[i];
                if (p.hidden)
                    t.document.set_plane_flags((int)i, false, p.locked);
            }
            t.solo = -1;
        }
        ImGui::Spacing();
        const auto &state = t.document.state();
        std::map<int, const BddCoreImage *> images;
        for (const auto &image : state.assets->data.images)
            images.emplace(image.idx, &image);
        LayerDrop drop;
        int duplicate = -1;
        std::vector<const Placement *> outside;
        for (const auto &placement : state.objects) {
            if (placement.plane < 0 || placement.plane >= (int)state.planes.size()) {
                outside.push_back(&placement);
                continue;
            }
            auto im = images.find(placement.object.ii);
            if (im != images.end() && !bdd_core_object_fits_module(&placement.object,
                &state.planes[placement.plane].source, im->second->w, im->second->h))
                outside.push_back(&placement);
        }
        if (!outside.empty() && ImGui::TreeNodeEx("outside", ImGuiTreeNodeFlags_DefaultOpen,
                                                  "Outside module bounds (%zu)", outside.size())) {
            for (const auto *placement : outside)
                placement_row(t, *placement, true, drop);
            ImGui::TreePop();
        }
        std::vector<int> order;
        for (size_t i = 0; i < t.document.state().planes.size(); i++)
            order.push_back((int)i);
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            return std::tie(state.planes[a].rank, a) > std::tie(state.planes[b].rank, b);
        });

        for (int i : order) {
            auto p = t.document.state().planes[i];
            ImGui::PushID(i);
            ImGuiTreeNodeFlags flags =
                ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
            if (t.plane == i && t.selected.empty())
                flags |= ImGuiTreeNodeFlags_Selected;
            bool expanded = ImGui::TreeNodeEx("layer", flags, "%s%s", p.hidden ? "(hidden) " : "",
                                              p.name.c_str());
            if (!smoke_dir.empty())
                smoke_layer_rows[i] = item_center();
            if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
                t.plane = i;
                t.selected.clear();
                t.move_layer = true;
            }
            if (!p.locked && ImGui::BeginDragDropSource()) {
                ImGui::SetDragDropPayload("STUDIO_LAYER", &i, sizeof i);
                ImGui::TextUnformatted(p.name.c_str());
                ImGui::EndDragDropSource();
            }
            layer_target(t, i, drop, true);
            if (ImGui::BeginPopupContextItem()) {
                if (ImGui::MenuItem("Rename layer...", nullptr, false, !p.locked)) {
                    t.plane = i;
                    t.selected.clear();
                    t.focus_layer_name = true;
                }
                if (ImGui::MenuItem("Duplicate layer", nullptr, false, !p.locked))
                    duplicate = i;
                if (ImGui::MenuItem("Resize...", nullptr, false, !p.locked))
                    open_resize(t, {ResizeKind::Layer, (ObjectId)i});
                if (ImGui::MenuItem(p.hidden ? "Show" : "Hide"))
                    t.document.set_plane_flags(i, !p.hidden, p.locked);
                if (ImGui::MenuItem(p.locked ? "Unlock" : "Lock"))
                    t.document.set_plane_flags(i, p.hidden, !p.locked);
                if (ImGui::MenuItem(t.solo == i ? "Clear solo" : "Solo"))
                    t.solo = t.solo == i ? -1 : i;
                ImGui::EndPopup();
            }
            if (expanded) {
                bool visible = !p.hidden, locked = p.locked;
                if (ImGui::Checkbox("Show", &visible))
                    t.document.set_plane_flags(i, !visible, p.locked);
                ImGui::SameLine();
                if (ImGui::Checkbox("Lock", &locked))
                    t.document.set_plane_flags(i, p.hidden, locked);
                if (ImGui::SmallButton(t.solo == i ? "Unsolo" : "Solo"))
                    t.solo = t.solo == i ? -1 : i;
                int count = 0;
                for (const auto &object : t.document.state().objects)
                    if (object.plane == i) {
                        placement_row(t, object, false, drop);
                        count++;
                    }
                if (!count) {
                    ImGui::TextDisabled("Drop artwork here");
                    layer_target(t, i, drop);
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
        if (duplicate >= 0) duplicate_layer(t, duplicate);
        const auto &[target, moved_layer, asset, moved_object] = drop;
        if (target < 0) return;
        if (state.planes[target].locked) { toast("Unlock the destination layer first."); return; }
        if (asset >= 0 && asset < (int)state.assets->data.images.size()) {
            const auto &layer = state.planes[target];
            ObjectId id = t.document.place(state.assets->data.images[asset].idx, asset_palette(t, asset),
                                            target, {(double)layer.x, (double)layer.y});
            if (!id) { toast("Check the artwork palette and object limit."); return; }
            t.selected = {id};
            t.plane = target;
            if (t.solo >= 0) t.solo = target;
        } else if (moved_object) {
            if (!has(t.selected, moved_object)) t.selected = {moved_object};
            if (!t.document.assign_plane(t.selected, target)) {
                toast("No move. Check existing membership, locks, artwork and fixed module bounds.");
                return;
            }
            t.plane = target;
            if (t.solo >= 0) t.solo = target;
            toast("Moved artwork to " + state.planes[target].name);
        } else if (moved_layer >= 0 &&
                   t.document.set_plane_stack_position(moved_layer, t.document.plane_stack_position(target))) {
            t.plane = moved_layer;
        }
    }
    void inspector(Tab &t) {
        heading("INSPECTOR");
        auto &doc = t.document;
        const auto &s = doc.state();
        if (!t.selected.empty()) {
            auto *ptr = doc.object(t.selected.front());
            if (!ptr)
                return;
            auto p = *ptr;
            size_t slot = 0;
            auto *im = doc.image(p.object.ii, &slot);
            ImGui::TextWrapped("%s", image_name(t, (int)slot).c_str());
            ImGui::TextDisabled("%zu selected", t.selected.size());
            if (im) {
                ImVec2 pos = ImGui::GetCursorScreenPos();
                float scale = std::min(160.0f / im->w, 110.0f / im->h);
                ImGui::Dummy(ImVec2(160, 116));
                image(ImGui::GetWindowDrawList(), t, (int)slot, p.object.fl, pos,
                      ImVec2(pos.x + im->w * scale, pos.y + im->h * scale), (p.object.wx & 16) != 0,
                      (p.object.wx & 32) != 0);
                ImGui::TextDisabled("%d x %d pixels", im->w, im->h);
                if (t.selected.size() == 1 && ImGui::Button("Export placement PNG...", ImVec2(-1, 0)))
                    export_asset_png(t, &p);
                if (ImGui::Button("Edit block...")) { t.asset = (int)slot; open_block_editor(t); }
                ImGui::SameLine();
                if (ImGui::Button("Palette...")) {
                    t.asset = (int)slot; open_palette_editor(t);
                    t.edit_palette = p.object.fl;
                    if (p.object.fl >= 0 && p.object.fl < (int)s.assets->data.palettes.size())
                        t.palette_draft = s.assets->data.palettes[p.object.fl];
                }
                if (ImGui::Button("Find subframes...", ImVec2(-1, 0)))
                    open_subframe_workshop(t, im->idx);
                if (ImGui::Button("Trim / pad canvas...", ImVec2(-1, 0))) {
                    t.asset = (int)slot; open_canvas_resize(t);
                }
            }
            const Plane *plane = p.plane >= 0 && p.plane < (int)s.planes.size() ? &s.planes[p.plane] : nullptr;
            bool locked = false;
            for (auto id : t.selected) if (const auto *selected = doc.object(id)) {
                const Plane *selected_plane = selected->plane >= 0 && selected->plane < (int)s.planes.size()
                    ? &s.planes[selected->plane] : nullptr;
                locked |= selected->locked || (selected_plane && selected_plane->locked);
            }
            if (locked)
                ImGui::TextColored(accent, "A selected placement or layer is locked");
            ImGui::BeginDisabled(locked);
            ImGui::SeparatorText("Arrange selection");
            auto arrange = [&](const char *label, ArrangeMode mode) {
                if (ImGui::Button(label, {64, 0})) {
                    std::string why;
                    if (doc.arrange(t.selected, mode, why)) toast("Arranged selected artwork");
                    else toast(why);
                }
            };
            if (t.selected.size() >= 2) {
                arrange("Left", ArrangeMode::Left); ImGui::SameLine();
                arrange("Center X", ArrangeMode::CenterX); ImGui::SameLine();
                arrange("Right", ArrangeMode::Right);
                arrange("Top", ArrangeMode::Top); ImGui::SameLine();
                arrange("Center Y", ArrangeMode::CenterY); ImGui::SameLine();
                arrange("Bottom", ArrangeMode::Bottom);
                if (t.selected.size() >= 3) {
                    arrange("Space X", ArrangeMode::DistributeX); ImGui::SameLine();
                    arrange("Space Y", ArrangeMode::DistributeY);
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Keep the outer items fixed and equalize the gaps between artwork edges.");
                }
            }
            arrange("Mirror X", ArrangeMode::MirrorX); ImGui::SameLine();
            arrange("Mirror Y", ArrangeMode::MirrorY);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Reflect the whole selection and toggle each artwork flip so the composition mirrors exactly.");
            ImGui::Spacing();
            int xy[] = {p.object.depth - (plane ? plane->source.x1 : 0),
                        p.object.sy - (plane ? plane->source.y1 : 0)};
            bool fx = (p.object.wx & 16) != 0, fy = (p.object.wx & 32) != 0;
            int palette = p.object.fl;
            ImGui::SetNextItemWidth(-1);
            bool changed = ImGui::InputInt2("##position", xy, ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::TextDisabled("Position in layer: X / Y");
            changed |= ImGui::Checkbox("Flip X", &fx);
            ImGui::SameLine();
            changed |= ImGui::Checkbox("Flip Y", &fy);
            if (changed)
                doc.set_object(p.id, xy[0], xy[1], palette, fx, fy);
            int z = (p.object.wx >> 8) & 0xff;
            ImGui::SetNextItemWidth(110);
            if (ImGui::InputInt("Artwork Z", &z, 1, 16))
                doc.set_object_z(t.selected, std::clamp(z, 0, 255));
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Higher values draw in front within a layer.");
            ImGui::Spacing();
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("##palette",
                                  palette >= 0 && palette < (int)s.assets->data.palettes.size()
                                      ? s.assets->data.palettes[palette].name
                                      : "Missing palette")) {
                for (size_t pi = 0; pi < s.assets->data.palettes.size(); pi++) {
                    ImGui::PushID((int)pi);
                    if (ImGui::Selectable(s.assets->data.palettes[pi].name, palette == (int)pi)) {
                        doc.set_object(p.id, xy[0], xy[1], (int)pi, fx, fy);
                    }
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            ImGui::TextDisabled("Palette");
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("##layer", plane ? plane->name.c_str() : "Assign to layer")) {
                for (size_t i = 0; i < s.planes.size(); i++)
                    if (ImGui::Selectable(s.planes[i].name.c_str(), p.plane == (int)i,
                                          s.planes[i].locked ? ImGuiSelectableFlags_Disabled : 0) &&
                        doc.assign_plane(t.selected, (int)i)) {
                        t.plane = (int)i;
                        if (t.solo >= 0) t.solo = t.plane;
                    }
                ImGui::EndCombo();
            }
            ImGui::Spacing();
            if (ImGui::Button("Duplicate", ImVec2(-1, 0)))
                t.selected = doc.duplicate(t.selected);
            if (ImGui::Button("Save as group...", ImVec2(-1, 0)))
                open_save_group(t);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Save this arrangement so it can be dragged from Assets as mirrored or repeated copies.");
            if (ImGui::Button("Remove placements", ImVec2(-1, 0)))
                delete_selection(t);
            ImGui::EndDisabled();
            ImGui::Spacing();
            ImGui::TextDisabled("Arrow keys: 1 px / Shift: 10 px");
        } else if (t.plane >= 0 && t.plane < (int)s.planes.size()) {
            auto p = s.planes[t.plane];
            char name[64];
            std::snprintf(name, sizeof name, "%s", p.name.c_str());
            ImGui::TextDisabled("Layer name (Enter to apply)");
            ImGui::BeginDisabled(p.locked);
            if (t.focus_layer_name) {
                ImGui::SetKeyboardFocusHere();
                t.focus_layer_name = false;
            }
            ImGui::SetNextItemWidth(-1);
            bool changed =
                ImGui::InputText("##name", name, sizeof name,
                                 ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
            if (ImGui::Button("Duplicate layer", ImVec2(-1, 0))) duplicate_layer(t, t.plane);
            int xy[] = {p.x, p.y};
            ImGui::SetNextItemWidth(-1);
            changed |= ImGui::InputInt2("##layerpos", xy, ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::TextDisabled("Stage position: X / Y");
            float scroll = (float)p.scroll;
            ImGui::SetNextItemWidth(-1);
            changed |= ImGui::InputFloat("##parallax", &scroll, 0, 0, "%.3fx",
                                         ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::TextDisabled("Parallax (1.0 = follows camera)");
            if (changed)
                doc.set_plane(t.plane, name, xy[0], xy[1], scroll);
            int stack = doc.plane_stack_position(t.plane);
            ImGui::SetNextItemWidth(110);
            if (ImGui::InputInt("Layer Z", &stack, 0, 0, ImGuiInputTextFlags_EnterReturnsTrue))
                doc.set_plane_stack_position(t.plane, std::clamp(stack, 0, (int)s.planes.size() - 1));
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("0 is the back layer. Higher layers draw in front.");
            if (ImGui::Button("Move forward"))
                doc.reorder_plane(t.plane, 1);
            ImGui::SameLine();
            if (ImGui::Button("Move backward"))
                doc.reorder_plane(t.plane, -1);
            ImGui::EndDisabled();
            bool visible = !p.hidden, locked = p.locked;
            if (ImGui::Checkbox("Visible", &visible))
                doc.set_plane_flags(t.plane, !visible, p.locked);
            if (ImGui::Checkbox("Locked", &locked))
                doc.set_plane_flags(t.plane, p.hidden, locked);
            ImGui::Separator();
            ImGui::TextWrapped("Drag a layer name to restack it. Drag artwork onto a layer name to move it there.");
            ImGui::Spacing();
            ImGui::TextDisabled("%s",
                                p.bound ? "Runtime placement imported" : "Estimated placement");
            ImGui::TextWrapped("Save keeps your local layout. Use Build & Check to review and "
                               "apply layer changes to the game.");
        } else
            ImGui::TextWrapped(
                "Select artwork on the canvas, or choose a layer in the stage tree.");
    }
    void start_pan(Tab &t, int button, bool clear_click = false) {
        panning = true; pan_moved = false; pan_clear_click = clear_click;
        pan_button = button; pan_mouse = point(ImGui::GetIO().MousePos); pan_origin = t.view.pan;
    }
    void canvas_scrollbars_ui(Tab &t, ImVec2 origin, ImVec2 size, Rect bounds) {
        constexpr float thickness = 16;
        auto cursor = ImGui::GetCursorScreenPos();
        auto *draw = ImGui::GetWindowDrawList();
        for (int axis = 0; axis < 2; axis++) {
            bool vertical = axis == 1;
            ImVec2 pos(origin.x + (vertical ? size.x : 0), origin.y + (vertical ? 0 : size.y));
            ImVec2 extent(vertical ? thickness : size.x, vertical ? size.y : thickness);
            canvas_scrollbars[axis] = {pos.x, pos.y, extent.x, extent.y};
            double &pan = vertical ? t.view.pan.y : t.view.pan.x;
            double visible = (vertical ? size.y : size.x) / t.view.zoom;
            double content_low = vertical ? bounds.y : bounds.x;
            double content_high = content_low + (vertical ? bounds.h : bounds.w);
            double padding = std::max(32.0, visible * .1);
            double low = std::min(content_low - padding, pan);
            double high = std::max(content_high + padding, pan + visible);
            ImGui::SetCursorScreenPos(pos);
            ImGui::InvisibleButton(vertical ? "canvas-scroll-y" : "canvas-scroll-x", extent);
            auto &drag = scroll_drag[axis];
            if (ImGui::IsItemActivated()) { drag.low = low; drag.high = high; }
            if (ImGui::IsItemActive()) { low = drag.low; high = drag.high; }
            double length = vertical ? extent.y : extent.x;
            double thumb = std::min(length, std::max(24.0, length * visible / (high - low)));
            double travel = length - thumb, range = high - low - visible;
            double start = range > 0 ? std::clamp((pan - low) / range, 0.0, 1.0) * travel : 0;
            double mouse = vertical ? ImGui::GetIO().MousePos.y - pos.y : ImGui::GetIO().MousePos.x - pos.x;
            if (ImGui::IsItemActivated())
                drag.offset = mouse >= start && mouse <= start + thumb ? mouse - start : thumb / 2;
            if (ImGui::IsItemActive() && travel > 0 && range > 0) {
                start = std::clamp(mouse - drag.offset, 0.0, travel);
                pan = low + start / travel * range;
                t.fit = false;
            }
            draw->AddRectFilled(pos, {pos.x + extent.x, pos.y + extent.y},
                                ImGui::GetColorU32(ImGuiCol_ScrollbarBg));
            ImVec2 a(pos.x + (vertical ? 2 : (float)start), pos.y + (vertical ? (float)start : 2));
            ImVec2 b(a.x + (vertical ? thickness - 4 : (float)thumb),
                     a.y + (vertical ? (float)thumb : thickness - 4));
            draw->AddRectFilled(a, b, ImGui::GetColorU32(ImGui::IsItemActive() ? ImGuiCol_ScrollbarGrabActive :
                ImGui::IsItemHovered() ? ImGuiCol_ScrollbarGrabHovered : ImGuiCol_ScrollbarGrab), 4);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(vertical ? "Scroll map vertically" : "Scroll map horizontally");
        }
        ImGui::SetCursorScreenPos(cursor);
    }
    void draw_camera_budget(Tab &t, Point camera, ImVec2 origin, Point mouse, bool hover) {
        const auto budget = estimate_camera_budget(t.document.state(), camera, t.camera_check_options.all_raw);
        if (!smoke_dir.empty()) {
            smoke_budget_ms = budget.ms[0];
            smoke_budget_outlines = budget.largest.size();
        }
        auto *draw = ImGui::GetWindowDrawList();
        const auto screen = [&](Point p) { return vec(t.view.to_screen(p, point(origin))); };
        const CameraBudget::Contributor *under_mouse = nullptr;
        for (auto it = budget.largest.rbegin(); it != budget.largest.rend(); ++it) {
            const auto &r = it->rect;
            const Point lo{std::max(0.0, r.x), std::max(0.0, r.y)};
            const Point hi{std::min(400.0, r.x + r.w), std::min(254.0, r.y + r.h)};
            const ImVec2 a = screen(lo), b = screen(hi);
            const ImU32 color = it->editor_hidden ? IM_COL32(242, 187, 91, 135) : IM_COL32(242, 187, 91, 230);
            draw->AddRect(a, b, color, 0, 0, 2.0f);
            if (hover && Rect{lo.x, lo.y, hi.x - lo.x, hi.y - lo.y}.contains(mouse))
                under_mouse = &*it;
        }

        const bool approximate = budget.unresolved || !t.document.state().runtime_profile.empty();
        const char *heading = approximate ? "Stage art estimate*" : "Stage art estimate";
        char lines[2][48];
        float width = ImGui::CalcTextSize(heading).x;
        for (int board = 0; board < 2; ++board) {
            std::snprintf(lines[board], sizeof lines[board], "%s %.2f / %.1f ms",
                          kStageBudgetBoards[board].name, budget.ms[board], kStageArtWarnMs);
            width = std::max(width, ImGui::CalcTextSize(lines[board]).x);
        }
        const float line = ImGui::GetTextLineHeight() + 3;
        const ImVec2 panel(origin.x + 8, origin.y + 8), end(panel.x + width + 16, panel.y + line * 3 + 12);
        draw->AddRectFilled(panel, end, IM_COL32(17, 20, 25, 235), 4);
        draw->AddText({panel.x + 8, panel.y + 6}, IM_COL32(208, 218, 227, 255), heading);
        for (int board = 0; board < 2; ++board) {
            const double ms = budget.ms[board];
            const ImU32 color = ms > kStageArtOverMs ? IM_COL32(250, 122, 107, 255)
                              : ms > kStageArtWarnMs ? IM_COL32(242, 187, 91, 255)
                              : IM_COL32(135, 220, 167, 255);
            draw->AddText({panel.x + 8, panel.y + 6 + (board + 1) * line}, color, lines[board]);
        }
        if (hover && Rect{panel.x, panel.y, end.x - panel.x, end.y - panel.y}.contains(point(ImGui::GetIO().MousePos))) {
            ImGui::SetTooltip("%d static blocks in the game frame. Editor-hidden artwork counts.\n"
                              "Target %.1f ms. Late frames from about %.1f ms.\n"
                              "%s. Runtime actors and animation require a packed-build check.%s",
                              budget.blocks, kStageArtWarnMs, kStageArtOverMs,
                              t.camera_check_options.all_raw ? "All blocks assumed raw" : "Conservative zero-compressed estimate",
                              approximate ? "\n* Some runtime mapping is unverified." : "");
        } else if (under_mouse) {
            ImGui::SetTooltip("Image %d, placement %llu%s\nT-unit %.2f ms  |  Wolf %.2f ms",
                              under_mouse->image, (unsigned long long)under_mouse->placement,
                              under_mouse->editor_hidden ? " (editor-hidden)" : "",
                              under_mouse->ms[0], under_mouse->ms[1]);
        }
    }
    void canvas(Tab &t) {
        if (t.palette_cycle) t.palette_cycle_seconds += ImGui::GetIO().DeltaTime;
        ImVec2 origin = ImGui::GetCursorScreenPos(), size = ImGui::GetContentRegionAvail();
        size.x = std::max(1.0f, size.x - 16);
        size.y = std::max(1.0f, size.y - 16);
        canvas_rect = {origin.x, origin.y, size.x, size.y};
        if (t.fit) {
            t.view.fit(t.camera_preview ? Rect{0, 0, 400, 254} : t.document.bounds(t.source),
                       {0, 0, size.x, size.y});
            t.fit = false;
        }
        if (t.focus_object) {
            if (auto *p = t.document.object(t.focus_object)) {
                auto *im = t.document.image(p->object.ii);
                Rect r{double(p->object.depth + p->runtime_dx), double(p->object.sy),
                       im ? double(im->w) : 32.0, im ? double(im->h) : 32.0};
                if (p->plane >= 0 && p->plane < (int)t.document.state().planes.size()) {
                    const auto &plane = t.document.state().planes[p->plane];
                    r.x += plane.x - plane.source.x1; r.y += plane.y - plane.source.y1;
                }
                t.view.fit({r.x - 80, r.y - 80, r.w + 160, r.h + 160}, {0, 0, size.x, size.y});
            }
            t.focus_object = 0;
        }
        Point cam = t.camera_preview ? t.camera : Point{};
        auto navigation_items = t.document.scene(cam, t.source, t.solo);
        Rect navigation_bounds{0, 0, 400, 254};
        if (!navigation_items.empty()) navigation_bounds = navigation_items.front().rect;
        for (const auto &item : navigation_items) {
            double right = std::max(navigation_bounds.x + navigation_bounds.w, item.rect.x + item.rect.w);
            double bottom = std::max(navigation_bounds.y + navigation_bounds.h, item.rect.y + item.rect.h);
            navigation_bounds.x = std::min(navigation_bounds.x, item.rect.x);
            navigation_bounds.y = std::min(navigation_bounds.y, item.rect.y);
            navigation_bounds.w = right - navigation_bounds.x;
            navigation_bounds.h = bottom - navigation_bounds.y;
        }
        canvas_scrollbars_ui(t, origin, size, navigation_bounds);
        auto *draw = ImGui::GetWindowDrawList();
        auto &io = ImGui::GetIO();
        ImGui::InvisibleButton("canvas", size,
                               ImGuiButtonFlags_MouseButtonLeft |
                                   ImGuiButtonFlags_MouseButtonMiddle |
                                   ImGuiButtonFlags_MouseButtonRight);
        bool hovered = ImGui::IsItemHovered();
        Point world = t.view.to_world(point(io.MousePos), point(origin));
        if (hovered && !dragging && !panning && !marquee && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
            t.canvas_context_placement = t.document.pick(world, cam, t.source, t.solo);
            if (t.canvas_context_placement) ImGui::OpenPopup("canvas-placement-tools");
        }
        if (hovered && io.MouseWheel != 0 && !dragging && !marquee && !panning) {
            t.view.zoom_at(t.view.zoom * std::pow(1.15, io.MouseWheel), point(io.MousePos),
                           point(origin));
            world = t.view.to_world(point(io.MousePos), point(origin));
        }
        if (hovered && !dragging && !marquee && !panning && !ImGui::GetDragDropPayload()) {
            if (ImGui::IsMouseClicked(2)) start_pan(t, 2);
            else if (ImGui::IsMouseClicked(0) && (t.hand_tool || ImGui::IsKeyDown(ImGuiKey_Space)))
                start_pan(t, 0);
        }
        if (panning) {
            if (ImGui::IsMouseDown(pan_button)) {
                if (ImGui::IsMouseDragging(pan_button)) pan_moved = true;
                if (pan_moved) {
                    t.view.pan = {pan_origin.x - (io.MousePos.x - pan_mouse.x) / t.view.zoom,
                                  pan_origin.y - (io.MousePos.y - pan_mouse.y) / t.view.zoom};
                    world = t.view.to_world(point(io.MousePos), point(origin));
                }
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            } else {
                if (pan_clear_click && !pan_moved) t.selected.clear();
                panning = false;
            }
        } else if (hovered && (t.hand_tool || ImGui::IsKeyDown(ImGuiKey_Space)))
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::BeginDragDropTarget()) {
            if (const auto *payload = ImGui::AcceptDragDropPayload("STUDIO_ASSET")) {
                const auto &asset = *static_cast<const AssetPayload *>(payload->Data);
                int slot = asset.slot;
                if (asset.tab != t.id || slot < 0 ||
                    slot >= (int)t.document.state().assets->data.images.size())
                    toast("Import this artwork into the destination stage before placing it.");
                else if (t.source)
                    toast("Switch to Stage composition to place artwork.");
                else if (t.plane < 0)
                    toast("Choose or add a layer first.");
                else {
                    const auto &p = t.document.state().planes[t.plane];
                    Point pos = world;
                    if (t.camera_preview) {
                        pos.x += cam.x * p.scroll;
                        pos.y += cam.y;
                    }
                    ObjectId id = t.document.place(t.document.state().assets->data.images[slot].idx,
                                                   asset_palette(t, slot), t.plane, pos);
                    if (id)
                        t.selected = {id};
                    else
                        toast("Check layer locks, module bounds, palette and object limit.");
                }
            }
            if (const auto *payload = ImGui::AcceptDragDropPayload("STUDIO_GROUP")) {
                const auto &group = *static_cast<const AssetPayload *>(payload->Data);
                if (group.tab != t.id)
                    toast("Groups belong to the stage they were saved in.");
                else if (t.source)
                    toast("Switch to Stage composition to place artwork.");
                else
                    drop_group(t, (size_t)group.slot, world, cam);
            }
            ImGui::EndDragDropTarget();
        }
        if (ImGui::BeginPopup("canvas-placement-tools")) {
            const bool resize = ImGui::MenuItem("Resize...", nullptr, false,
                                                t.document.object(t.canvas_context_placement) != nullptr);
            if (!smoke_dir.empty()) smoke_canvas_resize = item_center();
            if (resize)
                open_resize(t, {ResizeKind::Placement, t.canvas_context_placement});
            if (ImGui::MenuItem("Remove placement"))
                t.remove_placement = t.canvas_context_placement;
            ImGui::EndPopup();
        }
        if (hovered && !panning && !t.hand_tool && !ImGui::IsKeyDown(ImGuiKey_Space) && ImGui::IsMouseClicked(0) &&
            !ImGui::GetDragDropPayload()) {
            ObjectId hit = t.document.pick(world, cam, t.source, t.solo);
            if (hit) {
                const auto *object = t.document.object(hit);
                bool layer_drag = t.move_layer && t.selected.empty() && t.plane >= 0 &&
                                  object->plane == t.plane && !io.KeyShift && !io.KeyCtrl &&
                                  !io.KeyAlt;
                if (io.KeyCtrl || io.KeyShift) {
                    if (has(t.selected, hit))
                        t.selected.erase(std::remove(t.selected.begin(), t.selected.end(), hit),
                                         t.selected.end());
                    else
                        t.selected.push_back(hit);
                } else if ((!has(t.selected, hit) && !layer_drag) || t.source)
                    t.selected = {hit};
                if (object->plane >= 0)
                    t.plane = object->plane;
                if (!t.source && !io.KeyCtrl) {
                    t.document.begin(layer_drag ? "Move layer" : "Move artwork");
                    drag_plane = layer_drag ? t.plane : -1;
                    drag_selection = t.selected;
                    dragging = true;
                    clicked_object = !io.KeyShift && !io.KeyAlt ? hit : 0;
                    drag_start = world;
                    drag_last = {};
                    moved = false;
                }
            } else if (io.KeyShift || io.KeyCtrl) {
                marquee = true;
                drag_start = world;
                drag_selection = t.selected;
            } else start_pan(t, 0, true);
        }
        if (dragging && ImGui::IsMouseDown(0)) {
            int dx = (int)std::round(world.x - drag_start.x),
                dy = (int)std::round(world.y - drag_start.y);
            if (io.KeyShift) {
                if (std::abs(dx) > std::abs(dy))
                    dy = 0;
                else
                    dx = 0;
            }
            if (snap && !io.KeyAlt && drag_plane < 0 && !drag_selection.empty()) {
                // Align visible instance edges in the same scene coordinates used by picking.
                auto items = t.document.scene(cam, false, t.solo);
                const SceneItem *lead = nullptr;
                for (const auto &p : items)
                    if (p.id == drag_selection.front()) {
                        lead = &p;
                        break;
                    }
                if (lead) {
                    double bestx = 6 / t.view.zoom, besty = bestx;
                    int ax = 0, ay = 0;
                    double previous_x = drag_last.x, previous_y = drag_last.y;
                    for (const auto &q : items)
                        if (!has(drag_selection, q.id)) {
                            for (int a = 0; a < 2; a++)
                                for (int b = 0; b < 2; b++) {
                                    double ex = q.rect.x + b * q.rect.w -
                                                (lead->rect.x - previous_x + dx + a * lead->rect.w);
                                    double ey = q.rect.y + b * q.rect.h -
                                                (lead->rect.y - previous_y + dy + a * lead->rect.h);
                                    if (std::abs(ex) < bestx) {
                                        bestx = std::abs(ex);
                                        ax = (int)std::round(ex);
                                    }
                                    if (std::abs(ey) < besty) {
                                        besty = std::abs(ey);
                                        ay = (int)std::round(ey);
                                    }
                                }
                        }
                    dx += ax;
                    dy += ay;
                }
            }
            // Snapping must not reintroduce movement on the constrained axis.
            if (io.KeyShift) {
                if (std::abs(world.x - drag_start.x) > std::abs(world.y - drag_start.y))
                    dy = 0;
                else
                    dx = 0;
            }
            if (drag_plane >= 0)
                t.document.preview_plane(drag_plane, dx, dy);
            else
                t.document.preview_move(drag_selection, dx, dy);
            drag_last = {(double)dx, (double)dy};
            moved = moved || dx || dy;
        }
        if (marquee && !ImGui::IsMouseDown(0)) {
            Rect box{std::min(drag_start.x, world.x), std::min(drag_start.y, world.y),
                     std::abs(world.x - drag_start.x), std::abs(world.y - drag_start.y)};
            t.selected = drag_selection;
            if (box.w > 2 / t.view.zoom || box.h > 2 / t.view.zoom)
                for (const auto &p : t.document.scene(cam, t.source, t.solo))
                    if (!p.locked && p.rect.x < box.x + box.w && p.rect.x + p.rect.w > box.x &&
                        p.rect.y < box.y + box.h && p.rect.y + p.rect.h > box.y &&
                        !has(t.selected, p.id))
                        t.selected.push_back(p.id);
            marquee = false;
        }
        if (dragging && !ImGui::IsMouseDown(0)) {
            t.document.commit();
            if (!moved && clicked_object) {
                t.selected = {clicked_object};
                t.move_layer = false;
            }
            clicked_object = 0;
            dragging = false;
            drag_plane = -1;
            drag_last = {};
        }
        draw->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
        draw->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y),
                            ImGui::ColorConvertFloat4ToU32({canvas_rgb[0], canvas_rgb[1], canvas_rgb[2], 1}));
        int backdrop = displayed_backdrop(t);
        if (!t.source && backdrop >= 0) {
            auto color = bdd_core_rgb555_to_argb((uint16_t)backdrop);
            Point frame = t.camera_preview ? Point{} : Point{double(t.document.state().start_x), double(t.document.state().start_y)};
            draw->AddRectFilled(vec(t.view.to_screen(frame, point(origin))),
                vec(t.view.to_screen({frame.x + 400, frame.y + 254}, point(origin))),
                IM_COL32((color >> 16) & 255, (color >> 8) & 255, color & 255, 255));
        }
        if (grid) {
            double step = 32;
            while (step * t.view.zoom < 16)
                step *= 2;
            for (double x = std::floor(t.view.pan.x / step) * step;
                 x < t.view.pan.x + size.x / t.view.zoom; x += step) {
                float sx = vec(t.view.to_screen({x, 0}, point(origin))).x;
                draw->AddLine(ImVec2(sx, origin.y), ImVec2(sx, origin.y + size.y),
                              IM_COL32(37, 45, 54, 255));
            }
            for (double y = std::floor(t.view.pan.y / step) * step;
                 y < t.view.pan.y + size.y / t.view.zoom; y += step) {
                float sy = vec(t.view.to_screen({0, y}, point(origin))).y;
                draw->AddLine(ImVec2(origin.x, sy), ImVec2(origin.x + size.x, sy),
                              IM_COL32(37, 45, 54, 255));
            }
        }
        auto items = t.document.scene(cam, t.source, t.solo);
        std::vector<size_t> replaced_sources;
        if (actors_visible(t)) {
            if (t.actors_isolate && t.actor_selected >= 0 && t.actor_selected < (int)t.actors.actors.size()) {
                auto isolated = t.actors;
                for (size_t i = 0; i < isolated.actors.size(); ++i)
                    if ((int)i != t.actor_selected) isolated.actors[i].enabled = false;
                replaced_sources = actor_replaced_sources(isolated, actor_preview_ticks(t), t.actors_simulate,
                                                          t.document.state().objects.size());
            } else
                replaced_sources = actor_replaced_sources(t.actors, actor_preview_ticks(t), t.actors_simulate,
                                                          t.document.state().objects.size());
        }
        bool animation_drawn = false, floor_drawn = false;
        auto draw_floor = [&]() {
            floor_drawn = true;
            if (!floor_visible(t)) return;
            floor_textures.renderer = renderer;
            const auto &floor = active_floor(t);
            auto tex = floor_textures.get(floor.layout.artwork, 0, 0);
            if (!tex) return;
            auto r = floor.rect(t.document.state(), cam);
            draw->AddImage((ImTextureID)(intptr_t)tex,
                vec(t.view.to_screen({r.x, r.y}, point(origin))),
                vec(t.view.to_screen({r.x + r.w, r.y + r.h}, point(origin))));
        };
        auto draw_animation = [&]() {
            animation_drawn = true;
            // Sidecar actors replace the built-in Forest overlay so faces are not drawn twice.
            if (t.source || t.solo >= 0 || !t.show_animation || !t.animation.ready() ||
                t.animation_root != t.game_root || actors_visible(t))
                return;
            animation_textures.renderer = renderer;
            auto step = t.animation.frame_at(t.animation_seconds);
            const auto &frame = t.animation.frames[t.animation.sequence[step]];
            auto tex = animation_textures.get(t.animation.artwork, frame.image, frame.palette);
            if (!tex)
                return;
            for (size_t i = 0; i < t.animation.anchors.size(); i++) {
                auto r = t.animation.rect(i, step, cam);
                auto a = vec(t.view.to_screen({r.x, r.y}, point(origin)));
                auto b = vec(t.view.to_screen({r.x + r.w, r.y + r.h}, point(origin)));
                draw->AddImage((ImTextureID)(intptr_t)tex, a, b);
            }
        };
        auto animation_rank = t.animation.draw_rank(t.document);
        auto floor_rank = active_floor(t).layout.draw_rank(t.document);
        for (const auto &p : items) {
            if (!floor_drawn && p.rank > floor_rank && floor_rank <= animation_rank) draw_floor();
            if (!animation_drawn && p.rank > animation_rank)
                draw_animation();
            if (!floor_drawn && p.rank > floor_rank) draw_floor();
            if (std::binary_search(replaced_sources.begin(), replaced_sources.end(), p.object_index))
                continue;
            ImVec2 a = vec(t.view.to_screen({p.rect.x, p.rect.y}, point(origin))),
                   b = vec(
                       t.view.to_screen({p.rect.x + p.rect.w, p.rect.y + p.rect.h}, point(origin)));
            if (b.x < origin.x || a.x > origin.x + size.x || b.y < origin.y ||
                a.y > origin.y + size.y)
                continue;
            image(draw, t, (int)p.image_slot, p.palette, a, b, p.hflip, p.vflip);
            if (has(t.selected, p.id))
                draw->AddRect(a, b, selection_color, 0, 0, 1.5f);
        }
        if (!floor_drawn && floor_rank <= animation_rank) draw_floor();
        if (!animation_drawn)
            draw_animation();
        if (!floor_drawn) draw_floor();
        draw_runtime_actors(t, draw, origin, cam);
        if (t.selected.empty() && t.plane >= 0) {
            bool first = true;
            Rect bounds;
            for (const auto &p : items)
                if (t.document.state().objects[p.object_index].plane == t.plane) {
                    if (first) {
                        bounds = p.rect;
                        first = false;
                    } else {
                        double right = std::max(bounds.x + bounds.w, p.rect.x + p.rect.w),
                               bottom = std::max(bounds.y + bounds.h, p.rect.y + p.rect.h);
                        bounds.x = std::min(bounds.x, p.rect.x);
                        bounds.y = std::min(bounds.y, p.rect.y);
                        bounds.w = right - bounds.x;
                        bounds.h = bottom - bounds.y;
                    }
                }
            if (!first)
                draw->AddRect(vec(t.view.to_screen({bounds.x, bounds.y}, point(origin))),
                              vec(t.view.to_screen({bounds.x + bounds.w, bounds.y + bounds.h},
                                                   point(origin))),
                              selection_color, 0, 0, 1.5f);
        }
        if (!t.source) {
            Point frame = t.camera_preview ? Point{}
                                           : Point{(double)t.document.state().start_x,
                                                   (double)t.document.state().start_y};
            ImVec2 a = vec(t.view.to_screen(frame, point(origin))),
                   b = vec(t.view.to_screen({frame.x + 400, frame.y + 254}, point(origin)));
            if (t.camera_preview) {
                const ImU32 shade = IM_COL32(10, 15, 20, 145);
                const ImVec2 end(origin.x + size.x, origin.y + size.y);
                float x1 = std::clamp(a.x, origin.x, end.x), x2 = std::clamp(b.x, origin.x, end.x);
                float y1 = std::clamp(a.y, origin.y, end.y), y2 = std::clamp(b.y, origin.y, end.y);
                draw->AddRectFilled(origin, ImVec2(end.x, y1), shade);
                draw->AddRectFilled(ImVec2(origin.x, y2), end, shade);
                draw->AddRectFilled(ImVec2(origin.x, y1), ImVec2(x1, y2), shade);
                draw->AddRectFilled(ImVec2(x2, y1), ImVec2(end.x, y2), shade);
            }
            draw->AddRect(a, b, IM_COL32(211, 185, 125, 180), 0, 0, 1.0f);
            draw->AddText(ImVec2(a.x + 7, a.y + 6), IM_COL32(229, 208, 159, 220),
                          std::any_of(t.document.state().planes.begin(), t.document.state().planes.end(),
                              [](const Plane &p) { return p.bound; }) ? "GAME FRAME  400 x 254" : "FRAME GUIDE  400 x 254  (layout not loaded)");
            double ground = t.document.state().ground - (t.camera_preview ? t.camera.y : 0);
            float gy = vec(t.view.to_screen({0, ground}, point(origin))).y;
            draw->AddLine(ImVec2(a.x, gy), ImVec2(b.x, gy), IM_COL32(211, 185, 125, 100));
        }
        if (marquee) {
            ImVec2 a = vec(t.view.to_screen(drag_start, point(origin))), b = io.MousePos;
            ImVec2 lo(std::min(a.x, b.x), std::min(a.y, b.y)),
                hi(std::max(a.x, b.x), std::max(a.y, b.y));
            draw->AddRectFilled(lo, hi, IM_COL32(37, 128, 222, 25));
            draw->AddRect(lo, hi, selection_color);
        }
        if (items.empty())
            draw->AddText(ImVec2(origin.x + 32, origin.y + 42), IM_COL32(143, 159, 175, 255),
                          "Drag artwork from Assets into the selected layer.");
        if (t.show_budget && t.camera_preview && !t.source && t.document.state().has_bdb)
            draw_camera_budget(t, cam, origin, world, hovered && !dragging && !panning && !marquee);
        draw->PopClipRect();
    }
    void request_asset_removal(Tab &t, int clicked = -1) {
        if (clicked >= 0 && !t.selected_assets.count(clicked))
            t.delete_assets = {clicked};
        else
            t.delete_assets.assign(t.selected_assets.begin(), t.selected_assets.end());
        t.request_asset_delete = !t.delete_assets.empty();
    }
    void removal_dialog(Tab &t) {
        // Defer until the tree, inspector and canvas have finished using the placement list.
        if (t.remove_placement) {
            t.selected = {t.remove_placement};
            t.remove_placement = 0;
            delete_selection(t);
        }
        if (t.request_asset_delete) {
            ImGui::OpenPopup("Delete assets?");
            t.request_asset_delete = false;
        }
        if (!ImGui::BeginPopupModal("Delete assets?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        const auto &objects = t.document.state().objects;
        size_t uses = std::count_if(objects.begin(), objects.end(), [&](const Placement &p) {
            return std::binary_search(t.delete_assets.begin(), t.delete_assets.end(), p.object.ii);
        });
        ImGui::Text("Delete %zu assets and %zu placements from this document?", t.delete_assets.size(), uses);
        ImGui::BeginChild("affected-art", ImVec2(415, 110), ImGuiChildFlags_Border);
        for (int id : t.delete_assets) {
            size_t slot = 0;
            if (t.document.image(id, &slot))
                ImGui::Text("#%d  %s", id, image_name(t, (int)slot).c_str());
        }
        ImGui::EndChild();
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 415);
        ImGui::TextWrapped("Includes hidden placements. External game or animation references may break. "
                           "Source files used for import stay untouched. Undo restores this edit.");
        ImGui::PopTextWrapPos();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::SetItemDefaultFocus();
        ImGui::SameLine();
        if (ImGui::Button(uses ? "Delete assets and placements" : "Delete assets")) {
            std::string why;
            if (t.document.erase_assets(t.delete_assets, uses != 0, why)) {
                t.selected_assets.clear();
                t.asset_anchor = -1;
                t.asset = 0;
                clean_selection();
                toast("Deleted assets. Ctrl+Z restores them and their placements.");
            } else error = why;
            ImGui::CloseCurrentPopup();
        }
        if (!smoke_dir.empty()) smoke_delete_assets = item_center();
        ImGui::EndPopup();
    }
    void assets(Tab &t, bool full) {
        const auto bank = t.document.state().assets;
        const auto &images = bank->data.images;
        t.asset = std::clamp(t.asset, 0, std::max(0, (int)images.size() - 1));
        if (!t.selected_assets.empty()) {
            std::set<int> available_ids;
            for (const auto &im : images) available_ids.insert(im.idx);
            for (auto it = t.selected_assets.begin(); it != t.selected_assets.end();) {
                if (!available_ids.count(*it)) it = t.selected_assets.erase(it);
                else ++it;
            }
        }
        smoke_asset_tiles.clear();
        ImGui::TextUnformatted("ASSETS");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(180);
        ImGui::InputTextWithHint("##search", "Search artwork", search, sizeof search);
        ImGui::SameLine();
        if (ImGui::Button("Import...")) ImGui::OpenPopup("asset-import-menu");
        if (ImGui::BeginPopup("asset-import-menu")) {
            if (ImGui::MenuItem("PNG / TGA / BMP / IMG files...")) import_dialog();
            if (ImGui::MenuItem("PNG / TGA / BMP folder...")) import_folder_dialog();
            if (ImGui::MenuItem("IMG folder...")) import_img_folder_dialog();
            if (ImGui::MenuItem("IMG dependencies from LOD...")) import_lod_dialog();
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(images.empty());
        if (ImGui::Button("Export sheet...")) request_sprite_sheet(t);
        if (!smoke_dir.empty()) smoke_sheet_button = item_center();
        ImGui::EndDisabled();
        if (!t.selected_assets.empty()) {
            ImGui::SameLine();
            if (ImGui::Button("Delete assets...")) request_asset_removal(t);
        }
        ImGui::SameLine();
        if (t.selected_assets.empty())
            ImGui::TextDisabled("Ctrl-click or Shift-click to select");
        else
            ImGui::TextDisabled("%zu selected", t.selected_assets.size());
        if (full) {
            bool available = !images.empty();
            ImGui::BeginDisabled(!available);
            if (ImGui::Button("Edit block...")) open_block_editor(t);
            ImGui::SameLine();
            if (ImGui::Button("Palette...")) open_palette_editor(t);
            ImGui::SameLine(); if (ImGui::Button("Replace...")) open_replace_artwork(t);
            ImGui::SameLine(); if (ImGui::Button("Canvas...")) open_canvas_resize(t);
            ImGui::SameLine();
            if (ImGui::Button("Export PNG...")) export_asset_png(t);
            ImGui::SameLine(); if (ImGui::Button("Export TGA...")) export_asset_tga(t);
            ImGui::SameLine();
            if (ImGui::Button("Find subframes..."))
                open_subframe_workshop(t, t.document.state().assets->data.images[t.asset].idx);
            ImGui::EndDisabled();
            ImGui::SameLine(); ImGui::TextDisabled("Double-click artwork to edit its pixels");
        }
        groups_strip(t, full);
        auto fold = [](std::string value) {
            for (char &c : value)
                if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
            return value;
        };
        const std::string filter = fold(search);
        std::vector<size_t> visible;
        for (size_t i = 0; i < images.size(); ++i)
            if (filter.empty() || fold(image_name(t, (int)i)).find(filter) != std::string::npos)
                visible.push_back(i);
        int cols = std::max(1, (int)(ImGui::GetContentRegionAvail().x / 124));
        if (ImGui::BeginTable("assetgrid", cols, ImGuiTableFlags_SizingStretchSame)) {
            for (auto tile = visible.begin(); tile != visible.end(); ++tile) {
                const size_t i = *tile;
                const std::string name = image_name(t, (int)i);
                ImGui::TableNextColumn();
                ImGui::PushID((int)i);
                const auto &im = images[i];
                ImVec2 p = ImGui::GetCursorScreenPos();
                float width = ImGui::GetContentRegionAvail().x, height = full ? 114.0f : 84.0f;
                const bool marked = t.selected_assets.count(im.idx) != 0;
                bool click = ImGui::Selectable("##asset", marked, 0, ImVec2(width, height));
                if (!smoke_dir.empty()) smoke_asset_tiles[im.idx] = item_center();
                if (full && t.reveal_asset && t.asset == (int)i) {
                    ImGui::SetScrollHereY(.5f); t.reveal_asset = false;
                }
                const auto &io = ImGui::GetIO();
                if (click) {
                    t.asset = (int)i;
                    if (io.KeyShift) {
                        auto anchor = std::find_if(visible.begin(), visible.end(),
                            [&](size_t slot) { return images[slot].idx == t.asset_anchor; });
                        if (anchor == visible.end()) {
                            anchor = tile;
                            t.asset_anchor = im.idx;
                        }
                        if (!io.KeyCtrl) t.selected_assets.clear();
                        for (auto entry = std::min(anchor, tile); entry <= std::max(anchor, tile); ++entry)
                            t.selected_assets.insert(images[*entry].idx);
                    } else {
                        t.asset_anchor = im.idx;
                        if (!io.KeyCtrl) t.selected_assets.clear();
                        if (io.KeyCtrl && marked) t.selected_assets.erase(im.idx);
                        else t.selected_assets.insert(im.idx);
                    }
                }
                if (!io.KeyCtrl && !io.KeyShift && ImGui::IsItemHovered() &&
                    ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    t.asset = (int)i; open_block_editor(t);
                }
                if (ImGui::BeginPopupContextItem("asset-tools")) {
                    t.asset = (int)i;
                    if (ImGui::MenuItem("Resize...")) open_resize(t, {ResizeKind::Asset, (ObjectId)im.idx});
                    if (ImGui::MenuItem("Edit block pixels...")) open_block_editor(t);
                    if (ImGui::MenuItem("Edit palette...")) open_palette_editor(t);
                    if (ImGui::MenuItem("Replace artwork...")) open_replace_artwork(t);
                    if (ImGui::MenuItem("Trim or pad canvas...")) open_canvas_resize(t);
                    if (ImGui::MenuItem("Export PNG...")) export_asset_png(t);
                    if (ImGui::MenuItem("Export indexed TGA...")) export_asset_tga(t);
                    if (ImGui::MenuItem("Find lossless subframes..."))
                        open_subframe_workshop(t, bank->data.images[i].idx);
                    ImGui::Separator();
                    if (ImGui::MenuItem(marked && t.selected_assets.size() > 1 ? "Delete selected assets..." : "Delete asset..."))
                        request_asset_removal(t, im.idx);
                    ImGui::EndPopup();
                }
                if (ImGui::BeginDragDropSource()) {
                    AssetPayload asset{t.id, (int)i};
                    ImGui::SetDragDropPayload("STUDIO_ASSET", &asset, sizeof asset);
                    ImGui::TextUnformatted(name.c_str());
                    ImGui::EndDragDropSource();
                }
                float scale = std::min((width - 16) / im.w, (height - 30) / im.h);
                ImVec2 a(p.x + (width - im.w * scale) / 2, p.y + 5),
                    b(a.x + im.w * scale, a.y + im.h * scale);
                image(ImGui::GetWindowDrawList(), t, (int)i, asset_palette(t, (int)i), a, b);
                ImGui::GetWindowDrawList()->PushClipRect(p, ImVec2(p.x + width, p.y + height),
                                                         true);
                ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + 6, p.y + height - 22),
                                                    IM_COL32(197, 208, 218, 255), name.c_str());
                ImGui::GetWindowDrawList()->PopClipRect();
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s\n%d x %d pixels | image %d", name.c_str(), im.w, im.h,
                                      im.idx);
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }
    #include "studio_asset_tools.inc"
    #include "studio_groups.inc"
    #include "studio_runtime_actors.inc"
    #include "studio_library_audit.inc"
    #include "studio_composite.inc"
    #include "studio_floor.inc"
    #include "studio_background.inc"
    #include "studio_mk3_layout.inc"
    #include "studio_batch_import.inc"
    bool game_build_running() const {
        if (library_audit_job.running()) return true;
        for (const auto &t : tabs)
            if (t->game_build.running())
                return true;
        return false;
    }
    void prepare_game(Tab &t) {
        fs::path folder;
        if (!smoke_dir.empty())
            folder = fs::u8path(smoke_dir) / "exports";
        else {
            char *pref = SDL_GetPrefPath("midway-bddtool", "studio");
            if (!pref) {
                error = "Cannot locate the export folder.";
                return;
            }
            folder = fs::u8path(pref) / "exports";
            SDL_free(pref);
        }
        auto stamp = std::chrono::high_resolution_clock::now().time_since_epoch().count();
        folder /= "export-" + std::to_string(stamp);
        auto package = std::make_unique<GameExport>();
        if (prepare_game_export(t.document, t.game_root, folder.u8string(), *package, error,
                                t.game_label)) {
            t.game_export = std::move(package);
            start_export_check(t);
            if ((!t.receipt_before || !t.receipt_before->valid) && !t.receipt_job.valid())
                start_receipt(t, t.game_export->root, false, true);
            toast("Export prepared. Review the changes below before applying.");
        }
    }
    void game_integration(Tab &t) {
        ImGui::TextUnformatted("GAME INTEGRATION");
        export_section_y = ImGui::GetItemRectMin().y;
        if (t.jump_to_export) { ImGui::SetScrollHereY(0); t.jump_to_export = false; }
        ImGui::TextWrapped(
            "Prepare the live layout, review it, then apply it to an existing game stage. The full "
            "game build regenerates LOAD2 tables and assembles the result.");
        ImGui::SetNextItemWidth(std::max(200.0f, ImGui::GetContentRegionAvail().x - 150));
        ImGui::InputTextWithHint("##game-root", "Game checkout folder", t.game_root,
                                 sizeof t.game_root);
        ImGui::SameLine();
        if (ImGui::Button("Choose folder..."))
            folder_dialog_open("Choose game checkout", t.game_root, sizeof t.game_root);
        ImGui::SetNextItemWidth(270);
        ImGui::InputTextWithHint("##game-label", "Stage label (automatic if empty)", t.game_label,
                                 sizeof t.game_label);
        bool busy = game_build_running();
        ImGui::BeginDisabled(busy || !t.game_root[0] || t.document.transaction_active());
        if (ImGui::Button("Prepare game export"))
            prepare_game(t);
        ImGui::EndDisabled();
        if (t.receipt_job.valid() && t.receipt_to_baseline)
            ImGui::TextColored(accent, "Capturing the existing build before source changes...");
        else if (t.receipt_before && !t.receipt_before->valid)
            ImGui::TextWrapped("Baseline capture unavailable: %s. Build and package the existing "
                               "stage first to enable a before/after comparison.",
                               t.receipt_before->error.c_str());
        if (t.game_export) {
            auto &package = *t.game_export;
            bool current = game_export_context_matches(package, t.document.state().revision, t.game_root, t.game_label);
            if (!current)
                ImGui::TextColored(accent,
                                   "Layout or destination changed. Prepare a fresh export.");
            ImGui::BeginChild("game-review", ImVec2(0, 210), ImGuiChildFlags_Border);
            ImGui::PushTextWrapPos(0);
            ImGui::TextUnformatted(package.report.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndChild();
            if (ImGui::Button("Copy export folder"))
                ImGui::SetClipboardText(package.folder.c_str());
            ImGui::SameLine();
            ImGui::BeginDisabled(busy || t.receipt_job.valid() || !current || package.applied);
            if (ImGui::Button("Apply reviewed export")) {
                if (apply_game_export(package, error)) {
                    start_export_check(t);
                    toast(package.build_script == "build.py"
                              ? "Game sources updated; backups saved. Run Build game next."
                              : "Game sources updated; backups saved. Run Build & verify ROMs next.");
                }
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(busy || t.receipt_job.valid() || !current || !package.applied);
            if (ImGui::Button(package.build_script == "build.py" ? "Build game" : "Build & verify ROMs")) {
                start_checked_game_build(t);
            }
            ImGui::EndDisabled();
            if (package.applied)
                ImGui::TextDisabled("%s", package.build_script == "build.py"
                    ? "Sources applied. ROM packaging and emulator verification follow the game build."
                    : "Sources applied. Build & verify ROMs packages a local ROM set without installing it.");
        }
        if (t.reviewed_job[0]) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
        if (ImGui::CollapsingHeader("Reviewed rebuild")) {
            ImGui::TextWrapped("Repeat a prepared savings job in a fresh scratch folder. The job "
                               "pins the reviewed sources and corrections, verifies packed artwork "
                               "and creates a local ROM ZIP. Nothing is installed.");
            ImGui::BeginDisabled(busy || t.receipt_job.valid());
            ImGui::SetNextItemWidth(-1);
            ImGui::InputTextWithHint("##reviewed-job", "Prepared job.json", t.reviewed_job,
                                     sizeof t.reviewed_job);
            if (ImGui::Button("Choose reviewed job..."))
                file_dialog_open("Choose reviewed build job", "Reviewed job\0*.json\0", t.reviewed_job,
                                 sizeof t.reviewed_job);
            ImGui::SameLine();
            ImGui::BeginDisabled(!t.reviewed_job[0] || !t.game_root[0]);
            if (ImGui::Button("Run reviewed rebuild")) {
                try {
                    auto plan = fs::canonical(fs::u8path(t.reviewed_job));
                    auto baseline = load_rom_receipt((plan.parent_path() / "baseline.romreceipt").u8string());
                    if (!baseline.valid) throw std::runtime_error(baseline.error);
                    auto stamp = std::chrono::high_resolution_clock::now().time_since_epoch().count();
                    auto output = plan.parent_path() / ("run-" + std::to_string(stamp));
                    char *base = SDL_GetBasePath();
                    if (!base) throw std::runtime_error("Cannot locate the bundled build adapter.");
                    auto adapter = fs::u8path(base) / "verified_build";
                    SDL_free(base);
                    if (t.game_build.start_reviewed(t.game_root, output.u8string() + ".log",
                            adapter.u8string(), plan.u8string(), output.u8string(), error)) {
                        t.reviewed_build = true;
                        t.reviewed_output = output.u8string();
                        t.receipt_before = std::make_unique<RomReceipt>(std::move(baseline));
                        t.receipt_after.reset();
                        toast("Reviewed rebuild started in a new scratch folder.");
                    }
                } catch (const std::exception &e) { error = e.what(); }
            }
            ImGui::EndDisabled();
            ImGui::EndDisabled();
            ImGui::TextDisabled("Select the job's candidate checkout above. Changed inputs stop the run.");
        }
        if (t.game_build.started()) {
            if (t.game_build.running())
                ImGui::TextColored(accent, "Game build running...");
            else if (t.game_build.exit_code() == 0)
                ImGui::TextColored(accent, "%s", t.reviewed_build
                    ? "Reviewed rebuild verified. Local ZIP ready; emulator stress testing is next."
                    : t.game_export && t.game_export->build_script != "build.py"
                    ? "Packed pixels and ROM build verified. ROMs: rom/bddtool/mk2.zip. Emulator check is next."
                    : "Game build finished successfully. Package and verify it in the emulator next.");
            else
                ImGui::TextColored(ImVec4(.98f, .48f, .42f, 1),
                                   "Game build failed (exit %d). See the log below.",
                                   t.game_build.exit_code());
            if (ImGui::SmallButton("Copy build log path"))
                ImGui::SetClipboardText(t.game_build.log_path().c_str());
            if (t.reviewed_build) {
                ImGui::SameLine();
                if (ImGui::SmallButton("Copy scratch folder"))
                    ImGui::SetClipboardText(t.reviewed_output.c_str());
                ImGui::TextWrapped("Output: %s", t.reviewed_output.c_str());
                ImGui::TextDisabled("Successful runs contain SUCCESS.json and rom/mk2.zip.");
            }
            std::ifstream log(fs::u8path(t.game_build.log_path()),
                              std::ios::binary | std::ios::ate);
            if (log) {
                auto end = log.tellg();
                log.seekg(end > std::streamoff(32768) ? end - std::streamoff(32768)
                                                      : std::streampos(0));
                std::string text((std::istreambuf_iterator<char>(log)), {});
                ImGui::BeginChild("build-log", ImVec2(0, 180), ImGuiChildFlags_Border,
                                  ImGuiWindowFlags_HorizontalScrollbar);
                ImGui::TextUnformatted(text.c_str());
                ImGui::EndChild();
            }
        }
        if (t.receipt_before && t.receipt_after && t.receipt_before->valid && t.receipt_after->valid) {
            auto artwork = compare_packed_artwork(t.receipt_before->artwork, t.receipt_after->artwork);
            if (artwork.available && artwork.regressions)
                ImGui::TextColored(ImVec4(1.f, .4f, .35f, 1.f),
                                   "Artwork check failed: %zu regression(s) in unedited stages.",
                                   artwork.regressions);
            else if (artwork.available)
                ImGui::TextWrapped("Unedited background check: %zu matching images. %zu edited "
                                   "stage(s) still need visual review.",
                                   artwork.unchanged_images, artwork.review_stages);
            else
                ImGui::TextWrapped("Decoded background comparison is unavailable for these receipts.");
            if (ImGui::SmallButton("Review ROM and artwork comparison")) {
                page = 3;
                t.optimize_mode = 3;
            }
            ImGui::TextDisabled("Comparison uses captured builds; rebuilds require a new capture.");
        }
        ImGui::Separator();
    }
    void start_optimization(Tab &t, int mode = 0) {
        t.manual_split_plan = false;
        t.optimize_progress = std::make_shared<OptimizeProgress>();
        auto progress = t.optimize_progress;
        auto doc = t.document;
        auto options = t.optimize_options;
        if (mode == 2) {
            options.compact_palettes = true;
            options.palette_reuse_only = true;
            options.max_pieces = 1;
            options.max_added_objects = 0;
            options.policy = 0;
        }
        if (doc.state().runtime_profile == "mk3cave") options.compact_palettes = false;
        t.optimize_static_palettes = false;
        t.optimize_job =
            std::async(std::launch::async, [doc = std::move(doc), options, progress, mode]() {
                return mode == 1 ? find_shared_savings(doc, options, progress.get())
                              : find_lossless_savings(doc, options, progress.get());
            });
    }
    void open_subframe_workshop(Tab &t, int image) {
        cancel_gesture();
        if (image < 0 || !t.document.image(image)) return;
        t.optimize_options.source_image = image;
        // Structural edits preserve palette indices unless the user explicitly reviews reuse.
        t.optimize_options.compact_palettes = false;
        t.optimize_options.palette_reuse_only = false;
        t.optimize_choice = 0;
        t.optimize_palette = 0;
        t.optimize_family_image = -1;
        t.optimize_plan.reset();
        if (auto *selected = t.document.image(image)) {
            int middle = std::max(4, (selected->w / 8) * 4);
            if (middle >= selected->w) middle = selected->w - 4;
            t.manual_split_x_cuts = selected->w >= 8 ? std::vector<int>{middle}
                                                     : std::vector<int>{};
            t.manual_split_y_cuts.clear();
            t.manual_split_error.clear();
        }
        page = 3;
        t.optimize_mode = 0;
        start_optimization(t);
    }
    void optimize(Tab &t) {
        if (ImGui::RadioButton("Subframes", t.optimize_mode == 0))
            t.optimize_mode = 0;
        ImGui::SameLine();
        if (ImGui::RadioButton("Repeat & Mirror", t.optimize_mode == 1))
            t.optimize_mode = 1;
        ImGui::SameLine();
        if (ImGui::RadioButton("Savings map", t.optimize_mode == 2))
            t.optimize_mode = 2;
        ImGui::SameLine();
        if (ImGui::RadioButton("ROM receipts", t.optimize_mode == 3))
            t.optimize_mode = 3;
        ImGui::SameLine();
        if (ImGui::RadioButton("Unused art", t.optimize_mode == 4))
            t.optimize_mode = 4;
        ImGui::SameLine();
        if (ImGui::RadioButton("Visibility", t.optimize_mode == 5))
            t.optimize_mode = 5;
        if (ImGui::RadioButton("Animated art", t.optimize_mode == 6))
            t.optimize_mode = 6;
        ImGui::SameLine();
        if (ImGui::RadioButton("Palettes", t.optimize_mode == 7))
            t.optimize_mode = 7;
        ImGui::Separator();
        if (t.optimize_mode == 7)
            palette_consolidation(t);
        else if (t.optimize_mode == 6)
            animated_art(t);
        else if (t.optimize_mode == 1)
            pattern_workshop(t);
        else if (t.optimize_mode == 2)
            savings_map(t);
        else if (t.optimize_mode == 3)
            rom_receipts(t);
        else if (t.optimize_mode == 4)
            unused_art(t);
        else if (t.optimize_mode == 5)
            visibility(t);
        else
            lossless_optimizer(t);
        stage_comparison(t);
    }
    void palette_consolidation(Tab &t) {
        heading("Exact palette consolidation",
                "Merge byte-identical RGB555 palettes with a reviewed slot remap.");
        ImGui::TextWrapped("This pass never approximates colors or changes image pixels. Palette slot identity can still matter to assembly, cycling and swaps, so source evidence and confirmation remain separate from the pixel proof.");
        if (ImGui::Button("Analyze exact duplicates")) {
            t.palette_plan = std::make_unique<PaletteConsolidation>(find_exact_palette_consolidation(t.document));
            t.palette_slots_reviewed = false;
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(t.audit_job.valid());
        if (ImGui::Button("Scan game references")) start_art_audit(t);
        ImGui::EndDisabled();
        if (t.audit_job.valid()) {
            ImGui::SameLine();
            int done = t.audit_progress->done, total = t.audit_progress->total;
            ImGui::ProgressBar(total ? float(done) / total : 0, {180, 0});
        }
        if (!t.palette_plan) {
            ImGui::TextDisabled("Analysis is read-only. No palette is removed automatically on Save.");
            return;
        }
        auto &plan = *t.palette_plan;
        bool current = plan.before.assets == t.document.state().assets &&
                       plan.before.revision == t.document.state().revision;
        if (!plan.error.empty()) {
            ImGui::TextWrapped("%s", plan.error.c_str());
            return;
        }
        ImGui::TextColored(accent, "Palettes %d -> %d  |  %llu bytes saved",
                           plan.baseline.palettes, plan.proposed.palettes,
                           (unsigned long long)(plan.baseline.palette_bytes - plan.proposed.palette_bytes));
        ImGui::TextDisabled("%s", plan.verified ? "Exact RGB555 placement/default remap passed" : "Verification failed");
        if (!current) ImGui::TextColored(accent, "Document changed. Analyze again before applying.");
        if (plan.merges.empty()) {
            ImGui::TextWrapped("No byte-identical palettes were found. Near-color or union grouping is intentionally excluded from this exact pass.");
            return;
        }
        bool audit_current = t.art_audit && t.art_audit->before.assets == t.document.state().assets &&
                             t.art_audit->before.revision == t.document.state().revision &&
                             t.art_audit->error.empty();
        if (audit_current)
            ImGui::TextDisabled("Reference evidence: %d source files scanned%s", t.art_audit->source_files,
                                t.art_audit->root.empty() ? " (document only)" : "");
        else
            ImGui::TextDisabled("Reference evidence has not been scanned for this document revision.");
        if (ImGui::BeginTable("palette-merges", 5,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
                                  ImGuiTableFlags_ScrollY,
                              {0, std::min(260.f, ImGui::GetContentRegionAvail().y - 105)})) {
            ImGui::TableSetupColumn("Remove"); ImGui::TableSetupColumn("Keep");
            ImGui::TableSetupColumn("Placed"); ImGui::TableSetupColumn("Defaults");
            ImGui::TableSetupColumn("Reference evidence"); ImGui::TableHeadersRow();
            for (const auto &m : plan.merges) {
                ImGui::TableNextRow(); ImGui::TableNextColumn();
                ImGui::Text("%d: %s", m.source, m.source_name.c_str());
                ImGui::TableNextColumn(); ImGui::Text("%d: %s", m.target, m.target_name.c_str());
                ImGui::TableNextColumn(); ImGui::Text("%d", m.placements);
                ImGui::TableNextColumn(); ImGui::Text("%d", m.defaults);
                ImGui::TableNextColumn();
                const ArtAuditEntry *entry = nullptr;
                if (audit_current)
                    for (const auto &e : t.art_audit->entries)
                        if (e.palette && e.id == m.source) { entry = &e; break; }
                if (!entry) ImGui::TextDisabled("Not scanned");
                else {
                    ImGui::TextWrapped("%s | %zu note(s)", entry->status.c_str(), entry->evidence.size());
                    if (ImGui::IsItemHovered()) {
                        ImGui::BeginTooltip();
                        for (const auto &line : entry->evidence) ImGui::TextWrapped("%s", line.c_str());
                        ImGui::EndTooltip();
                    }
                }
            }
            ImGui::EndTable();
        }
        ImGui::Checkbox("I reviewed palette slot, cycling and swap references", &t.palette_slots_reviewed);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Exact colors do not prove external code treats two palette slots as interchangeable.");
        ImGui::BeginDisabled(!current || !plan.verified || !t.palette_slots_reviewed);
        if (ImGui::Button("Apply exact palette merges")) {
            if (t.document.apply_palette_consolidation(plan, t.palette_slots_reviewed, error)) {
                t.palette_plan.reset();
                t.palette_slots_reviewed = false;
                toast("Exact palettes consolidated. Undo restores every original slot.");
            }
        }
        ImGui::EndDisabled(); ImGui::SameLine();
        if (ImGui::Button("Copy palette report"))
            ImGui::SetClipboardText(palette_consolidation_report(plan).c_str());
    }
    void compare_button(Tab &t, bool pattern) {
        if (ImGui::Button("Compare full stage")) {
            t.compare_visibility = false;
            t.compare_pattern = pattern;
            t.compare_camera = t.camera;
            t.compare_open = true;
        }
    }
    void lossless_optimizer(Tab &t) {
        heading("Subframes & lossless savings",
                "Trim blank space and split artwork into an exact, smaller reconstruction.");
        if (t.audit_review) {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, accent_surface(.16f));
            ImGui::BeginChild("audit-review-baseline", {0, t.optimize_plan ? 82.f : 64.f}, true);
            ImGui::TextColored(accent, "Library audit review: %s", t.audit_review_file.c_str());
            ImGui::Text("Reported %s estimate: %.1f KiB saved", t.audit_review_mode.c_str(),
                        t.audit_review_saved / 1024.0);
            if (t.optimize_plan && t.optimize_plan->verified) {
                const auto &p = *t.optimize_plan;
                int64_t fresh = (int64_t(p.baseline.video_bits) - int64_t(p.proposed.video_bits)) / 8;
                ImGui::Text("Fresh scratch scan: %.1f KiB saved  |  difference: %+.0f bytes",
                            fresh / 1024.0, double(fresh - t.audit_review_saved));
            } else ImGui::TextDisabled("Running the same bounded settings on the frozen scratch copy...");
            ImGui::EndChild();
            ImGui::PopStyleColor();
        }
        bool busy = t.optimize_job.valid() || t.manual_split_job.valid();
        int source = t.optimize_options.source_image;
        if (source >= 0) {
            auto *im = t.document.image(source);
            if (!im) t.optimize_options.source_image = source = -1;
            else {
                ImGui::TextColored(accent, "Selected artwork: Image %d  |  %d x %d", source, im->w, im->h);
                ImGui::SameLine();
                if (ImGui::SmallButton("Scan whole stage")) {
                    t.optimize_options.source_image = -1;
                    t.optimize_plan.reset();
                    t.manual_split_plan = false;
                }
                ImGui::TextDisabled("Every placement and palette variant is rebuilt together; palette indices are preserved by default.");
                if (ImGui::CollapsingHeader("Manual cut lines")) {
                    ImGui::TextWrapped("Place a precise lossless grid on a visible seam. The proposal "
                                       "must still pass reconstruction and runtime-order checks.");
                    bool cut_settings_changed = false;
                    bool suggesting = t.manual_split_job.valid();
                    ImGui::BeginDisabled(suggesting);
                    cut_settings_changed |= ImGui::Checkbox(
                        "Reuse exact or mirrored pieces", &t.manual_split_reuse);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Default: store identical/X/Y-mirrored cells once. Disable "
                                          "when every resulting piece must be edited independently.");
                    for (size_t i = 0; i < t.manual_split_x_cuts.size();) {
                        ImGui::PushID((int)i + 1000); ImGui::SetNextItemWidth(210);
                        cut_settings_changed |= ImGui::SliderInt(
                            "Vertical X", &t.manual_split_x_cuts[i], 4,
                            std::max(4, im->w - 4), "%d px");
                        t.manual_split_x_cuts[i] = std::clamp(
                            ((t.manual_split_x_cuts[i] + 2) / 4) * 4, 4,
                            std::max(4, im->w - 4));
                        ImGui::SameLine();
                        bool remove = ImGui::SmallButton("Remove"); ImGui::PopID();
                        if (remove) { t.manual_split_x_cuts.erase(t.manual_split_x_cuts.begin() + i);
                                      cut_settings_changed = true; }
                        else i++;
                    }
                    for (size_t i = 0; i < t.manual_split_y_cuts.size();) {
                        ImGui::PushID((int)i + 2000); ImGui::SetNextItemWidth(210);
                        cut_settings_changed |= ImGui::SliderInt(
                            "Horizontal Y", &t.manual_split_y_cuts[i], 1,
                            std::max(1, im->h - 1), "%d px");
                        t.manual_split_y_cuts[i] = std::clamp(t.manual_split_y_cuts[i], 1,
                                                              std::max(1, im->h - 1));
                        ImGui::SameLine();
                        bool remove = ImGui::SmallButton("Remove"); ImGui::PopID();
                        if (remove) { t.manual_split_y_cuts.erase(t.manual_split_y_cuts.begin() + i);
                                      cut_settings_changed = true; }
                        else i++;
                    }
                    auto unique_cuts = [](auto &cuts) {
                        std::sort(cuts.begin(), cuts.end());
                        cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
                    };
                    unique_cuts(t.manual_split_x_cuts);
                    unique_cuts(t.manual_split_y_cuts);
                    int pieces = ((int)t.manual_split_x_cuts.size() + 1) *
                                 ((int)t.manual_split_y_cuts.size() + 1);
                    bool can_add_x = im->w >= 8 &&
                        t.manual_split_x_cuts.size() < (size_t)(im->w / 4 - 1) &&
                        (t.manual_split_x_cuts.size() + 2) * (t.manual_split_y_cuts.size() + 1) <= 16;
                    ImGui::BeginDisabled(!can_add_x);
                    if (ImGui::SmallButton("+ Vertical guide")) {
                        for (int x = 4; x < im->w; x += 4)
                            if (std::find(t.manual_split_x_cuts.begin(), t.manual_split_x_cuts.end(), x) ==
                                t.manual_split_x_cuts.end()) { t.manual_split_x_cuts.push_back(x);
                                                               cut_settings_changed = true; break; }
                    }
                    ImGui::EndDisabled(); ImGui::SameLine();
                    bool can_add_y = im->h >= 2 &&
                        t.manual_split_y_cuts.size() < (size_t)(im->h - 1) &&
                        (t.manual_split_x_cuts.size() + 1) * (t.manual_split_y_cuts.size() + 2) <= 16;
                    ImGui::BeginDisabled(!can_add_y);
                    if (ImGui::SmallButton("+ Horizontal guide")) {
                        for (int y = 1; y < im->h; y++)
                            if (std::find(t.manual_split_y_cuts.begin(), t.manual_split_y_cuts.end(), y) ==
                                t.manual_split_y_cuts.end()) { t.manual_split_y_cuts.push_back(y);
                                                               cut_settings_changed = true; break; }
                    }
                    ImGui::EndDisabled();
                    ImGui::BeginDisabled(busy);
                    if (ImGui::Button("Suggest repeat cuts")) {
                        auto doc = t.document;
                        t.manual_split_progress = std::make_shared<OptimizeProgress>();
                        auto progress = t.manual_split_progress;
                        t.manual_split_error.clear();
                        t.manual_split_job = std::async(std::launch::async,
                            [doc = std::move(doc), source, progress]() mutable {
                                return suggest_manual_split(doc, source, progress.get());
                            });
                    }
                    ImGui::EndDisabled();
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Try up to 128 one- and two-axis grids. Keep only exact or "
                                          "mirrored reuse with net modeled savings.");
                    ImGui::SameLine();
                    ImGui::BeginDisabled(busy ||
                                         (t.manual_split_x_cuts.empty() && t.manual_split_y_cuts.empty()));
                    if (ImGui::Button("Preview manual split")) {
                        ManualSplitOptions split; split.image = source;
                        split.x_cuts = t.manual_split_x_cuts;
                        split.y_cuts = t.manual_split_y_cuts;
                        split.reuse_equivalent = t.manual_split_reuse;
                        t.optimize_plan = std::make_unique<OptimizationPlan>(
                            preview_manual_split(t.document, split));
                        t.manual_split_plan = true;
                        t.heat_regions = optimization_regions(*t.optimize_plan);
                        t.optimize_choice = 0;
                        t.optimize_family_image = -1;
                        t.manual_split_error.clear();
                        cut_settings_changed = false;
                    }
                    ImGui::EndDisabled(); ImGui::SameLine();
                    ImGui::TextDisabled("Creates %d exact pieces (16 max)", pieces);
                    if (!t.manual_split_error.empty())
                        ImGui::TextWrapped("%s", t.manual_split_error.c_str());
                    if (cut_settings_changed && t.manual_split_plan) {
                        t.optimize_plan.reset();
                        t.manual_split_plan = false;
                    }
                    ImGui::EndDisabled();
                    if (suggesting && t.manual_split_progress) {
                        int done = t.manual_split_progress->done;
                        int total = t.manual_split_progress->total;
                        ImGui::ProgressBar(total ? (float)done / total : 0, ImVec2(260, 0));
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Cancel suggestion"))
                            t.manual_split_progress->cancel = true;
                    }
                }
            }
        } else {
            ImGui::TextDisabled("Scope: whole stage. Use Find subframes on artwork for a focused review.");
        }
        ImGui::BeginDisabled(busy || t.pattern_job.valid() || t.pattern_search_job.valid() ||
                             t.document.transaction_active() || !t.document.state().has_bdb);
        if (ImGui::Button(source >= 0 ? "Find subframes" : "Find savings"))
            start_optimization(t);
        ImGui::SameLine();
        if (ImGui::Button("Find shared bases"))
            start_optimization(t, true);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Find a shared base across up to eight images, retaining each "
                              "image's unique details. Includes X/Y flips and translated matches; "
                              "palette indices are preserved.");
        ImGui::SameLine();
        if (ImGui::Button("Find palette reuse"))
            start_optimization(t, 2);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Normalize compatible static colors and reuse whole images, including "
                              "mirrors. Merges equivalent opaque indices across every used palette "
                              "variant. No extra placements; uses the palette limit below.");
        ImGui::SameLine();
        ImGui::Checkbox("Deep search", &t.optimize_options.deep);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(175);
        ImGui::Combo("##opt-policy", &t.optimize_options.policy,
                     "Smallest video data\0Balanced\0Fewer placements\0");
        if (ImGui::CollapsingHeader("Search limits")) {
            ImGui::BeginDisabled(t.document.state().runtime_profile == "mk3cave");
            ImGui::Checkbox("Try compact palette copies", &t.optimize_options.compact_palettes);
            ImGui::EndDisabled();
            if (t.document.state().runtime_profile == "mk3cave")
                ImGui::TextDisabled("Cave export keeps its seven palettes and protects the cavern/water layer.");
            ImGui::SetNextItemWidth(180);
            ImGui::SliderInt("Pieces per image", &t.optimize_options.max_pieces, 1, 16);
            ImGui::SetNextItemWidth(180);
            ImGui::SliderInt("Additional placements", &t.optimize_options.max_added_objects, 0,
                             256);
            ImGui::SetNextItemWidth(180);
            ImGui::SliderInt("Total palette cap", &t.optimize_options.max_palettes, 1, 256);
            ImGui::TextWrapped("The default palette cap is 45 from the reviewed game budget. "
                               "This counts stored palettes, not measured runtime usage. "
                               "Increasing it needs a game-specific budget check.");
        }
        ImGui::EndDisabled();
        if (busy) {
            int done = t.optimize_progress->done, total = t.optimize_progress->total;
            ImGui::ProgressBar(total ? (float)done / total : 0, ImVec2(280, 0));
            ImGui::SameLine();
            if (ImGui::Button("Cancel scan"))
                t.optimize_progress->cancel = true;
        }
        if (!t.optimize_plan) {
            ImGui::Spacing();
            ImGui::TextWrapped(
                "Searches palette-aware cuts, cropped regions, repeated subdivisions, "
                "and horizontal/vertical mirror reuse. Review a reconstruction before applying; "
                "the original artwork stays editable while the scan runs.");
            return;
        }
        auto &plan = *t.optimize_plan;
        if (plan.options.palette_reuse_only)
            ImGui::TextColored(accent, "Palette-aware whole-image reuse | no extra placements");
        if (!plan.error.empty()) {
            ImGui::TextWrapped("%s", plan.error.c_str());
            return;
        }
        compare_button(t, false);
        bool current = plan.before.assets == t.document.state().assets &&
                       plan.before.revision == t.document.state().revision;
        if (!current)
            ImGui::TextColored(accent, "Document changed. Scan again to apply a new proposal.");
        double saved = (double)(plan.baseline.video_bits - plan.proposed.video_bits) / 8;
        ImGui::TextColored(
            accent, "Estimated video data: %.1f KB -> %.1f KB  |  %.1f KB saved (%.1f%%)",
            plan.baseline.video_bits / 8192.0, plan.proposed.video_bits / 8192.0, saved / 1024.0,
            plan.baseline.video_bits ? saved * 800 / plan.baseline.video_bits : 0);
        ImGui::Text("Placements %d -> %d    Images %d -> %d    Palettes %d -> %d",
                    plan.baseline.objects, plan.proposed.objects, plan.baseline.images,
                    plan.proposed.images, plan.baseline.palettes, plan.proposed.palettes);
        ImGui::Text("Table estimate %llu -> %llu B    Palette data %llu -> %llu B",
                    (unsigned long long)plan.baseline.table_bytes,
                    (unsigned long long)plan.proposed.table_bytes,
                    (unsigned long long)plan.baseline.palette_bytes,
                    (unsigned long long)plan.proposed.palette_bytes);
        ImGui::TextWrapped(
            "Video estimates assume auto BPP, zero compression and 16-bit alignment. "
            "LOAD2 output, bank space, and runtime object/DMA peaks still need build "
            "verification.");
        if (ImGui::Button("Copy analysis report"))
            ImGui::SetClipboardText(optimization_report(plan).c_str());
        bool reindexed = std::any_of(plan.changes.begin(), plan.changes.end(),
                                     [](const auto &c) { return c.reindexed; });
        if (reindexed) {
            ImGui::Checkbox("Affected palettes are static (not cycled or swapped by game code)",
                            &t.optimize_static_palettes);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip(
                    "Exact RGB555 pixels are proven for every current placement palette. "
                    "Runtime palette animation cannot be inferred from BDB/BDD alone. Disable "
                    "compact palette copies for index-preserving proposals.");
        }
        ImGui::BeginDisabled(busy || !current || !plan.verified || plan.changes.empty() ||
                             (reindexed && !t.optimize_static_palettes));
        if (ImGui::Button("Apply verified proposal")) {
            if (t.document.apply_optimization(plan, error)) {
                t.selected.clear();
                auto focused = std::find_if(plan.changes.begin(), plan.changes.end(), [&](const auto &change) {
                    return change.source_image == plan.options.source_image && !change.pieces.empty();
                });
                if (focused != plan.changes.end()) {
                    size_t slot = 0;
                    if (t.document.image(focused->pieces.front().image, &slot)) {
                        t.asset = (int)slot;
                        t.asset_anchor = focused->pieces.front().image;
                        t.selected_assets = {t.asset_anchor};
                    }
                } else {
                    t.asset = 0;
                }
                toast("Optimization applied. Undo restores all artwork, palettes and placements.");
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::TextDisabled("%s", plan.verified ? (plan.changes.empty() ? "No changes proposed"
                                           : "Exact reconstruction and static runtime order passed")
                                                : "Reconstruction or runtime order not verified");
        if (plan.changes.empty()) {
            ImGui::TextWrapped("No net savings found within these limits. Try Deep search or a "
                               "different placement/palette budget.");
            return;
        }
        t.optimize_choice = std::clamp(t.optimize_choice, 0, (int)plan.changes.size() - 1);
        ImGui::BeginChild("opt-candidates", ImVec2(215, 280), ImGuiChildFlags_Border);
        for (size_t i = 0; i < plan.changes.size(); i++) {
            const auto &c = plan.changes[i];
            char label[100];
            std::snprintf(label, sizeof label, "Image %d: %zu pieces##%zu", c.source_image,
                          c.pieces.size(), i);
            if (ImGui::Selectable(label, t.optimize_choice == (int)i)) {
                t.optimize_choice = (int)i;
                t.optimize_palette = 0;
                t.optimize_family_image = -1;
            }
        }
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("opt-preview", ImVec2(0, 280), ImGuiChildFlags_Border);
        const auto &change = plan.changes[t.optimize_choice];
        std::vector<int> variants;
        for (const auto &kv : change.pieces.front().palettes)
            variants.push_back(kv.first);
        t.optimize_palette = std::clamp(t.optimize_palette, 0, (int)variants.size() - 1);
        int pi = variants[t.optimize_palette];
        ImGui::Text("Source palette %d: %s", pi, plan.before.assets->data.palettes[pi].name);
        if (variants.size() > 1) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Next palette"))
                t.optimize_palette = (t.optimize_palette + 1) % (int)variants.size();
        }
        ImGui::Checkbox("Show cuts, BPP and shared tile IDs", &t.optimize_cuts);
        const auto &images = plan.before.assets->data.images;
        auto it = std::find_if(images.begin(), images.end(),
                               [&](const auto &im) { return im.idx == change.source_image; });
        int trimmed = it->w * it->h;
        for (const auto &piece : change.pieces)
            trimmed -= piece.w * piece.h;
        if (change.residual) ImGui::TextDisabled("Shared base + unique details; exact pixels retained");
        else ImGui::TextDisabled("%d transparent pixels trimmed from stored regions", trimmed);
        std::map<int, int> family_uses;
        uint64_t independent_bits = 0, unique_bits = 0;
        int mirror_cells = 0;
        for (const auto &piece : change.pieces) {
            family_uses[piece.image]++;
            const auto &after = plan.after.assets->data.images;
            auto tile = std::find_if(after.begin(), after.end(),
                                     [&](const auto &im) { return im.idx == piece.image; });
            if (tile != after.end()) independent_bits += optimization_image_bits(*tile);
            mirror_cells += piece.flip_x || piece.flip_y;
        }
        for (const auto &[image_id, count] : family_uses) {
            const auto &after = plan.after.assets->data.images;
            auto tile = std::find_if(after.begin(), after.end(),
                                     [&](const auto &im) { return im.idx == image_id; });
            if (tile != after.end()) unique_bits += optimization_image_bits(*tile);
        }
        int reused_cells = (int)change.pieces.size() - (int)family_uses.size();
        if (reused_cells > 0) {
            ImGui::TextColored(accent,
                "%zu cells -> %zu stored payloads | %d reused | %d mirrored | %.1f KiB payload avoided",
                change.pieces.size(), family_uses.size(), reused_cells, mirror_cells,
                (independent_bits - unique_bits) / 8192.0);
            ImGui::TextDisabled("Shared families:"); ImGui::SameLine();
            for (const auto &[image_id, count] : family_uses) if (count > 1) {
                ImGui::PushID(image_id);
                char family[48]; std::snprintf(family, sizeof family, "Image %d x%d", image_id, count);
                if (ImGui::Selectable(family, t.optimize_family_image == image_id,
                                      ImGuiSelectableFlags_None, ImVec2(105, 0)))
                    t.optimize_family_image = t.optimize_family_image == image_id ? -1 : image_id;
                ImGui::PopID(); ImGui::SameLine();
            }
            ImGui::NewLine();
        } else t.optimize_family_image = -1;
        float half = (ImGui::GetContentRegionAvail().x - 18) / 2;
        auto origin = ImGui::GetCursorScreenPos();
        float scale = std::min(half / it->w, 190.0f / it->h);
        auto draw = ImGui::GetWindowDrawList();
        optimize_before_textures.renderer = optimize_after_textures.renderer = renderer;
        auto tex = optimize_before_textures.get(plan.before, (int)(it - images.begin()), pi);
        ImVec2 a(origin.x, origin.y + 20), b(a.x + it->w * scale, a.y + it->h * scale);
        ImVec2 original_a = a, original_b = b;
        draw->AddText(origin, IM_COL32_WHITE, "Original");
        draw->AddRectFilled(a, b, IM_COL32(30, 35, 43, 255));
        if (tex)
            draw->AddImage((ImTextureID)(intptr_t)tex, a, b);
        if (t.manual_split_plan && change.source_image == t.optimize_options.source_image) {
            for (int cut : t.manual_split_x_cuts) {
                float x = a.x + cut * scale;
                draw->AddLine(ImVec2(x, a.y), ImVec2(x, b.y), selection_color, 2.5f);
                draw->AddTriangleFilled(ImVec2(x - 5, a.y), ImVec2(x + 5, a.y),
                                        ImVec2(x, a.y + 7), selection_color);
            }
            for (int cut : t.manual_split_y_cuts) {
                float y = a.y + cut * scale;
                draw->AddLine(ImVec2(a.x, y), ImVec2(b.x, y), selection_color, 2.5f);
                draw->AddTriangleFilled(ImVec2(a.x, y - 5), ImVec2(a.x, y + 5),
                                        ImVec2(a.x + 7, y), selection_color);
            }
        }
        origin.x += half + 18;
        a.x += half + 18;
        b.x += half + 18;
        draw->AddText(origin, IM_COL32_WHITE, "Exact reconstruction");
        draw->AddRectFilled(a, b, IM_COL32(30, 35, 43, 255));
        for (const auto &p : change.pieces) {
            const auto &after = plan.after.assets->data.images;
            auto tile = std::find_if(after.begin(), after.end(),
                                     [&](const auto &im) { return im.idx == p.image; });
            auto image = optimize_after_textures.get(plan.after, (int)(tile - after.begin()),
                                                     p.palettes.at(pi));
            ImVec2 lo(a.x + p.x * scale, a.y + p.y * scale),
                hi(lo.x + p.w * scale, lo.y + p.h * scale);
            if (image)
                draw->AddImage((ImTextureID)(intptr_t)image, lo, hi,
                               ImVec2(p.flip_x ? 1.0f : 0.0f, p.flip_y ? 1.0f : 0.0f),
                               ImVec2(p.flip_x ? 0.0f : 1.0f, p.flip_y ? 0.0f : 1.0f));
            int bpp = bdd_core_load2_bpp_for_max_pixel(
                bdd_core_image_max_pixel(tile->pix.data(), tile->w, tile->h));
            if (t.optimize_cuts) {
                ImU32 color = IM_COL32(70 + (p.image * 37) % 150, 110 + (p.image * 17) % 140,
                                       150 + (p.image * 11) % 100, 255);
                bool family_selected = t.optimize_family_image == p.image;
                draw->AddRect(lo, hi, family_selected ? selection_color : color, 0, 0,
                              family_selected ? 3.5f : 1.5f);
                char tag[48];
                std::snprintf(tag, sizeof tag, "%d:%db %s%s", p.image, bpp, p.flip_x ? "X" : "",
                              p.flip_y ? "Y" : "");
                draw->PushClipRect(lo, hi, true);
                draw->AddText(ImVec2(lo.x + 3, lo.y + 2), color, tag);
                draw->PopClipRect();
            }
            if (ImGui::IsMouseHoveringRect(lo, hi))
                ImGui::SetTooltip("Shared tile %d | %d x %d | %d BPP\n%s%s", p.image, p.w, p.h, bpp,
                                  p.flip_x ? "X flip " : "", p.flip_y ? "Y flip" : "");
        }
        bool reposition_manual = false;
        if (t.manual_split_plan && change.source_image == t.optimize_options.source_image &&
            ImGui::IsMouseHoveringRect(original_a, original_b)) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            ImGui::SetTooltip("Click or drag to move the nearest enabled cut line");
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                auto mouse = ImGui::GetIO().MousePos;
                float distance = std::numeric_limits<float>::max();
                int axis = -1, index = -1;
                for (size_t i = 0; i < t.manual_split_x_cuts.size(); i++) {
                    float d = std::abs(mouse.x -
                                       (original_a.x + t.manual_split_x_cuts[i] * scale));
                    if (d < distance) { distance = d; axis = 0; index = (int)i; }
                }
                for (size_t i = 0; i < t.manual_split_y_cuts.size(); i++) {
                    float d = std::abs(mouse.y -
                                       (original_a.y + t.manual_split_y_cuts[i] * scale));
                    if (d < distance) { distance = d; axis = 1; index = (int)i; }
                }
                if (axis == 0 && index >= 0 && it->w >= 8) {
                    int pixel = (int)std::lround((mouse.x - original_a.x) / scale);
                    int snapped = std::clamp(((pixel + 2) / 4) * 4, 4, it->w - 4);
                    bool duplicate = std::count(t.manual_split_x_cuts.begin(),
                                                t.manual_split_x_cuts.end(), snapped) >
                                     (snapped == t.manual_split_x_cuts[index] ? 1 : 0);
                    reposition_manual = !duplicate && snapped != t.manual_split_x_cuts[index];
                    if (reposition_manual) t.manual_split_x_cuts[index] = snapped;
                } else if (axis == 1 && index >= 0 && it->h >= 2) {
                    int pixel = (int)std::lround((mouse.y - original_a.y) / scale);
                    int snapped = std::clamp(pixel, 1, it->h - 1);
                    bool duplicate = std::count(t.manual_split_y_cuts.begin(),
                                                t.manual_split_y_cuts.end(), snapped) >
                                     (snapped == t.manual_split_y_cuts[index] ? 1 : 0);
                    reposition_manual = !duplicate && snapped != t.manual_split_y_cuts[index];
                    if (reposition_manual) t.manual_split_y_cuts[index] = snapped;
                }
            }
        }
        ImGui::Dummy(ImVec2(half * 2 + 18, 220));
        ImGui::EndChild();
        if (reposition_manual) {
            ManualSplitOptions split; split.image = change.source_image;
            split.x_cuts = t.manual_split_x_cuts;
            split.y_cuts = t.manual_split_y_cuts;
            split.reuse_equivalent = t.manual_split_reuse;
            t.optimize_plan = std::make_unique<OptimizationPlan>(
                preview_manual_split(t.document, split));
            t.heat_regions = optimization_regions(*t.optimize_plan);
            return; // References into the previous plan are invalid after replacement.
        }
        if (ImGui::CollapsingHeader("Skipped artwork and model details"))
            ImGui::TextWrapped("%s", optimization_report(plan).c_str());
    }
    void start_pattern(Tab &t, bool suggest = false) {
        t.pattern_search.reset();
        auto doc = t.document;
        t.pattern_job = std::async(
            std::launch::async, [doc = std::move(doc), options = t.pattern_options, suggest]() {
                return suggest ? suggest_pattern(doc, options) : preview_pattern(doc, options);
            });
        t.pattern_plan.reset();
    }
    void start_pattern_search(Tab &t) {
        auto doc = t.document;
        t.pattern_progress = std::make_shared<OptimizeProgress>();
        t.pattern_search_job =
            std::async(std::launch::async, [doc = std::move(doc), options = t.pattern_options,
                                            progress = t.pattern_progress]() {
                return discover_patterns(doc, options, progress.get());
            });
        t.pattern_search.reset();
        t.pattern_plan.reset();
        t.pattern_proposal = 0;
    }
    void choose_pattern(Tab &t, int index) {
        t.pattern_proposal = index;
        t.pattern_plan = std::make_unique<PatternPlan>(t.pattern_search->proposals[index]);
        t.pattern_options = t.pattern_plan->options;
        t.pattern_palette = 0;
    }
    void pattern_workshop(Tab &t) {
        heading("Repeat & Mirror", "Try a reusable spike group or a mirrored pillar side.");
        ImGui::TextWrapped(
            "This changes artwork. Review the silhouette and shading before applying. "
            "Use a whole layer to replace unique spike objects with a repeated group.");
        const auto &state = t.document.state();
        if (!state.assets || state.assets->data.images.empty())
            return;
        if (!ImGui::BeginTable("pattern-workspace", 2,
                               ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable))
            return;
        ImGui::TableSetupColumn("Controls", ImGuiTableColumnFlags_WidthFixed, 330);
        ImGui::TableSetupColumn("Preview", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        auto &o = t.pattern_options;
        bool busy = t.pattern_job.valid() || t.pattern_search_job.valid(), changed = false;
        ImGui::BeginDisabled(busy || t.optimize_job.valid());
        int scope = o.plane < 0 ? 0 : 1;
        ImGui::SetNextItemWidth(270);
        if (ImGui::Combo("Scope", &scope, "One image (all uses)\0Whole layer\0")) {
            o.plane =
                scope ? std::clamp(t.plane, 0, std::max(0, (int)state.planes.size() - 1)) : -1;
            changed = true;
        }
        const State *source_state = &state;
        if (o.plane >= 0) {
            ImGui::SetNextItemWidth(270);
            if (ImGui::BeginCombo("Layer", o.plane < (int)state.planes.size()
                                               ? state.planes[o.plane].name.c_str()
                                               : "Choose layer")) {
                for (size_t i = 0; i < state.planes.size(); i++)
                    if (ImGui::Selectable(state.planes[i].name.c_str(), o.plane == (int)i)) {
                        o.plane = (int)i;
                        changed = true;
                    }
                ImGui::EndCombo();
            }
            if (t.pattern_input != state.assets || t.pattern_revision != state.revision ||
                t.pattern_source_plane != o.plane) {
                t.pattern_source_error.clear();
                t.pattern_source_cache = pattern_source(state, o.plane, t.pattern_source_error);
                t.pattern_input = state.assets;
                t.pattern_revision = state.revision;
                t.pattern_source_plane = o.plane;
                changed = true;
            }
            if (!t.pattern_source_cache.assets) {
                ImGui::EndDisabled();
                ImGui::TextWrapped("%s", t.pattern_source_error.c_str());
                ImGui::EndTable();
                return;
            }
            source_state = &t.pattern_source_cache;
            o.image = source_state->assets->data.images.back().idx;
            ImGui::TextWrapped(
                "The layer is composed in draw order. The chosen group repeats over "
                "its full artwork bounds. Other layers keep their original artwork.");
        }
        auto find_source = [&]() -> const BddCoreImage * {
            for (const auto &im : source_state->assets->data.images)
                if (im.idx == o.image)
                    return &im;
            return nullptr;
        };
        auto source = find_source();
        if (!source) {
            t.pattern_plan.reset();
            o.image = state.assets->data
                          .images[std::clamp(t.asset, 0, (int)state.assets->data.images.size() - 1)]
                          .idx;
            source = find_source();
        }
        if (o.plane < 0) {
            ImGui::SetNextItemWidth(270);
            auto label = "Image " + std::to_string(o.image) + "  (" + std::to_string(source->w) +
                         " x " + std::to_string(source->h) + ")";
            if (ImGui::BeginCombo("Artwork", label.c_str())) {
                for (const auto &im : state.assets->data.images) {
                    auto name = "Image " + std::to_string(im.idx) + "  (" + std::to_string(im.w) +
                                " x " + std::to_string(im.h) + ")";
                    if (ImGui::Selectable(name.c_str(), im.idx == o.image)) {
                        o.image = im.idx;
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
            if (ImGui::Button("Use selected artwork")) {
                const auto *selected =
                    t.selected.empty() ? nullptr : t.document.object(t.selected[0]);
                o.image = selected ? selected->object.ii
                                   : state.assets->data
                                         .images[std::clamp(
                                             t.asset, 0, (int)state.assets->data.images.size() - 1)]
                                         .idx;
                changed = true;
            }
        }
        source = find_source();
        int mode = (int)o.mode;
        ImGui::SetNextItemWidth(270);
        if (ImGui::Combo(
                "Method", &mode,
                "Repeat across X\0Repeat across Y\0Mirror left/right\0Mirror top/bottom\0")) {
            o.mode = (PatternMode)mode;
            changed = true;
        }
        bool vertical = mode == 1 || mode == 3, repeat = mode < 2;
        int length = vertical ? source->h : source->w, unit = vertical ? 1 : 4;
        int span = std::clamp(o.span / unit, 1, std::max(1, length / unit));
        int offset = std::clamp(o.offset / unit, 0, std::max(0, length / unit - span));
        if (repeat) {
            int pixels = span * unit;
            ImGui::SetNextItemWidth(205);
            if (ImGui::SliderInt(vertical ? "Group height" : "Group width", &pixels, unit,
                                 std::max(unit, length / unit * unit), "%d px")) {
                span = std::max(1, (pixels + unit / 2) / unit);
                changed = true;
            }
            offset = std::min(offset, std::max(0, length / unit - span));
            pixels = offset * unit;
            ImGui::SetNextItemWidth(205);
            if (ImGui::SliderInt(vertical ? "Source Y" : "Source X", &pixels, 0,
                                 std::max(0, length - span * unit), "%d px")) {
                offset = (pixels + unit / 2) / unit;
                changed = true;
            }
            changed |= ImGui::Checkbox("Alternate mirrored groups", &o.alternate_flip);
            ImGui::TextWrapped("Use %d pixels starting at %d; repeat to fill the artwork bounds.",
                               span * unit, offset * unit);
        } else
            changed |=
                ImGui::Checkbox(vertical ? "Keep bottom side" : "Keep right side", &o.use_far_side);
        changed |= o.span != span * unit || o.offset != offset * unit;
        o.span = span * unit;
        o.offset = offset * unit;
        if (changed) {
            t.pattern_plan.reset();
            t.pattern_search.reset();
            t.pattern_palette = 0;
        }
        if (ImGui::Button("Preview pattern & savings")) {
            start_pattern(t);
        }
        if (repeat) {
            if (ImGui::Button("Find closest group"))
                start_pattern(t, true);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip(
                    "Samples source groups at this size and favors fewer changed pixels, "
                    "with extra weight for silhouette changes. Review the result before applying.");
        }
        if (ImGui::Button("Discover sizes & mirrors"))
            start_pattern_search(t);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Search group sizes, source windows, alternating flips and mirrored "
                              "sides on this axis. Compare verified proposals before applying.");
        ImGui::EndDisabled();
        if (t.pattern_search_job.valid()) {
            int total = std::max(1, t.pattern_progress->total.load());
            ImGui::ProgressBar((float)t.pattern_progress->done.load() / total, ImVec2(-1, 16));
            if (ImGui::Button("Cancel discovery"))
                t.pattern_progress->cancel = true;
            if (t.pattern_progress->cancel)
                ImGui::TextDisabled("Cancelling after the current packing pass...");
        }
        if (t.pattern_search) {
            const auto &search = *t.pattern_search;
            ImGui::TextWrapped("%d windows sampled; %d proposals packed.", search.sampled,
                               search.packed);
            if (!search.error.empty())
                ImGui::TextWrapped("%s", search.error.c_str());
            else if (search.proposals.empty())
                ImGui::TextWrapped(
                    "No saving found within this bounded search. Try a manual group.");
            else {
                ImGui::TextDisabled("Choose a tradeoff (fewest changed pixels first)");
                ImGui::BeginDisabled(busy || t.optimize_job.valid());
                ImGui::BeginChild("discovered-patterns", ImVec2(0, 150), ImGuiChildFlags_Border);
                const auto &original = search.baseline;
                for (size_t i = 0; i < search.proposals.size(); i++) {
                    const auto &p = search.proposals[i];
                    const char *methods[] = {"Repeat X", "Repeat Y", "Mirror X", "Mirror Y"};
                    char label[180];
                    std::snprintf(label, sizeof label, "%s%s | %d px @ %d###proposal%zu",
                                  methods[(int)p.options.mode],
                                  p.options.alternate_flip && (int)p.options.mode < 2 ? " + flip"
                                                                                      : "",
                                  p.options.span, p.options.offset, i);
                    if ((int)p.options.mode >= 2)
                        std::snprintf(label, sizeof label, "%s | keep %s###proposal%zu",
                                      methods[(int)p.options.mode],
                                      p.options.use_far_side
                                          ? ((int)p.options.mode == 2 ? "right" : "bottom")
                                          : ((int)p.options.mode == 2 ? "left" : "top"),
                                      i);
                    if (ImGui::Selectable(label, t.pattern_proposal == (int)i))
                        choose_pattern(t, (int)i);
                    if (!p.changed_pixels)
                        ImGui::TextColored(accent, "Exact appearance");
                    ImGui::TextDisabled(
                        "Save %llu B | changed %llu | silhouette %llu",
                        (unsigned long long)((original.video_bits - p.packing.proposed.video_bits) /
                                             8),
                        (unsigned long long)p.changed_pixels,
                        (unsigned long long)p.silhouette_pixels);
                }
                ImGui::EndChild();
                ImGui::EndDisabled();
            }
        }
        if (busy)
            ImGui::TextDisabled("Building preview and checking reusable pieces...");
        ImGui::TableSetColumnIndex(1);
        auto *plan = t.pattern_plan.get();
        if (plan && !plan->valid)
            ImGui::TextWrapped("%s", plan->error.c_str());
        bool current =
            plan && plan->before.assets == state.assets && plan->before.revision == state.revision;
        if (plan && plan->valid) {
            compare_button(t, true);
            auto original = optimization_budget(plan->before);
            const auto &packed = plan->packing.proposed;
            double delta = ((double)original.video_bits - packed.video_bits) / 8;
            ImGui::TextColored(accent, "%llu changed pixels (%.1f%%)",
                               (unsigned long long)plan->changed_pixels,
                               100.0 * plan->changed_pixels / (source->w * source->h));
            ImGui::Text("%llu silhouette pixels | %d placements affected",
                        (unsigned long long)plan->silhouette_pixels, plan->uses);
            ImGui::Text("Estimated stage video: %.1f -> %.1f KB | %+.0f bytes saved",
                        original.video_bits / 8192.0, packed.video_bits / 8192.0, delta);
            ImGui::TextWrapped(
                "Placements %d -> %d | Tables %llu -> %llu B | Palette indices preserved",
                original.objects, packed.objects, (unsigned long long)original.table_bytes,
                (unsigned long long)packed.table_bytes);
            ImGui::TextWrapped(
                "Savings include the proposed split and reuse. These are modeled bytes; "
                "packed ROM and runtime costs still need build verification.");
            if (!current)
                ImGui::TextColored(accent, "Document changed. Generate a fresh preview to apply.");
            ImGui::BeginDisabled(busy || t.optimize_job.valid() || !current ||
                                 t.document.transaction_active() ||
                                 (!plan->changed_pixels && plan->packing.changes.empty()));
            if (ImGui::Button("Apply artwork change + reuse")) {
                if (t.document.apply_pattern(*plan, error)) {
                    t.selected.clear();
                    t.asset = 0;
                    toast("Pattern and reuse applied. Undo restores the original artwork and "
                          "placements.");
                }
            }
            ImGui::EndDisabled();
        }
        // The unpacked preview has the same geometry; the packing verifier proves its
        // reconstruction.
        const State &before = plan && plan->valid ? plan->source : *source_state;
        auto it = std::find_if(before.assets->data.images.begin(), before.assets->data.images.end(),
                               [&](const auto &im) { return im.idx == o.image; });
        if (it == before.assets->data.images.end()) {
            ImGui::EndTable();
            return;
        }
        int slot = (int)(it - before.assets->data.images.begin());
        std::vector<int> variants;
        for (const auto &p : before.objects)
            if (p.object.ii == o.image && p.object.fl >= 0 &&
                p.object.fl < (int)before.assets->data.palettes.size() &&
                std::find(variants.begin(), variants.end(), p.object.fl) == variants.end())
                variants.push_back(p.object.fl);
        if (variants.empty()) {
            ImGui::EndTable();
            return;
        }
        t.pattern_palette = std::clamp(t.pattern_palette, 0, (int)variants.size() - 1);
        int pi = variants[t.pattern_palette];
        ImGui::Text("Palette %d: %s", pi, before.assets->data.palettes[pi].name);
        if (variants.size() > 1) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Next palette"))
                t.pattern_palette = (t.pattern_palette + 1) % (int)variants.size();
        }
        ImGui::Checkbox("Highlight changed pixels", &t.pattern_differences);
        ImGui::SetNextItemWidth(150);
        ImGui::SliderFloat("Preview zoom", &t.pattern_zoom, 1, 4, "%.1fx");
        bool stacked = it->w > it->h * 4;
        float available = std::max(1.0f, ImGui::GetContentRegionAvail().x - 12);
        float half = stacked ? available : (available - 18) / 2;
        float scale = std::min(half / it->w, 220.0f / it->h) * t.pattern_zoom;
        half = std::max(half, it->w * scale);
        ImGui::BeginChild("pattern-images", ImVec2(0, 290), ImGuiChildFlags_Border,
                          ImGuiWindowFlags_HorizontalScrollbar);
        auto origin = ImGui::GetCursorScreenPos();
        auto draw = ImGui::GetWindowDrawList();
        optimize_before_textures.renderer = optimize_after_textures.renderer = renderer;
        for (int side = 0; side < 2; side++) {
            ImVec2 a(origin.x + (stacked ? 0 : side * (half + 18)),
                     origin.y + 22 + (stacked ? side * (it->h * scale + 40) : 0));
            ImVec2 b(a.x + it->w * scale, a.y + it->h * scale);
            draw->AddText(ImVec2(a.x, a.y - 22), IM_COL32_WHITE,
                          side ? "Proposed artwork" : "Original / source group");
            draw->AddRectFilled(a, b, IM_COL32(30, 35, 43, 255));
            bool proposed = side && plan && plan->valid;
            auto &cache = side ? optimize_after_textures : optimize_before_textures;
            auto tex = cache.get(proposed ? plan->packing.before : before, slot, pi);
            if (tex)
                draw->AddImage((ImTextureID)(intptr_t)tex, a, b);
            if (!side) {
                float start = repeat ? (float)o.offset : o.use_far_side ? length / 2.0f : 0;
                float span_px = repeat ? (float)o.span : length / 2.0f;
                ImVec2 lo = a, hi = b;
                if (vertical) {
                    lo.y += start * scale;
                    hi.y = lo.y + span_px * scale;
                } else {
                    lo.x += start * scale;
                    hi.x = lo.x + span_px * scale;
                }
                draw->AddRect(lo, hi, selection_color, 0, 0, 2.0f);
            }
            if (proposed && t.pattern_differences) {
                const auto &painted = plan->packing.before.assets->data.images[slot];
                const auto &pal = before.assets->data.palettes[pi];
                auto different = [&](size_t pos) {
                    auto p = it->pix[pos], q = painted.pix[pos];
                    return (p == 0) != (q == 0) || (p && q && pal.rgb555[p] != pal.rgb555[q]);
                };
                for (int y = 0; y < it->h; y++)
                    for (int x = 0; x < it->w; x++) {
                        if (!different((size_t)y * it->w + x))
                            continue;
                        int end = x + 1;
                        while (end < it->w && different((size_t)y * it->w + end))
                            end++;
                        draw->AddRectFilled(ImVec2(a.x + x * scale, a.y + y * scale),
                                            ImVec2(a.x + end * scale, a.y + (y + 1) * scale),
                                            IM_COL32(255, 90, 160, 150));
                        x = end - 1;
                    }
            }
        }
        ImGui::Dummy(
            ImVec2(stacked ? half : half * 2 + 18, (stacked ? 2 : 1) * (40 + it->h * scale)));
        ImGui::EndChild();
        ImGui::EndTable();
    }
    void draw_snapshot(const State &state, TextureCache &cache, ImVec2 origin, float scale,
                       Point camera, ImVec2 clip_a, ImVec2 clip_b, ImU32 tint = IM_COL32_WHITE) {
        auto *draw = ImGui::GetWindowDrawList();
        cache.renderer = renderer;
        draw->PushClipRect(clip_a, clip_b, true);
        for (const auto &item : scene_items(state, camera)) {
            ImVec2 a(origin.x + (float)item.rect.x * scale, origin.y + (float)item.rect.y * scale);
            ImVec2 b(a.x + (float)item.rect.w * scale, a.y + (float)item.rect.h * scale);
            if (b.x <= clip_a.x || b.y <= clip_a.y || a.x >= clip_b.x || a.y >= clip_b.y)
                continue;
            auto texture = cache.get(state, (int)item.image_slot, item.palette);
            if (texture)
                draw->AddImage((ImTextureID)(intptr_t)texture, a, b,
                               ImVec2(item.hflip ? 1.f : 0.f, item.vflip ? 1.f : 0.f),
                               ImVec2(item.hflip ? 0.f : 1.f, item.vflip ? 0.f : 1.f), tint);
        }
        draw->PopClipRect();
    }
    // Mode picker and per-mode settings; returns whether single-view modes show the after state.
    bool compare_controls(CompareView &v, bool side_by_side, const char *before, const char *after) {
        static const char *names[] = {"Side by side", "Wipe", "Toggle", "Blink", "Overlay", "Difference"};
        int first = side_by_side ? 0 : 1, mode = std::max(first, (int)v.mode);
        ImGui::SetNextItemWidth(130);
        if (ImGui::BeginCombo("View", names[mode])) {
            for (int i = first; i < 6; ++i)
                if (ImGui::Selectable(names[i], i == mode)) mode = i;
            ImGui::EndCombo();
        }
        v.mode = (CompareMode)mode;
        ImGui::SameLine();
        std::string label = std::string(before) + " / " + after;
        switch (v.mode) {
        case CompareMode::Wipe:
            ImGui::SetNextItemWidth(200);
            ImGui::SliderFloat(label.c_str(), &v.split, 0, 1, "%.2f");
            break;
        case CompareMode::Toggle:
            if (ImGui::RadioButton(before, !v.after)) v.after = false;
            ImGui::SameLine();
            if (ImGui::RadioButton(after, v.after)) v.after = true;
            break;
        case CompareMode::Blink:
            ImGui::SetNextItemWidth(160);
            ImGui::SliderFloat("Seconds per view", &v.blink, .15f, 2.f, "%.2f");
            break;
        case CompareMode::Overlay:
            label = std::string(after) + " opacity";
            ImGui::SetNextItemWidth(200);
            ImGui::SliderFloat(label.c_str(), &v.opacity, 0, 1, "%.2f");
            break;
        case CompareMode::Difference:
            ImGui::TextDisabled("Green added | Red removed | Magenta recolored");
            break;
        default:
            ImGui::NewLine();
            break;
        }
        if (v.mode == CompareMode::Blink)
            return std::fmod(ImGui::GetTime(), 2.0 * v.blink) >= v.blink;
        return v.mode != CompareMode::Toggle || v.after;
    }
    // Outlines the changed region so isolated pixel changes stay visible at any zoom.
    void outline_changes(const ViewDifference &d, ImVec2 origin, float scale) {
        if (!d.any()) return;
        ImVec2 a(origin.x + d.left * scale - 3, origin.y + d.top * scale - 3);
        ImVec2 b(origin.x + (d.right + 1) * scale + 3, origin.y + (d.bottom + 1) * scale + 3);
        ImGui::GetWindowDrawList()->AddRect(a, b, IM_COL32(255, 220, 64, 255), 0, 0, 2);
    }
    void difference_summary(const ViewDifference &d) {
        if (!d.any()) ImGui::TextDisabled("No pixel differences.");
        else
            ImGui::TextColored(accent, "%llu of %llu pixels differ (%.2f%%) | changes span %d x %d",
                               (unsigned long long)d.changed, (unsigned long long)d.compared,
                               100.0 * d.changed / std::max<uint64_t>(1, d.compared),
                               d.right - d.left + 1, d.bottom - d.top + 1);
    }
    void stage_comparison(Tab &t) {
        if (!t.compare_open)
            return;
        const State *before = nullptr, *after = nullptr;
        if (t.compare_visibility && t.visibility_plan && t.visibility_plan->analyzed) {
            before = &t.visibility_plan->before;
            after = &t.visibility_plan->after;
        } else if (t.compare_pattern && t.pattern_plan && t.pattern_plan->valid) {
            before = &t.pattern_plan->before;
            after = &t.pattern_plan->packing.after;
        } else if (!t.compare_pattern && t.optimize_plan && t.optimize_plan->verified) {
            before = &t.optimize_plan->before;
            after = &t.optimize_plan->after;
        }
        auto display = ImGui::GetIO().DisplaySize;
        ImGui::SetNextWindowSize(
            ImVec2(std::min(900.f, display.x - 40), std::min(680.f, display.y - 80)),
            ImGuiCond_Appearing);
        ImGui::SetNextWindowPos(ImVec2(display.x / 2, display.y / 2), ImGuiCond_Appearing,
                                ImVec2(.5f, .5f));
        if (ImGui::Begin("Stage comparison", &t.compare_open)) {
            if (!before)
                ImGui::TextWrapped("Generate a proposal to compare its stage snapshots.");
            else {
                ImGui::TextWrapped(
                    "400 x 254 background preview. Drag to move the camera; layer parallax and "
                    "draw order follow the document. Runtime actors and effects are excluded.");
                if (std::any_of(before->planes.begin(), before->planes.end(),
                                [](const auto &p) { return !p.bound; }))
                    ImGui::TextDisabled("Some layer positions are estimated. This preview follows "
                                        "your current document layout.");
                if (before->assets != t.document.state().assets ||
                    before->revision != t.document.state().revision)
                    ImGui::TextColored(
                        accent, "Comparing the analyzed snapshot; the document has changed.");
                if (t.compare_visibility) {
                    const auto &o = t.visibility_plan->options;
                    ImGui::Text("Visibility proof range: X %d..%d, Y %d..%d", o.min_x, o.max_x, o.min_y, o.max_y);
                    if (t.compare_camera.x < o.min_x || t.compare_camera.x > o.max_x ||
                        t.compare_camera.y < o.min_y || t.compare_camera.y > o.max_y)
                        ImGui::TextColored(accent, "Outside the analyzed range: removed artwork may be visible here.");
                }
                float camera[2] = {(float)t.compare_camera.x, (float)t.compare_camera.y};
                ImGui::SetNextItemWidth(280);
                if (ImGui::DragFloat2("Camera X / Y", camera, 1, -32768, 32767, "%.0f",
                                      ImGuiSliderFlags_AlwaysClamp))
                    t.compare_camera = {camera[0], camera[1]};
                ImGui::SameLine();
                if (ImGui::Button("Stage start"))
                    t.compare_camera = {(double)before->start_x, (double)before->start_y};
                ImGui::SameLine();
                if (ImGui::Button("Focus proposal")) {
                    bool found = false;
                    Rect bounds{};
                    double scroll = 1;
                    for (const auto &item : scene_items(*before)) {
                        const auto &object = before->objects[item.object_index];
                        bool affected =
                            t.compare_visibility ? std::any_of(t.visibility_plan->images.begin(),
                                t.visibility_plan->images.end(), [&](const auto &i) { return i.trimmed && i.image == object.object.ii; }) : t.compare_pattern
                                ? (t.pattern_plan->options.plane >= 0
                                       ? object.plane == t.pattern_plan->options.plane
                                       : object.object.ii == t.pattern_plan->options.image)
                                : std::any_of(t.optimize_plan->changes.begin(),
                                              t.optimize_plan->changes.end(), [&](const auto &c) {
                                                  return c.source_image == object.object.ii;
                                              });
                        if (!affected)
                            continue;
                        if (!found) {
                            bounds = item.rect;
                            if (object.plane >= 0)
                                scroll = before->planes[object.plane].scroll;
                            found = true;
                        } else {
                            double right = std::max(bounds.x + bounds.w, item.rect.x + item.rect.w),
                                   bottom =
                                       std::max(bounds.y + bounds.h, item.rect.y + item.rect.h);
                            bounds.x = std::min(bounds.x, item.rect.x);
                            bounds.y = std::min(bounds.y, item.rect.y);
                            bounds.w = right - bounds.x;
                            bounds.h = bottom - bounds.y;
                        }
                    }
                    if (found)
                        t.compare_camera = {
                            std::abs(scroll) > .001 ? (bounds.x + bounds.w / 2 - 200) / scroll : 0,
                            bounds.y + bounds.h / 2 - 127};
                }
                bool show_after = compare_controls(t.compare, false, "Original", "Proposed");
                auto size = ImGui::GetContentRegionAvail();
                float scale = std::max(.1f, std::min(size.x / 400, (size.y - 24) / 254));
                auto a = ImGui::GetCursorScreenPos();
                ImVec2 b(a.x + 400 * scale, a.y + 254 * scale);
                ImGui::InvisibleButton("comparison-camera", ImVec2(400 * scale, 254 * scale));
                if (ImGui::IsItemHovered() && ImGui::IsMouseDragging(0)) {
                    auto delta = ImGui::GetIO().MouseDelta;
                    t.compare_camera.x =
                        std::clamp(t.compare_camera.x - delta.x / scale, -32768.0, 32767.0);
                    t.compare_camera.y =
                        std::clamp(t.compare_camera.y - delta.y / scale, -32768.0, 32767.0);
                }
                auto *draw = ImGui::GetWindowDrawList();
                draw->AddRectFilled(a, b, IM_COL32(10, 12, 16, 255));
                if (t.compare.mode == CompareMode::Wipe) {
                    float split = a.x + 400 * scale * t.compare.split;
                    draw_snapshot(*before, compare_before_textures, a, scale, t.compare_camera, a,
                                  ImVec2(split, b.y));
                    draw_snapshot(*after, compare_after_textures, a, scale, t.compare_camera,
                                  ImVec2(split, a.y), b);
                    draw->AddLine(ImVec2(split, a.y), ImVec2(split, b.y), selection_color, 2);
                    ImGui::TextDisabled("Original on left | Proposed on right");
                } else if (t.compare.mode == CompareMode::Overlay) {
                    // Flatten the proposal first so its own layers do not show through each other.
                    Point camera{std::round(t.compare_camera.x), std::round(t.compare_camera.y)};
                    draw_snapshot(*before, compare_before_textures, a, scale, camera, a, b);
                    auto *texture = compare_overlay.get(
                        {(uint64_t)(uintptr_t)after, (uint64_t)(uintptr_t)after->assets.get(),
                         after->revision, (uint64_t)(int64_t)camera.x, (uint64_t)(int64_t)camera.y},
                        [&] {
                            ViewDifference view;
                            static_cast<RgbaView &>(view) = render_camera_view(*after, camera);
                            return view;
                        });
                    if (texture)
                        draw->AddImage((ImTextureID)(intptr_t)texture, a, b, {0, 0}, {1, 1},
                                       IM_COL32(255, 255, 255, (int)std::lround(255 * t.compare.opacity)));
                    ImGui::TextDisabled("Proposed drawn over original at %.0f%% opacity",
                                        100 * t.compare.opacity);
                } else if (t.compare.mode == CompareMode::Difference) {
                    Point camera{std::round(t.compare_camera.x), std::round(t.compare_camera.y)};
                    auto *texture = compare_diff.get(
                        {(uint64_t)(uintptr_t)before, (uint64_t)(uintptr_t)after,
                         (uint64_t)(uintptr_t)before->assets.get(),
                         (uint64_t)(uintptr_t)after->assets.get(), before->revision,
                         after->revision, (uint64_t)(int64_t)camera.x, (uint64_t)(int64_t)camera.y},
                        [&] {
                            return diff_views(render_camera_view(*before, camera),
                                              render_camera_view(*after, camera));
                        });
                    if (texture) draw->AddImage((ImTextureID)(intptr_t)texture, a, b);
                    outline_changes(compare_diff.diff, a, scale);
                    difference_summary(compare_diff.diff);
                } else {
                    draw_snapshot(show_after ? *after : *before,
                                  show_after ? compare_after_textures : compare_before_textures,
                                  a, scale, t.compare_camera, a, b);
                    ImGui::TextDisabled("%s", show_after ? "Proposed" : "Original");
                }
            }
        }
        ImGui::End();
    }
    void savings_map(Tab &t) {
        heading("Savings map",
                "Inspect the regions found by your latest lossless or shared-base scan.");
        ImGui::BeginDisabled(t.optimize_job.valid() || t.pattern_job.valid() || t.pattern_search_job.valid());
        if (ImGui::Button("Scan cuts & palettes"))
            start_optimization(t);
        ImGui::SameLine();
        if (ImGui::Button("Scan shared bases"))
            start_optimization(t, true);
        ImGui::EndDisabled();
        if (t.optimize_job.valid())
            ImGui::TextDisabled("Scan running; the previous map stays visible.");
        if (!t.optimize_plan || !t.optimize_plan->verified) {
            ImGui::TextWrapped("Run a scan to see verified proposals. Colors describe "
                               "opportunities, not additive byte savings.");
            if (t.optimize_plan)
                ImGui::TextWrapped("%s", t.optimize_plan->error.c_str());
            return;
        }
        const auto &plan = *t.optimize_plan;
        if (plan.before.assets != t.document.state().assets ||
            plan.before.revision != t.document.state().revision)
            ImGui::TextColored(accent, "Snapshot map: scan again to include document edits.");
        ImGui::SetNextItemWidth(220);
        ImGui::Combo("Show", &t.heat_kind,
                     "All opportunities\0Trimmed blank space\0Lower BPP\0Shared pieces\0Mirror "
                     "reuse\0Unique details\0");
        ImGui::SameLine();
        if (ImGui::Button("Fit stage"))
            t.heat_fit = true;
        ImGui::TextWrapped(
            "Yellow: blank trim | Blue: lower BPP | Purple: shared | Orange: mirror | Gray: "
            "retained detail. Click a region to inspect its cuts. Wheel zooms; right-drag pans.");
        auto items = scene_items(plan.before);
        if (items.empty())
            return;
        auto origin = ImGui::GetCursorScreenPos();
        auto size = ImGui::GetContentRegionAvail();
        size.y = std::max(260.f, size.y);
        size.x = std::max(1.f, size.x);
        if (t.heat_fit) {
            Rect bounds = items.front().rect;
            double x2 = bounds.x + bounds.w, y2 = bounds.y + bounds.h;
            for (const auto &item : items) {
                bounds.x = std::min(bounds.x, item.rect.x);
                bounds.y = std::min(bounds.y, item.rect.y);
                x2 = std::max(x2, item.rect.x + item.rect.w);
                y2 = std::max(y2, item.rect.y + item.rect.h);
            }
            bounds.w = x2 - bounds.x;
            bounds.h = y2 - bounds.y;
            t.heat_view.fit(bounds, {0, 0, size.x, size.y});
            t.heat_fit = false;
        }
        ImGui::InvisibleButton("savings-canvas", size,
                               ImGuiButtonFlags_MouseButtonLeft |
                                   ImGuiButtonFlags_MouseButtonRight);
        bool hovered = ImGui::IsItemHovered();
        auto &io = ImGui::GetIO();
        if (hovered && io.MouseWheel)
            t.heat_view.zoom_at(t.heat_view.zoom * std::pow(1.15, io.MouseWheel),
                                point(io.MousePos), point(origin));
        if (hovered && ImGui::IsMouseDragging(1)) {
            t.heat_view.pan.x -= io.MouseDelta.x / t.heat_view.zoom;
            t.heat_view.pan.y -= io.MouseDelta.y / t.heat_view.zoom;
        }
        auto draw = ImGui::GetWindowDrawList();
        ImVec2 end(origin.x + size.x, origin.y + size.y);
        draw->AddRectFilled(origin, end, IM_COL32(14, 17, 22, 255));
        auto zero = t.heat_view.to_screen({}, point(origin));
        draw_snapshot(plan.before, compare_before_textures, vec(zero), (float)t.heat_view.zoom, {},
                      origin, end);
        draw->PushClipRect(origin, end, true);
        const OptimizeRegion *hit = nullptr;
        for (const auto &item : items)
            for (const auto &r : t.heat_regions) {
                if (r.image != plan.before.assets->data.images[item.image_slot].idx ||
                    (t.heat_kind && !(r.kinds & (1 << (t.heat_kind - 1)))))
                    continue;
                Rect rect = r.rect;
                if (item.hflip)
                    rect.x = item.rect.w - rect.x - rect.w;
                if (item.vflip)
                    rect.y = item.rect.h - rect.y - rect.h;
                rect.x += item.rect.x;
                rect.y += item.rect.y;
                ImVec2 a = vec(t.heat_view.to_screen({rect.x, rect.y}, point(origin)));
                ImVec2 b =
                    vec(t.heat_view.to_screen({rect.x + rect.w, rect.y + rect.h}, point(origin)));
                int kind = t.heat_kind     ? 1 << (t.heat_kind - 1)
                           : (r.kinds & 1) ? 1
                           : (r.kinds & 4) ? 4
                           : (r.kinds & 8) ? 8
                           : (r.kinds & 2) ? 2
                                           : 16;
                ImU32 color = kind == 1   ? IM_COL32(245, 200, 55, 100)
                              : kind == 2 ? IM_COL32(37, 128, 222, 100)
                              : kind == 4 ? IM_COL32(175, 100, 245, 100)
                              : kind == 8 ? IM_COL32(245, 135, 55, 100)
                                          : IM_COL32(160, 170, 185, 80);
                draw->AddRectFilled(a, b, color);
                draw->AddRect(a, b, color | IM_COL32(0, 0, 0, 255));
                if (hovered && ImGui::IsMouseHoveringRect(a, b))
                    hit = &r;
            }
        draw->PopClipRect();
        if (hit) {
            ImGui::SetTooltip(
                "Image %d | %d -> %d BPP\n%s%s%s%s%s\nClick to inspect the verified proposal.",
                hit->image, hit->before_bpp, hit->after_bpp, hit->kinds & 1 ? "Blank trim " : "",
                hit->kinds & 2 ? "Lower BPP " : "", hit->kinds & 4 ? "Shared " : "",
                hit->kinds & 8 ? "Mirror " : "", hit->kinds & 16 ? "Unique detail" : "");
            if (ImGui::IsMouseClicked(0)) {
                t.optimize_choice = hit->change;
                t.optimize_palette = 0;
                t.optimize_mode = 0;
            }
        }
        if (t.heat_regions.empty())
            draw->AddText(ImVec2(origin.x + 12, origin.y + 12), IM_COL32_WHITE,
                          "No regions found within the scan limits.");
    }
    void start_visibility(Tab &t) {
        t.visibility_progress = std::make_shared<OptimizeProgress>();
        t.visibility_job = std::async(std::launch::async,
                                      [state = t.document.state(), options = t.visibility_options,
                                       progress = t.visibility_progress]() {
                                          return analyze_visibility(state, options, progress.get());
                                      });
        t.visibility_plan.reset();
        t.visibility_confirmed = false;
        t.visibility_choice = -1;
    }
    void visibility(Tab &t) {
        heading("Visibility heatmap",
                "Find pixels outside the camera range or permanently covered.");
        ImGui::TextWrapped(
            "Camera bounds below are suggested from document dimensions, not read from game code. "
            "Set the full gameplay range, including vertical movement and stage effects.");
        bool busy = t.visibility_job.valid();
        auto &o = t.visibility_options;
        ImGui::BeginDisabled(busy);
        int xs[] = {o.min_x, o.max_x}, ys[] = {o.min_y, o.max_y};
        ImGui::SetNextItemWidth(210);
        bool changed = ImGui::InputInt2("Camera X min / max", xs);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(210);
        changed |= ImGui::InputInt2("Camera Y min / max", ys);
        if (changed) {
            o = {xs[0], xs[1], ys[0], ys[1]};
            t.visibility_confirmed = false;
        }
        if (ImGui::Button("Analyze visibility"))
            start_visibility(t);
        ImGui::EndDisabled();
        if (busy) {
            ImGui::SameLine();
            if (ImGui::Button("Cancel visibility scan"))
                t.visibility_progress->cancel = true;
            ImGui::ProgressBar((float)t.visibility_progress->done.load() /
                                   std::max(1, t.visibility_progress->total.load()),
                               ImVec2(-1, 16));
        }
        if (!t.visibility_plan)
            return;
        const auto &plan = *t.visibility_plan;
        if (!plan.error.empty()) {
            ImGui::TextWrapped("%s", plan.error.c_str());
            return;
        }
        bool current = plan.before.assets == t.document.state().assets &&
                       plan.before.revision == t.document.state().revision &&
                       o.min_x == plan.options.min_x && o.max_x == plan.options.max_x &&
                       o.min_y == plan.options.min_y && o.max_y == plan.options.max_y;
        if (!current)
            ImGui::TextColored(accent,
                               "Document or camera range changed. Analyze again before applying.");
        if (!plan.verified)
            ImGui::TextColored(accent, "Review only: bind unresolved game layers before trimming.");
        ImGui::Text("%d images proposed | Estimated video %.1f -> %.1f KiB | No added placements "
                    "or palettes",
                    plan.changed_images, plan.baseline.video_bits / 8192.0,
                    plan.proposed.video_bits / 8192.0);
        ImGui::BeginDisabled(!current || busy || !plan.verified || !plan.changed_images ||
                             t.document.transaction_active());
        ImGui::Checkbox(
            "This is the full gameplay range; artwork has only these static, opaque uses",
            &t.visibility_confirmed);
        ImGui::BeginDisabled(!t.visibility_confirmed);
        if (ImGui::Button("Apply verified visibility trims")) {
            if (t.document.apply_visibility(plan, t.visibility_confirmed, error)) {
                t.visibility_confirmed = false;
                toast("Visibility trims applied. Undo restores the complete artwork.");
            }
        }
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Compare camera views")) {
            t.compare_visibility = true;
            t.compare_pattern = false;
            t.compare_open = true;
            t.compare_camera = t.visibility_camera;
        }
        ImGui::SameLine();
        if (ImGui::Button("Copy visibility report"))
            ImGui::SetClipboardText(visibility_report(plan).c_str());
        ImGui::SetNextItemWidth(160);
        ImGui::Combo(
            "Overlay", &t.visibility_filter,
            "All classifications\0Outside range\0Permanently covered\0Protected / unresolved\0");
        ImGui::SameLine();
        if (ImGui::Button("Fit map"))
            t.visibility_fit = true;
        float cx = (float)t.visibility_camera.x, cy = (float)t.visibility_camera.y;
        ImGui::SetNextItemWidth(220);
        if (ImGui::SliderFloat("Inspect camera X", &cx, (float)plan.options.min_x,
                               (float)plan.options.max_x, "%.1f"))
            t.visibility_camera.x = cx;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(180);
        if (ImGui::SliderFloat("Inspect camera Y", &cy, (float)plan.options.min_y,
                               (float)plan.options.max_y, "%.1f"))
            t.visibility_camera.y = cy;
        ImGui::TextDisabled("Yellow: outside | Purple: covered | Gray: protected | Uncolored: may "
                            "be visible. Click artwork for counts.");
        if (t.visibility_choice >= 0 && t.visibility_choice < (int)plan.images.size()) {
            const auto &i = plan.images[t.visibility_choice];
            ImGui::Text("Image %d: %llu outside, %llu covered, %llu retained/protected%s", i.image,
                        (unsigned long long)i.outside, (unsigned long long)i.covered,
                        (unsigned long long)i.retained, i.trimmed ? " | trim proposed" : "");
        }
        auto origin = ImGui::GetCursorScreenPos();
        ImVec2 size(std::max(100.f, ImGui::GetContentRegionAvail().x),
                    std::clamp(ImGui::GetContentRegionAvail().y - 35, 180.f, 340.f));
        ImGui::InvisibleButton("visibility-map", size,
                               ImGuiButtonFlags_MouseButtonLeft |
                                   ImGuiButtonFlags_MouseButtonRight);
        bool hovered = ImGui::IsItemHovered();
        auto items = scene_items(plan.before, t.visibility_camera);
        if (t.visibility_size.x != size.x || t.visibility_size.y != size.y) {
            t.visibility_size = point(size);
            t.visibility_fit = true;
        }
        if (t.visibility_fit) {
            Rect bounds{0, 0, 400, 254};
            for (const auto &item : items) {
                double right = std::max(bounds.x + bounds.w, item.rect.x + item.rect.w);
                double bottom = std::max(bounds.y + bounds.h, item.rect.y + item.rect.h);
                bounds.x = std::min(bounds.x, item.rect.x);
                bounds.y = std::min(bounds.y, item.rect.y);
                bounds.w = right - bounds.x;
                bounds.h = bottom - bounds.y;
            }
            t.visibility_view.fit(bounds, {0, 0, size.x, size.y});
            t.visibility_fit = false;
        }
        auto &io = ImGui::GetIO();
        if (hovered && io.MouseWheel)
            t.visibility_view.zoom_at(t.visibility_view.zoom * std::pow(1.15, io.MouseWheel),
                                      point(io.MousePos), point(origin));
        if (hovered && ImGui::IsMouseDragging(1)) {
            t.visibility_view.pan.x -= io.MouseDelta.x / t.visibility_view.zoom;
            t.visibility_view.pan.y -= io.MouseDelta.y / t.visibility_view.zoom;
        }
        auto *draw = ImGui::GetWindowDrawList();
        ImVec2 end(origin.x + size.x, origin.y + size.y);
        draw->AddRectFilled(origin, end, IM_COL32(14, 17, 22, 255));
        auto zero = t.visibility_view.to_screen({}, point(origin));
        draw_snapshot(plan.before, visibility_before_textures, vec(zero),
                      (float)t.visibility_view.zoom, t.visibility_camera, origin, end);
        draw->PushClipRect(origin, end, true);
        visibility_textures.renderer = renderer;
        visibility_textures.palette_alpha = true;
        int hit = -1;
        bool classified_hit = false;
        for (const auto &item : items) {
            auto a = vec(t.visibility_view.to_screen({item.rect.x, item.rect.y}, point(origin)));
            auto b = vec(t.visibility_view.to_screen(
                {item.rect.x + item.rect.w, item.rect.y + item.rect.h}, point(origin)));
            if (auto tex = visibility_textures.get(t.visibility_masks, (int)item.image_slot,
                                                   t.visibility_filter))
                draw->AddImage((ImTextureID)(intptr_t)tex, a, b,
                               ImVec2(item.hflip ? 1.f : 0.f, item.vflip ? 1.f : 0.f),
                               ImVec2(item.hflip ? 0.f : 1.f, item.vflip ? 0.f : 1.f));
            if (hovered && ImGui::IsMouseHoveringRect(a, b)) {
                int x = (int)((io.MousePos.x - a.x) / t.visibility_view.zoom);
                int y = (int)((io.MousePos.y - a.y) / t.visibility_view.zoom);
                const auto &im = plan.before.assets->data.images[item.image_slot];
                if (item.hflip)
                    x = im.w - 1 - x;
                if (item.vflip)
                    y = im.h - 1 - y;
                if (x >= 0 && y >= 0 && x < im.w && y < im.h) {
                    auto kind = plan.images[item.image_slot].pixels[(size_t)y * im.w + x];
                    bool classified =
                        kind >= 2 && (!t.visibility_filter || kind == t.visibility_filter + 1);
                    if (classified || !classified_hit) {
                        hit = (int)item.image_slot;
                        classified_hit = classified;
                    }
                }
            }
        }
        if (hit >= 0 && ImGui::IsMouseClicked(0))
            t.visibility_choice = hit;
        draw->AddRect(vec(zero), vec(t.visibility_view.to_screen({400, 254}, point(origin))),
                      IM_COL32(240, 215, 125, 255));
        draw->PopClipRect();
        if (ImGui::CollapsingHeader("Proof limits and skipped artwork"))
            for (const auto &note : plan.notes)
                ImGui::TextWrapped("%s", note.c_str());
    }
    void start_animation_analysis(Tab &t) {
        if (t.animation_analysis_job.valid())
            return;
        t.animation = load_animation_preview(t.document, t.game_root);
        t.animation_root = t.game_root;
        t.animation_analysis.reset();
        t.animation_analysis_root = t.game_root;
        t.animation_alternative = t.animation_analysis_step = 0;
        t.animation_analysis_time = 0;
        auto progress = std::make_shared<OptimizeProgress>();
        t.animation_analysis_progress = progress;
        t.animation_analysis_job =
            std::async(std::launch::async, [source = t.animation, progress]() {
                return analyze_animation(source, progress.get());
            });
    }
    void start_img_analysis(Tab &t) {
        if (t.animation_analysis_job.valid() || !t.animation_library) return;
        std::vector<std::string> names;
        for (size_t i = 0; i < t.animation_library->images.size(); i++)
            if (t.animation_library_selected[i]) names.push_back(t.animation_library->images[i].label);
        if (names.empty()) return;
        t.animation_analysis.reset();
        t.animation_analysis_root.clear();
        t.animation_alternative = t.animation_analysis_step = 0;
        t.animation_analysis_time = 0;
        auto progress = std::make_shared<OptimizeProgress>();
        t.animation_analysis_progress = progress;
        t.animation_analysis_job = std::async(std::launch::async,
            [path = t.animation_library->path, names, ticks = t.animation_library_ticks, progress]() {
                auto source = load_animation_selection(path, names, ticks);
                if (!source.ready()) {
                    AnimationAnalysis failed; failed.error = source.notice; return failed;
                }
                return analyze_animation(source, progress.get());
            });
    }
    void animation_library_picker(Tab &t) {
        ImGui::SetNextWindowSize({780, 520}, ImGuiCond_Appearing);
        t.animation_library_open = ImGui::BeginPopupModal("Choose IMG frames", nullptr, ImGuiWindowFlags_NoResize);
        if (!t.animation_library_open) return;
        if (!t.animation_library) { ImGui::CloseCurrentPopup(); ImGui::EndPopup(); return; }
        const auto &library = *t.animation_library;
        ImGui::TextWrapped("%s", library.path.c_str());
        ImGui::TextWrapped("Choose related frames to compare. Playback uses directory order and the "
                           "duration below; in-game sequence and driver behavior are unverified.");
        ImGui::SetNextItemWidth(260);
        ImGui::InputTextWithHint("##img-frame-filter", "Filter labels (e.g. TREEANI)",
                                 t.animation_library_filter, sizeof t.animation_library_filter);
        std::string filter = t.animation_library_filter;
        for (auto &c : filter) if (c >= 'a' && c <= 'z') c -= 32;
        std::vector<int> matches;
        size_t selected = std::count(t.animation_library_selected.begin(),
                                     t.animation_library_selected.end(), uint8_t(1));
        size_t additional = 0;
        for (size_t i = 0; i < library.images.size(); i++) {
            if (library.images[i].label.find(filter) == std::string::npos) continue;
            matches.push_back((int)i);
            if (!t.animation_library_selected[i] && library.images[i].problem.empty()) additional++;
        }
        ImGui::SameLine(); ImGui::BeginDisabled(selected + additional > 128 || !additional);
        if (ImGui::Button("Select matches")) {
            for (int i : matches) if (library.images[i].problem.empty()) t.animation_library_selected[i] = 1;
            selected += additional;
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && selected + additional > 128)
            ImGui::SetTooltip("Narrow the filter first: the limit is 128 selected frames.");
        ImGui::SameLine();
        if (ImGui::Button("Clear selection")) {
            std::fill(t.animation_library_selected.begin(), t.animation_library_selected.end(), 0);
            selected = 0;
        }
        ImGui::Text("%d matching records / %d selected (maximum 128)", (int)matches.size(), (int)selected);
        if (ImGui::BeginTable("img-library-frames", 5,
            ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH, {0, 260})) {
            ImGui::TableSetupColumn("Use", ImGuiTableColumnFlags_WidthFixed, 36);
            ImGui::TableSetupColumn("Frame", ImGuiTableColumnFlags_WidthStretch, 2);
            ImGui::TableSetupColumn("Size"); ImGui::TableSetupColumn("Palette");
            ImGui::TableSetupColumn("Anchor / availability", ImGuiTableColumnFlags_WidthStretch, 3);
            ImGui::TableSetupScrollFreeze(0, 1); ImGui::TableHeadersRow();
            ImGuiListClipper clipper; clipper.Begin((int)matches.size());
            while (clipper.Step()) for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++) {
                int i = matches[row]; const auto &entry = library.images[i];
                bool value = t.animation_library_selected[i] != 0;
                ImGui::PushID(i); ImGui::TableNextRow(); ImGui::TableNextColumn();
                ImGui::BeginDisabled(!entry.problem.empty() || (!value && selected >= 128));
                if (ImGui::Checkbox("##use-frame", &value)) {
                    t.animation_library_selected[i] = value;
                    if (value) selected++; else selected--;
                }
                ImGui::EndDisabled(); ImGui::TableNextColumn();
                ImGui::TextUnformatted(entry.label.c_str()); ImGui::TableNextColumn();
                ImGui::Text("%d x %d", entry.width, entry.height); ImGui::TableNextColumn();
                ImGui::Text("%d", entry.palette); ImGui::TableNextColumn();
                if (entry.problem.empty()) ImGui::Text("%d, %d", entry.anchor_x, entry.anchor_y);
                else {
                    ImGui::TextUnformatted(entry.problem.c_str());
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", entry.problem.c_str());
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::SetNextItemWidth(210);
        ImGui::SliderInt("Preview ticks / frame (60 ticks/sec)", &t.animation_library_ticks, 1, 60);
        ImGui::BeginDisabled(selected == 0 || t.animation_analysis_job.valid());
        if (ImGui::Button("Analyze selected frames")) {
            start_img_analysis(t); ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled(); ImGui::SameLine();
        if (ImGui::Button("Close")) ImGui::CloseCurrentPopup();
        animation_library_close_point = item_center();
        ImGui::EndPopup();
    }
    void animated_art(Tab &t) {
        heading("Animated art", "Read-only analysis: runtime Forest animation or selected frames from an IMG library.");
        bool busy = t.animation_analysis_job.valid();
        ImGui::BeginDisabled(busy);
        if (ImGui::Button("Analyze Forest sources"))
            start_animation_analysis(t);
        ImGui::SameLine();
        if (ImGui::Button("Choose IMG frames...")) {
            char path[1024] = {};
            if (t.animation_library) std::snprintf(path, sizeof path, "%s", t.animation_library->path.c_str());
            else if (*t.game_root) std::snprintf(path, sizeof path, "%s/data/MKBGANI.IMG", t.game_root);
            if (file_dialog_open("Choose IMG library", "Midway image libraries\0*.IMG;*.img\0All files\0*.*\0", path, sizeof path)) {
                auto library = inspect_animation_library(path);
                if (!library.error.empty()) error = library.error;
                else {
                    t.animation_library = std::make_unique<AnimationLibrary>(std::move(library));
                    t.animation_library_selected.assign(t.animation_library->images.size(), 0);
                    t.animation_library_filter[0] = 0;
                    ImGui::OpenPopup("Choose IMG frames");
                }
            }
        }
        if (t.animation_library) {
            ImGui::SameLine();
            if (ImGui::Button("Edit selection")) ImGui::OpenPopup("Choose IMG frames");
            animation_library_edit_point = item_center();
        }
        ImGui::EndDisabled();
        animation_library_picker(t);
        if (t.animation_analysis && t.animation_analysis->error.empty()) {
            ImGui::SameLine();
            if (ImGui::Button("Copy analysis report"))
                ImGui::SetClipboardText(animation_analysis_report(*t.animation_analysis).c_str());
        }
        if (busy) {
            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
                t.animation_analysis_progress->cancel = true;
            auto &p = *t.animation_analysis_progress;
            ImGui::TextDisabled("Analysis work: %d / %d", p.done.load(), p.total.load());
        }
        if (!t.animation.ready() && !t.animation_analysis && !busy)
            ImGui::TextWrapped("%s", t.animation.notice.c_str());
        if (!t.animation_analysis)
            return;
        const auto &a = *t.animation_analysis;
        if (!a.error.empty()) {
            ImGui::TextWrapped("%s", a.error.c_str());
            return;
        }
        if (!a.source.manual_sequence && t.animation_analysis_root != t.game_root)
            ImGui::TextColored(accent, "Checkout changed. Analyze again to refresh this snapshot.");
        if (a.source.manual_sequence)
            ImGui::TextColored(accent, "Manual IMG comparison: selection order and preview timing; game behavior unverified.");
        bool saves_video = std::any_of(
            a.alternatives.begin(), a.alternatives.end(),
            [&](const AnimationAlternative &p) { return p.video_bits < a.baseline_bits; });
        if (!saves_video)
            ImGui::TextColored(accent, "No video savings found by these searches.");
        ImGui::Text("%d frame records / %d sequence steps / %d actors. Baseline model: %llu bytes.",
                    (int)a.source.frames.size(), (int)a.source.sequence.size(),
                    (int)a.source.anchors.size(), (unsigned long long)(a.baseline_bits / 8));
        if (ImGui::BeginTable("animation-alternatives", 4,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
            ImGui::TableSetupColumn("Representation", ImGuiTableColumnFlags_WidthStretch, 3);
            ImGui::TableSetupColumn("Video bytes");
            ImGui::TableSetupColumn("Saved bytes");
            ImGui::TableSetupColumn("Pieces / actor");
            ImGui::TableHeadersRow();
            for (size_t i = 0; i < a.alternatives.size(); i++) {
                const auto &p = a.alternatives[i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (ImGui::Selectable(p.name.c_str(), t.animation_alternative == (int)i,
                                      ImGuiSelectableFlags_SpanAllColumns))
                    t.animation_alternative = (int)i;
                ImGui::TableNextColumn();
                ImGui::Text("%llu", (unsigned long long)(p.video_bits / 8));
                ImGui::TableNextColumn();
                ImGui::Text("%lld",
                            (long long)((int64_t)a.baseline_bits - (int64_t)p.video_bits) / 8);
                ImGui::TableNextColumn();
                ImGui::Text("%d", p.max_pieces);
            }
            ImGui::EndTable();
        }
        const auto &p = a.alternatives[t.animation_alternative];
        ImGui::TextWrapped(
            "%s. %d reused references; %llu palette bytes; %llu assumed recipe bytes.",
            p.verified ? "Every frame pixel verified" : "Unverified", p.reused_pieces,
            (unsigned long long)p.palette_bytes, (unsigned long long)p.recipe_bytes);
        if (p.search_candidates || p.search_limited || p.horizontal_bands)
            ImGui::TextDisabled("%d candidate %s checked%s.", p.search_candidates,
                                p.horizontal_bands ? "band splits" : "groups",
                                p.search_limited ? " (search limit reached)" : "");
        if (!p.shared_groups.empty() && ImGui::CollapsingHeader("Shared frame groups")) {
            for (const auto &group : p.shared_groups) {
                std::string names;
                for (auto frame : group) {
                    if (!names.empty()) names += ", ";
                    names += a.source.frames[frame].label;
                }
                ImGui::TextWrapped("%s", names.c_str());
            }
        }
        if (ImGui::Button(t.animation_analysis_play ? "Pause comparison" : "Play comparison"))
            t.animation_analysis_play = !t.animation_analysis_play;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(220);
        if (ImGui::SliderInt("Sequence step", &t.animation_analysis_step, 0,
                             (int)a.source.sequence.size() - 1)) {
            t.animation_analysis_play = false;
            t.animation_analysis_time =
                t.animation_analysis_step * a.source.frame_ticks / 60.0 + .000001;
        }
        if (t.animation_analysis_play) {
            t.animation_analysis_time += ImGui::GetIO().DeltaTime;
            t.animation_analysis_step = (int)a.source.frame_at(t.animation_analysis_time);
        }
        int fi = a.source.sequence[t.animation_analysis_step];
        ImGui::SameLine();
        ImGui::TextDisabled("%s", a.source.frames[fi].label.c_str());
        ImGui::SameLine();
        ImGui::Checkbox("Piece outlines", &t.animation_piece_outlines);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Purple: shared artwork. Blue: frame detail.");
        const auto &f = a.source.frames[fi];
        double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        for (const auto &frame : a.source.frames) {
            const auto &image = a.source.artwork.assets->data.images[frame.image];
            x0 = std::min(x0, -(double)frame.anchor_x);
            y0 = std::min(y0, -(double)frame.anchor_y);
            x1 = std::max(x1, (double)image.w - frame.anchor_x);
            y1 = std::max(y1, (double)image.h - frame.anchor_y);
        }
        float width = std::max(100.0f, (ImGui::GetContentRegionAvail().x - 12) / 2);
        float height = std::max(96.0f, std::min(320.0f, ImGui::GetContentRegionAvail().y - 32));
        auto draw = [&](bool after) {
            ImGui::BeginChild(after ? "animation-after" : "animation-before", {width, height},
                              true);
            ImGui::TextUnformatted(after ? "Reconstructed animation" : "Original animation");
            auto origin = ImGui::GetCursorScreenPos();
            auto available = ImGui::GetContentRegionAvail();
            auto list = ImGui::GetWindowDrawList();
            list->AddRectFilled(origin, {origin.x + available.x, origin.y + available.y},
                                IM_COL32(24, 28, 34, 255));
            double zoom = std::min(available.x / (x1 - x0 + 16), available.y / (y1 - y0 + 16));
            Point anchor{origin.x + (available.x - (x1 + x0) * zoom) / 2,
                         origin.y + (available.y - (y1 + y0) * zoom) / 2};
            auto &cache = after ? animation_analysis_after : animation_analysis_before;
            cache.renderer = renderer;
            auto image = [&](const State &state, int slot, int pal, int x, int y, bool fx,
                             bool fy) {
                const auto &img = state.assets->data.images[slot];
                auto tex = cache.get(state, slot, pal);
                if (tex)
                    list->AddImage(
                        (ImTextureID)(intptr_t)tex, vec({anchor.x + x * zoom, anchor.y + y * zoom}),
                        vec({anchor.x + (x + img.w) * zoom, anchor.y + (y + img.h) * zoom}),
                        {(float)fx, (float)fy}, {(float)!fx, (float)!fy});
            };
            if (after)
                for (const auto &r : p.frames[fi])
                    image(p.artwork, r.image, r.palette, r.x, r.y, r.flip_x, r.flip_y);
            else
                image(a.source.artwork, f.image, f.palette, -f.anchor_x, -f.anchor_y, false, false);
            if (after && t.animation_piece_outlines) {
                for (const auto &piece : p.frames[fi]) {
                    const auto &img = p.artwork.assets->data.images[piece.image];
                    list->AddRect(vec({anchor.x + piece.x * zoom, anchor.y + piece.y * zoom}),
                        vec({anchor.x + (piece.x + img.w) * zoom,
                             anchor.y + (piece.y + img.h) * zoom}),
                        piece.shared_base ? IM_COL32(181, 119, 255, 255) : selection_color);
                }
            }
            list->AddLine(vec({anchor.x - 4, anchor.y}), vec({anchor.x + 4, anchor.y}),
                          selection_color);
            list->AddLine(vec({anchor.x, anchor.y - 4}), vec({anchor.x, anchor.y + 4}),
                          selection_color);
            ImGui::Dummy(available);
            ImGui::EndChild();
        };
        draw(false);
        ImGui::SameLine();
        draw(true);
        if (ImGui::CollapsingHeader("Estimate details and runtime integration")) {
            ImGui::TextWrapped("Source: %s", a.source.source.c_str());
            ImGui::TextWrapped("%s", a.source.notice.c_str());
            ImGui::TextWrapped(
                "Video figures use the background packing model, not measured animation ROM. "
                "Alternatives are separate, not cumulative. The blue cross marks the preserved "
                "actor anchor. Playback omits random idle pauses. Proposals need a reviewed runtime "
                "adapter and packed-art / in-game validation before export.");
            if (p.palette_remapped) ImGui::TextWrapped(
                "Palette remapping needs review of all consumers and alternate/cycling palettes.");
        }
    }
    void start_art_audit(Tab &t) {
        t.audit_progress = std::make_shared<OptimizeProgress>();
        auto doc = t.document;
        t.audit_job =
            std::async(std::launch::async, [doc = std::move(doc), root = std::string(t.game_root),
                                            progress = t.audit_progress]() {
                return audit_art(doc, root, progress.get());
            });
        t.art_audit.reset();
        t.audit_choice = -1;
    }
    void unused_art(Tab &t) {
        heading("Unused-art audit", "Trace placements, metadata and game reference evidence.");
        ImGui::TextWrapped("Unplaced artwork can still be used by animation or game code. "
                           "This audit gathers evidence for review; it does not delete assets or renumber palettes.");
        bool busy = t.audit_job.valid();
        ImGui::BeginDisabled(busy);
        ImGui::SetNextItemWidth(std::max(150.f, ImGui::GetContentRegionAvail().x - 155));
        ImGui::InputTextWithHint("##audit-root", "Game checkout folder (optional)", t.game_root,
                                 sizeof t.game_root);
        ImGui::SameLine();
        if (ImGui::Button("Choose checkout"))
            folder_dialog_open("Choose game checkout for reference audit", t.game_root, sizeof t.game_root);
        if (ImGui::Button("Scan references"))
            start_art_audit(t);
        ImGui::EndDisabled();
        if (busy) {
            ImGui::SameLine();
            if (ImGui::Button("Cancel audit")) t.audit_progress->cancel = true;
            ImGui::ProgressBar((float)t.audit_progress->done.load() /
                              std::max(1, t.audit_progress->total.load()), ImVec2(-1, 16));
        }
        if (!t.art_audit) return;
        const auto &audit = *t.art_audit;
        bool stale = t.document.state().assets != audit.before.assets ||
                     t.document.state().revision != audit.before.revision ||
                     fs::u8path(t.game_root).lexically_normal() != fs::u8path(audit.root).lexically_normal();
        if (stale) ImGui::TextColored(accent, "Snapshot changed. Scan again for current evidence.");
        if (!audit.error.empty()) ImGui::TextWrapped("Audit incomplete: %s", audit.error.c_str());
        ImGui::Text("%d unplaced images | %d palettes without placements | %d source files scanned",
                    audit.unplaced_images, audit.unplaced_palettes, audit.source_files);
        ImGui::TextDisabled("Unplaced video estimate: %.1f KiB upper bound, not verified recoverable space",
                            audit.unplaced_video_bytes / 1024.0);
        ImGui::Checkbox("Only assets without placements", &t.audit_unplaced_only);
        ImGui::SameLine();
        if (ImGui::Button("Copy report")) ImGui::SetClipboardText(art_audit_report(audit).c_str());
        ImGui::SameLine();
        if (ImGui::Button("Save report")) {
            char path[2048] = {};
            std::snprintf(path, sizeof path, "%s-art-audit.txt", audit.before.name.c_str());
            if (file_dialog_save_ext("Save unused-art audit", "Text report\0*.txt\0All files\0*.*\0",
                                     "txt", path, sizeof path)) {
                std::ofstream out(fs::u8path(path), std::ios::binary);
                out << art_audit_report(audit);
                out.close();
                if (!out) error = "Could not save the art audit report.";
            }
        }
        if (ImGui::BeginTable("audit-entries", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable, ImVec2(0, 230))) {
            ImGui::TableSetupColumn("Asset", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Evidence", ImGuiTableColumnFlags_WidthFixed, 150);
            ImGui::TableSetupColumn("Placements", ImGuiTableColumnFlags_WidthFixed, 80);
            ImGui::TableSetupColumn("Estimate (B)", ImGuiTableColumnFlags_WidthFixed, 95);
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableHeadersRow();
            int shown = 0;
            for (size_t i = 0; i < audit.entries.size(); i++) {
                const auto &entry = audit.entries[i];
                if (t.audit_unplaced_only && entry.placements) continue;
                ++shown;
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                std::string label = (entry.palette ? "Palette " : "Image ") +
                    std::to_string(entry.id) + "  " + entry.label + "###audit" + std::to_string(i);
                if (ImGui::Selectable(label.c_str(), t.audit_choice == (int)i,
                                       ImGuiSelectableFlags_SpanAllColumns)) t.audit_choice = (int)i;
                ImGui::TableSetColumnIndex(1); ImGui::TextUnformatted(entry.status.c_str());
                ImGui::TableSetColumnIndex(2); ImGui::Text("%d", entry.placements);
                ImGui::TableSetColumnIndex(3); ImGui::Text("%llu", (unsigned long long)entry.estimated_bytes);
            }
            if (!shown) {
                ImGui::TableNextRow(); ImGui::TableSetColumnIndex(0);
                ImGui::TextDisabled("Every asset has a placement. Uncheck the filter to inspect references.");
            }
            ImGui::EndTable();
        }
        if (t.audit_choice >= 0 && t.audit_choice < (int)audit.entries.size()) {
            const auto &entry = audit.entries[t.audit_choice];
            ImGui::Text("%s %d: %s", entry.palette ? "Palette" : "Image", entry.id, entry.label.c_str());
            for (const auto &reference : entry.evidence) ImGui::TextWrapped("%s", reference.c_str());
            if (!entry.palette) {
                ImGui::BeginDisabled(stale);
                if (ImGui::Button("View artwork in Assets")) {
                    for (size_t i = 0; i < t.document.state().assets->data.images.size(); i++)
                        if (t.document.state().assets->data.images[i].idx == entry.id) {
                            cancel_gesture(); t.asset = (int)i; page = 1; break;
                        }
                }
                ImGui::EndDisabled();
            }
        }
        if (ImGui::CollapsingHeader("Coverage and interpretation", ImGuiTreeNodeFlags_DefaultOpen))
            for (const auto &note : audit.notes) ImGui::TextWrapped("%s", note.c_str());
    }
    void start_receipt(Tab &t, const std::string &root, bool successful = false, bool baseline = false) {
        t.receipt_to_baseline = baseline;
        if (baseline) t.receipt_after.reset();
        t.receipt_job = std::async(std::launch::async, [root, successful]() {
            return capture_rom_receipt(root, successful);
        });
    }
    void rom_receipts(Tab &t) {
        heading("ROM receipts", "Compare measured packed video data between builds.");
        ImGui::TextWrapped("Capture reads the generated IRWs and verifies every byte against all "
                           "twelve video chips. It also compares decoded MK7 background artwork. "
                           "Save a baseline before editing, then capture again "
                           "after building the optimized stage.");
        bool busy = t.receipt_job.valid() || game_build_running();
        ImGui::BeginDisabled(busy);
        ImGui::SetNextItemWidth(std::max(150.f, ImGui::GetContentRegionAvail().x - 155));
        ImGui::InputTextWithHint("##receipt-root", "Game checkout folder", t.game_root,
                                 sizeof t.game_root);
        ImGui::SameLine();
        if (ImGui::Button("Choose checkout"))
            folder_dialog_open("Choose built game checkout", t.game_root, sizeof t.game_root);
        ImGui::BeginDisabled(!t.game_root[0]);
        if (ImGui::Button("Capture current build"))
            start_receipt(t, t.game_root);
        ImGui::EndDisabled();
        ImGui::SameLine();
        auto load = [&](std::unique_ptr<RomReceipt> &target) {
            char path[2048] = {};
            if (file_dialog_open("Load ROM receipt", "ROM receipt\0*.romreceipt\0All files\0*.*\0",
                                 path, sizeof path)) {
                auto receipt = load_rom_receipt(path);
                if (receipt.valid)
                    target = std::make_unique<RomReceipt>(std::move(receipt));
                else
                    error = receipt.error;
            }
        };
        auto save = [&](const RomReceipt &receipt) {
            char path[2048] = "build.romreceipt";
            if (file_dialog_save_ext("Save ROM receipt", "ROM receipt\0*.romreceipt\0",
                                     "romreceipt", path, sizeof path))
                save_rom_receipt(receipt, path, error);
        };
        if (ImGui::Button("Load baseline"))
            load(t.receipt_before);
        ImGui::SameLine();
        if (ImGui::Button("Load comparison"))
            load(t.receipt_after);
        ImGui::EndDisabled();
        if (t.receipt_job.valid())
            ImGui::TextColored(accent, "Checking ROM bytes and decoding background artwork...");
        if (t.receipt_before && t.receipt_before->valid && t.receipt_after && t.receipt_after->valid) {
            const auto artwork = compare_packed_artwork(t.receipt_before->artwork,
                                                        t.receipt_after->artwork);
            if (artwork.available && artwork.regressions)
                ImGui::TextColored(ImVec4(1.f, .4f, .35f, 1.f),
                                   "Artwork regression: unchanged source renders differently.");
            else if (artwork.available)
                ImGui::TextWrapped("%zu unedited image(s) match; %zu stage(s) need visual review.",
                                   artwork.unchanged_images, artwork.review_stages);
            else
                ImGui::TextWrapped("Static artwork not compared. Capture new receipts with "
                                   "background source files and build tables present.");
        }
        if (t.receipt_after && !t.receipt_after->valid)
            ImGui::TextWrapped("Capture refused: %s", t.receipt_after->error.c_str());
        if (t.receipt_after && t.receipt_after->valid) {
            const auto &receipt = *t.receipt_after;
            ImGui::TextColored(accent, "Chip-byte verification passed | %zu packed payloads",
                               receipt.payloads.size());
            ImGui::TextWrapped("Captured: %s | %s", receipt.captured.c_str(), receipt.root.c_str());
            if (receipt.artwork.valid)
                ImGui::Text("Static artwork captured: %zu stages", receipt.artwork.stages.size());
            else
                ImGui::TextWrapped("Static artwork unavailable: %s", receipt.artwork.error.c_str());
            ImGui::TextDisabled(
                "%s", receipt.after_successful_build
                          ? "Captured after a successful build launched by bddtool."
                          : "Existing build capture; source freshness has not been established.");
            if (ImGui::Button("Use current as baseline"))
                t.receipt_before = std::make_unique<RomReceipt>(receipt);
            ImGui::SameLine();
            if (ImGui::Button("Save current receipt"))
                save(receipt);
            for (int bank = 0; bank < 2; bank++) {
                const auto &b = receipt.banks[bank];
                ImGui::Text("Bank %d: %llu used | %llu physical gap bytes", bank,
                            (unsigned long long)b.used, (unsigned long long)b.free);
                if (receipt.slots_checked) {
                    ImGui::TextWrapped("%llu unused bytes inside reserved slots | %llu outside "
                                       "reservations | largest unreserved gap %llu bytes",
                                       (unsigned long long)b.reserved_free,
                                       (unsigned long long)b.unreserved_free,
                                       (unsigned long long)b.largest_unreserved_gap);
                } else
                    ImGui::TextDisabled(
                        "Slot reservations unknown; largest physical gap %llu bytes",
                        (unsigned long long)b.largest_gap);
            }
            if (receipt.slots_checked && !smoke_dir.empty())
                ImGui::SetNextItemOpen(true, ImGuiCond_Once);
            if (receipt.slots_checked && ImGui::CollapsingHeader("Declared ROM slots")) {
                t.rom_slot_filter.Draw("Filter assets", 240);
                ImGui::SameLine();
                ImGui::TextDisabled("%zu reservations | slot limits checked (?)", receipt.slots.size());
                if (ImGui::IsItemHovered()) {
                    ImGui::BeginTooltip();
                    ImGui::PushTextWrapPos(450);
                    ImGui::TextUnformatted("Empty reservations are included in the budget. Slot "
                                           "capacity can overlap another reservation; it does not "
                                           "guarantee room for an asset to grow.");
                    ImGui::PopTextWrapPos();
                    ImGui::EndTooltip();
                }
                if (ImGui::BeginTable("rom-slots", 3,
                                      ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
                                          ImGuiTableFlags_ScrollY,
                                      ImVec2(0, 190))) {
                    ImGui::TableSetupColumn("Asset");
                    ImGui::TableSetupColumn("Packed bytes");
                    ImGui::TableSetupColumn("Slot capacity");
                    ImGui::TableSetupScrollFreeze(0, 1);
                    ImGui::TableHeadersRow();
                    for (const auto &slot : receipt.slots) {
                        if (!t.rom_slot_filter.PassFilter(slot.name.c_str()))
                            continue;
                        auto payload =
                            std::find_if(receipt.payloads.begin(), receipt.payloads.end(),
                                         [&](const RomPayload &p) { return p.name == slot.name; });
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(slot.name.c_str());
                        ImGui::TableNextColumn();
                        if (payload == receipt.payloads.end())
                            ImGui::TextDisabled("Not packed");
                        else
                            ImGui::Text("%llu", (unsigned long long)payload->bytes);
                        ImGui::TableNextColumn();
                        ImGui::Text("%llu", (unsigned long long)(slot.end - slot.start));
                    }
                    ImGui::EndTable();
                }
            }
        }
        if (t.receipt_before && t.receipt_before->valid) {
            ImGui::TextWrapped("Baseline: %s @ %s", t.receipt_before->root.c_str(),
                               t.receipt_before->captured.c_str());
            if (ImGui::Button("Save baseline receipt"))
                save(*t.receipt_before);
            if (t.receipt_after && t.receipt_after->valid) {
                auto report = compare_rom_receipts(*t.receipt_before, *t.receipt_after);
                if (ImGui::Button("Copy ROM comparison"))
                    ImGui::SetClipboardText(report.c_str());
                ImGui::BeginChild("rom-comparison", ImVec2(0, 230), ImGuiChildFlags_Border);
                ImGui::TextWrapped("%s", report.c_str());
                ImGui::EndChild();
            }
        }
        ImGui::TextWrapped(
            "These are whole-build video measurements. Reserved slots can limit use of physical "
            "gaps. Static artwork checks exclude IMG animations. Source freshness, edited-stage "
            "appearance, program-ROM tables/palettes and runtime "
            "object/DMA usage need separate checks. Save receipts to keep them between sessions.");
        auto authoring = optimization_budget(t.document.state());
        ImGui::Text("Current document estimates: tables %llu B | palettes %llu B | %d placements",
                    (unsigned long long)authoring.table_bytes,
                    (unsigned long long)authoring.palette_bytes, authoring.objects);
    }
    #include "studio_help_share.inc"
    #include "studio_checks.inc"
    void checks(Tab &t) {
        heading("Build & Check", "Review your layout, apply it to the game, and follow the build.");
        if (!t.document.notice().empty())
            ImGui::TextWrapped("%s", t.document.notice().c_str());
        ImGui::TextWrapped("Static authoring checks. In-game appearance and generated ROMs require separate validation.");
        ImGui::Spacing();
        authoring_checks(t);
        ImGui::Spacing();
        game_integration(t);
        ImGui::SeparatorText("Runtime animation preview");
        if (t.animation_root != t.game_root)
            ImGui::TextColored(accent, "Checkout changed. Reload animations to use this source.");
        ImGui::TextWrapped("%s", t.animation.notice.c_str());
        if (ImGui::Button("Reload animation sources")) {
            t.animation = load_animation_preview(t.document, t.game_root);
            t.animation_root = t.game_root;
            t.animation_seconds = 0;
        }
        if (!t.animation.source.empty())
            ImGui::TextWrapped("Source: %s", t.animation.source.c_str());
        if (t.animation.ready())
            ImGui::TextWrapped("Faces stay at their game-defined positions when artwork moves. "
                               "They are preview overlays and are not saved into your background.");
        ImGui::Spacing();
        ImGui::SeparatorText("Specialist tools");
        ImGui::TextWrapped(
            "PNG/IMG import, pixel painting and palette editing are available in Assets. "
            "The existing editor still provides palette grouping/reduction, tone matching, LOD "
            "import and specialized assembly tools.");
        if (ImGui::Button("Copy specialist launch command")) {
            std::string command = "bddview --legacy-ui";
            if (!t.document.path().empty())
                command += " \"" + t.document.path() + "\"";
            ImGui::SetClipboardText(command.c_str());
            toast("Launch command copied");
        }
    }
    void stage(Tab &t) {
        if (ImGui::Button(t.source ? "Source layout" : "Stage composition")) {
            cancel_gesture();
            t.source = !t.source;
            t.camera_preview = false;
            t.fit = true;
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Use Stage composition to drag artwork; Source layout shows the "
                              "packed file coordinates.");
        ImGui::SameLine();
        if (ImGui::Button("Fit"))
            t.fit = true;
        ImGui::SameLine();
        if (ImGui::Button("1:1"))
            t.view.zoom = 1;
        ImGui::SameLine();
        ImGui::TextDisabled("%.0f%%", t.view.zoom * 100);
        ImGui::SameLine();
        ImGui::Checkbox("Snap", &snap);
        ImGui::SameLine();
        ImGui::Checkbox("Grid", &grid);
        ImGui::SameLine();
        if (ImGui::Checkbox("Hand", &t.hand_tool)) cancel_gesture();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Drag anywhere to pan. Otherwise drag empty space to pan, or Shift-drag to box-select.");
        ImGui::SameLine();
        ImGui::BeginDisabled(t.source);
        if (ImGui::Checkbox("Camera preview", &t.camera_preview)) {
            cancel_gesture();
            t.fit = true;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(t.source || !t.document.state().has_bdb);
        if (ImGui::Checkbox("Budget overlay", &t.show_budget) && t.show_budget && !t.camera_preview) {
            cancel_gesture();
            t.camera_preview = true;
            t.fit = true;
        }
        if (!smoke_dir.empty()) smoke_budget_toggle = item_center();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Show the current camera's T-unit and Wolf estimates and outline its five highest-cost static blocks.");
        ImGui::EndDisabled();
        ImGui::SameLine();
        stage_checks_hud(t);
        if (ImGui::Button("Floor...")) open_floor(t);
        floor_open_point = item_center();
        ImGui::SameLine();
        if (ImGui::Button("Game layout...")) { cancel_gesture(); t.layout_requested = true; }
        layout_open_point = item_center();
        ImGui::SameLine(); background_controls(t);
        if (std::none_of(t.document.state().planes.begin(), t.document.state().planes.end(), [](const Plane &p) { return p.bound; })) {
            ImGui::SameLine(); ImGui::TextDisabled("Editable 1:1 camera fallback; game layout improves layer alignment.");
        }
        if (active_floor(t).ready() && floor_context_current(t)) {
            ImGui::SameLine(); ImGui::Checkbox("Floor reference", &t.show_floor);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\nPreview only; excluded from Save and ROM budgets.", active_floor(t).notice.c_str());
        }
        if (!t.floor_library.entries.empty()) floor_variant_controls(t);
        if (t.animation.ready() && !t.source && t.animation_root == t.game_root) {
            ImGui::Checkbox("Animations", &t.show_animation);
            ImGui::SameLine();
            ImGui::BeginDisabled(!t.show_animation);
            if (ImGui::Button(t.play_animation ? "Pause" : "Play"))
                t.play_animation = !t.play_animation;
            animation_pause_point = item_center();
            int step = (int)t.animation.frame_at(t.animation_seconds);
            bool seek = false;
            ImGui::SameLine();
            if (ImGui::Button("<##animation")) {
                step--;
                seek = true;
            }
            ImGui::SameLine();
            if (ImGui::Button(">##animation")) {
                step++;
                seek = true;
            }
            animation_next_point = item_center();
            ImGui::SameLine();
            ImGui::SetNextItemWidth(160);
            seek |= ImGui::SliderInt("##animation-frame", &step, 0,
                                     (int)t.animation.sequence.size() - 1, "Step %d");
            if (seek) {
                int count = (int)t.animation.sequence.size();
                step = (step + count) % count;
                t.animation_seconds = step * t.animation.frame_ticks / 60.0 + .000001;
                t.play_animation = false;
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%s", t.animation.frames[t.animation.sequence[step]].label.c_str());
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", t.animation.notice.c_str());
            ImGui::EndDisabled();
        } else if (t.animation_root != t.game_root) {
            if (ImGui::Button("Reload animation preview")) {
                t.animation = load_animation_preview(t.document, t.game_root);
                t.animation_root = t.game_root;
                t.animation_seconds = 0;
            }
        } else if (!t.source && (t.document.state().name.find("FOREST") != std::string::npos ||
                                 t.document.state().name.find("forest") != std::string::npos)) {
            if (ImGui::Button("Animation sources unavailable"))
                page = 2;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", t.animation.notice.c_str());
        }
        actor_toolbar(t);
        ImGui::TextDisabled("Drag empty space to pan | Shift-drag to select | Wheel to zoom");
        float avail = ImGui::GetContentRegionAvail().y;
        constexpr float grip_height = 8, min_tray_height = 96, min_body_height = 120, camera_height = 43;
        const float divider_space = tray ? grip_height + ImGui::GetStyle().ItemSpacing.y : 0;
        const float tray_max = std::max(min_tray_height, avail - min_body_height - camera_height - divider_space);
        const float default_tray_height = std::min(164.0f, avail * .28f);
        const float tray_h = tray ? std::clamp(tray_height > 0 ? tray_height : default_tray_height,
                                              min_tray_height, tray_max) : 0;
        const float body_h = std::max(min_body_height, avail - tray_h - camera_height - divider_space);
        float width = ImGui::GetContentRegionAvail().x;
        float left = width < 1000 ? 185.0f : 218.0f, right = width < 1000 ? 240.0f : 276.0f,
              center = std::max(180.0f, width - left - right - 16);
        ImGui::BeginChild("tree", ImVec2(left, body_h), ImGuiChildFlags_Border);
        tree(t);
        ImGui::EndChild();
        ImGui::SameLine(0, 8);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::BeginChild("canvas-container", ImVec2(center, body_h), ImGuiChildFlags_Border,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        canvas(t);
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::SameLine(0, 8);
        ImGui::BeginChild("inspector", ImVec2(0, body_h), ImGuiChildFlags_Border);
        inspector(t);
        ImGui::EndChild();
        if (ImGui::Button("Start")) {
            t.camera = {(double)t.document.state().start_x, (double)t.document.state().start_y};
            t.camera_ground = t.document.state().ground;
            t.source = false; t.camera_preview = true; t.fit = true;
        }
        ImGui::SameLine();
        float cx = (float)t.camera.x;
        ImGui::SetNextItemWidth(std::max(120.0f, width - 600));
        if (ImGui::DragFloat("X##camera", &cx, 1, -32768, 32767, "Camera X %.0f")) {
            t.camera.x = std::round(cx); t.source = false; t.camera_preview = true;
        }
        ImGui::SameLine();
        int cy = (int)t.camera.y;
        ImGui::SetNextItemWidth(76);
        if (ImGui::DragInt("Y", &cy, 1, -32768, 32767)) { t.camera.y = cy; t.source = false; t.camera_preview = true; }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(76);
        ImGui::DragInt("Ground", &t.camera_ground, 1, -32768, 32767);
        ImGui::SameLine();
        if (ImGui::Button("Set start")) {
            t.document.set_start((int)t.camera.x, (int)t.camera.y, t.camera_ground);
            t.source = false; t.camera_preview = true;
        }
        if (tray) {
            ImGui::InvisibleButton("Resize asset tray", {ImGui::GetContentRegionAvail().x, grip_height});
            if (!smoke_dir.empty()) smoke_tray_grip = item_center();
            if (ImGui::IsItemActivated()) tray_drag_start = tray_h;
            const bool resizing = ImGui::IsItemActive();
            const bool hovered = ImGui::IsItemHovered();
            if (resizing)
                tray_height = std::clamp(tray_drag_start - ImGui::GetMouseDragDelta(0, 0).y,
                                         min_tray_height, tray_max);
            if (hovered || resizing) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
            const auto center = item_center();
            ImGui::GetWindowDrawList()->AddLine({float(center.x) - 22, float(center.y)},
                {float(center.x) + 22, float(center.y)},
                ImGui::GetColorU32(hovered || resizing ? ImGuiCol_SeparatorActive : ImGuiCol_TextDisabled), 2);
            ImGui::BeginChild("assettray", ImVec2(0, tray_h), ImGuiChildFlags_Border);
            assets(t, false);
            ImGui::EndChild();
        }
    }
    void welcome() {
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 60);
        ImGui::Indent(48);
        ImGui::TextColored(accent, "YOUR STAGE, IN VIEW");
        ImGui::Spacing();
        ImGui::SetWindowFontScale(1.8f);
        ImGui::TextUnformatted("Arrange the scene.");
        ImGui::SetWindowFontScale(1);
        ImGui::Spacing();
        ImGui::TextWrapped(
            "Open a background, place artwork, and compose your layers directly on the canvas.");
        ImGui::Spacing();
        ImGui::Spacing();
        if (ImGui::Button("Open BDB / BDD", ImVec2(200, 42)))
            open_dialog();
        ImGui::SameLine();
        if (ImGui::Button("New stage", ImVec2(150, 42)))
            add(Document::empty());
        ImGui::Spacing();
        if (ImGui::Button("Explore sample stage", ImVec2(200, 36)))
            add(Document::demo());
        if (!recent_stages.paths().empty()) {
            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
            ImGui::TextUnformatted("Recent stages");
            ImGui::BeginChild("welcome-recents", {std::min(620.f, ImGui::GetContentRegionAvail().x), 190.f}, true);
            for (size_t i = 0; i < recent_stages.paths().size();) {
                const auto path = recent_stages.paths()[i];
                std::error_code ec; bool exists = fs::is_regular_file(fs::u8path(path), ec);
                ImGui::PushID((int)i);
                ImGui::BeginDisabled(!exists);
                if (ImGui::Selectable(fs::u8path(path).filename().u8string().c_str(), false, 0,
                                      {std::max(100.f, ImGui::GetContentRegionAvail().x - 34), 0})) {
                    open(path);
                    ImGui::EndDisabled(); ImGui::PopID(); ImGui::EndChild(); ImGui::Unindent(48);
                    return;
                }
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("%s%s", path.c_str(), exists ? "" : "\nFile is missing");
                ImGui::SameLine();
                if (ImGui::SmallButton("x")) { forget_stage(i); ImGui::PopID(); continue; }
                ImGui::PopID(); ++i;
            }
            ImGui::EndChild();
        }
        ImGui::Spacing();
        ImGui::TextDisabled("You can also drop a BDB or BDD file into this window.");
        ImGui::Unindent(48);
    }
    void prompts() {
        if (show_recovery) {
            ImGui::OpenPopup("Recovery copies");
            show_recovery = false;
        }
        if (ImGui::BeginPopupModal("Recovery copies", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted("Open a recovery copy, then use Save as to keep it.");
            char *pref = SDL_GetPrefPath("midway-bddtool", "studio");
            if (pref) {
                fs::path folder = fs::u8path(pref) / "recovery";
                SDL_free(pref);
                std::error_code ec;
                std::vector<fs::path> files;
                for (fs::directory_iterator it(folder, ec), end; it != end && !ec;
                     it.increment(ec)) {
                    auto p = it->path();
                    if (p.extension() == ".BDB")
                        files.push_back(p);
                    else if (p.extension() == ".BDD") {
                        auto pair = p;
                        pair.replace_extension(".BDB");
                        if (!fs::exists(pair, ec))
                            files.push_back(p);
                    }
                }
                std::sort(files.rbegin(), files.rend());
                ImGui::BeginChild("copies", ImVec2(600, 260));
                if (files.empty())
                    ImGui::TextDisabled(
                        "No recovery copies yet. Edited stages are copied every minute.");
                for (const auto &path : files)
                    if (ImGui::Selectable(path.filename().u8string().c_str())) {
                        open(path.u8string());
                        ImGui::CloseCurrentPopup();
                    }
                ImGui::EndChild();
                if (ImGui::Button("Copy folder path"))
                    ImGui::SetClipboardText(folder.u8string().c_str());
                ImGui::SameLine();
            }
            if (ImGui::Button("Close"))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        bool displaying_error = !error.empty();
        if (displaying_error)
            ImGui::OpenPopup("Could not complete action");
        if (ImGui::BeginPopupModal("Could not complete action", nullptr,
                                   ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 500);
            ImGui::TextUnformatted(error.c_str());
            ImGui::PopTextWrapPos();
            if (ImGui::Button("OK", ImVec2(100, 0))) {
                error.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        if (displaying_error)
            return;
        if (close_pending >= 0 || quit_pending) {
            if ((quit_pending && game_build_running()) ||
                (close_pending >= 0 && close_pending < (int)tabs.size() &&
                 tabs[close_pending]->game_build.running())) {
                error =
                    "Wait for the background build or library audit to finish before closing its tab or the application.";
                quit_pending = false;
                close_pending = -1;
                return;
            }
            if (dragging || marquee || panning)
                cancel_gesture();
            bool dirty = false;
            if (quit_pending) {
                for (auto &t : tabs)
                    dirty |= t->document.dirty() || t->actors_dirty;
            } else if (close_pending < (int)tabs.size())
                dirty = tabs[close_pending]->document.dirty() || tabs[close_pending]->actors_dirty;
            if (!dirty) {
                if (quit_pending)
                    running = false;
                else
                    close_tab();
            } else
                ImGui::OpenPopup("Save your changes?");
        }
        if (ImGui::BeginPopupModal("Save your changes?", nullptr,
                                   ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted(quit_pending ? "There are unsaved changes in your open stages."
                                                : "This stage has unsaved changes.");
            if (ImGui::Button("Save", ImVec2(110, 0))) {
                bool ok = true;
                if (quit_pending) {
                    for (auto &t : tabs)
                        if (!save_stage_and_actors(*t)) {
                            ok = false;
                            break;
                        }
                } else if (close_pending >= 0)
                    ok = save_stage_and_actors(*tabs[close_pending]);
                if (ok) {
                    ImGui::CloseCurrentPopup();
                    if (quit_pending)
                        running = false;
                    else
                        close_tab();
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Discard changes", ImVec2(145, 0))) {
                ImGui::CloseCurrentPopup();
                if (quit_pending)
                    running = false;
                else
                    close_tab();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(100, 0))) {
                quit_pending = false;
                close_pending = -1;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }
    void close_tab() {
        if (close_pending >= 0 && close_pending < (int)tabs.size()) {
            tabs.erase(tabs.begin() + close_pending);
            if (active >= close_pending)
                active--;
            if (active < 0 && !tabs.empty())
                active = 0;
        }
        close_pending = -1;
    }
    void recover() {
        if (!smoke_dir.empty())
            return;
        double now = ImGui::GetTime();
        for (auto &ptr : tabs) {
            auto &t = *ptr;
            if (now < t.next_recovery)
                continue;
            t.next_recovery = now + 60;
            if (!t.document.dirty() || t.document.transaction_active() ||
                t.recovered_revision == t.document.state().revision)
                continue;
            char *pref = SDL_GetPrefPath("midway-bddtool", "studio");
            if (!pref)
                continue;
            fs::path folder = fs::u8path(pref) / "recovery";
            SDL_free(pref);
            std::error_code ec;
            fs::create_directories(folder, ec);
            if (ec)
                continue;
            std::string local_error;
            std::string filename =
                "stage-" + std::to_string(session_stamp) + "-" + std::to_string(t.id) + ".BDB";
            if (t.document.save((folder / filename).u8string(), local_error, true)) {
                t.recovered_revision = t.document.state().revision;
            } else
                toast("Recovery copy failed: " + local_error);
        }
    }
    uint64_t session_stamp = 0;
    void frame() {
        for (auto &t : tabs) {
            if (t->animation_analysis_job.valid() &&
                t->animation_analysis_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                try { t->animation_analysis = std::make_unique<AnimationAnalysis>(t->animation_analysis_job.get()); }
                catch (const std::exception &e) { error = e.what(); }
            }
            if (t->visibility_job.valid() &&
                t->visibility_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                try {
                    t->visibility_plan = std::make_unique<VisibilityPlan>(t->visibility_job.get());
                    auto bank = std::make_shared<AssetBank>(*t->visibility_plan->before.assets);
                    for (size_t i = 0; i < bank->data.images.size(); i++)
                        if (i < t->visibility_plan->images.size())
                            bank->data.images[i].pix = t->visibility_plan->images[i].pixels;
                    bank->data.palettes.clear();
                    const uint32_t colors[] = {0, 0, 0x99f5c837, 0x99af64f5, 0x668898a8};
                    for (int filter = 0; filter < 4; filter++) {
                        BddCorePalette pal{};
                        pal.count = 5;
                        for (int i = 0; i < 5; i++)
                            pal.argb[i] = !filter || i == filter + 1 ? colors[i] : 0;
                        bank->data.palettes.push_back(pal);
                    }
                    t->visibility_masks.assets = bank;
                    t->visibility_fit = true;
                    t->visibility_camera = {(double)t->visibility_plan->options.min_x,
                                            (double)t->visibility_plan->options.min_y};
                } catch (const std::exception &e) {
                    error = e.what();
                }
            }
            bool was_building = t->game_build.running();
            if (t->audit_job.valid() &&
                t->audit_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                try {
                    t->art_audit = std::make_unique<ArtAudit>(t->audit_job.get());
                } catch (const std::exception &e) {
                    error = e.what();
                }
            }
            t->game_build.poll();
            if (was_building && !t->game_build.running() && t->game_build.exit_code() == 0 &&
                !t->receipt_job.valid()) {
                if (t->reviewed_build)
                    start_receipt(*t, (fs::u8path(t->reviewed_output) / "checkout").u8string(), true);
                else if (t->game_export)
                    start_receipt(*t, t->game_export->root, true);
            }
            if (t->receipt_job.valid() && t->receipt_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                try {
                    auto captured = std::make_unique<RomReceipt>(t->receipt_job.get());
                    if (t->receipt_to_baseline) t->receipt_before = std::move(captured);
                    else t->receipt_after = std::move(captured);
                }
                catch (const std::exception &e) { error = e.what(); }
                t->receipt_to_baseline = false;
            }
            if (t->pattern_search_job.valid() &&
                t->pattern_search_job.wait_for(std::chrono::seconds(0)) ==
                    std::future_status::ready) {
                try {
                    auto result = t->pattern_search_job.get();
                    if (result.options.image == t->pattern_options.image &&
                        result.options.plane == t->pattern_options.plane) {
                        t->pattern_search = std::make_unique<PatternSearch>(std::move(result));
                        if (!t->pattern_search->proposals.empty())
                            choose_pattern(*t, 0);
                    }
                } catch (const std::exception &e) {
                    error = e.what();
                }
            }
            if (t->pattern_job.valid() &&
                t->pattern_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                try {
                    auto result = t->pattern_job.get();
                    if (result.options.image == t->pattern_options.image) {
                        if (result.valid)
                            t->pattern_options = result.options;
                        t->pattern_plan = std::make_unique<PatternPlan>(std::move(result));
                    }
                } catch (const std::exception &e) {
                    error = e.what();
                }
            }
            if (t->manual_split_job.valid() &&
                t->manual_split_job.wait_for(std::chrono::seconds(0)) ==
                    std::future_status::ready) {
                try {
                    auto suggestion = t->manual_split_job.get();
                    t->manual_split_error = suggestion.error;
                    if (suggestion.plan.verified) {
                        t->manual_split_x_cuts = std::move(suggestion.options.x_cuts);
                        t->manual_split_y_cuts = std::move(suggestion.options.y_cuts);
                        t->manual_split_reuse = true;
                        t->optimize_plan = std::make_unique<OptimizationPlan>(
                            std::move(suggestion.plan));
                        t->manual_split_plan = true;
                        t->heat_regions = optimization_regions(*t->optimize_plan);
                        t->optimize_choice = 0;
                        t->optimize_palette = 0;
                        t->optimize_family_image = -1;
                    }
                } catch (const std::exception &e) { t->manual_split_error = e.what(); }
            }
            if (t->optimize_job.valid() &&
                t->optimize_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                try {
                    t->optimize_plan = std::make_unique<OptimizationPlan>(t->optimize_job.get());
                    t->heat_regions = optimization_regions(*t->optimize_plan);
                    t->heat_fit = true;
                    t->optimize_choice = 0;
                    t->optimize_palette = 0;
                    t->optimize_family_image = -1;
                } catch (const std::exception &e) {
                    error = e.what();
                }
            }
        }
        if (auto *t = tab())
            if (page == 0 && !t->source && t->show_animation && t->play_animation &&
                t->animation.ready() && t->animation_root == t->game_root)
                t->animation_seconds += ImGui::GetIO().DeltaTime;
        if (auto *t = tab())
            if (t->actors_playing && (page == 0 || t->actors_open) && !t->actors.actors.empty())
                t->actor_ticks += ImGui::GetIO().DeltaTime * kRuntimeTicksPerSecond * t->actor_speed;
        shortcuts();
        clean_selection();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        ImGui::Begin("bddtool", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar |
                         ImGuiWindowFlags_NoBringToFrontOnFocus);
        menu();
        toolbar();
        document_tabs();
        float remaining = std::max(100.0f, ImGui::GetContentRegionAvail().y - 29);
        ImGui::BeginChild("workspace", ImVec2(0, remaining));
        if (auto *t = tab()) {
            if (page == 0)
                stage(*t);
            else if (page == 1)
                assets(*t, true);
            else if (page == 3)
                optimize(*t);
            else
                checks(*t);
        } else
            welcome();
        ImGui::EndChild();
        ImGui::Separator();
        if (ImGui::GetTime() < message_until)
            ImGui::TextColored(accent, "%s", message.c_str());
        else if (auto *t = tab()) {
            ImGui::TextDisabled(
                "%zu selected  /  %zu objects    |    %.0f%%    |    %s    |    Authoring preview",
                t->selected.size(), t->document.state().objects.size(), t->view.zoom * 100,
                t->document.dirty() ? "Unsaved changes" : "Saved");
        } else
            ImGui::TextDisabled("Local files  /  Indexed artwork  /  Stage composition");
        ImGui::End();
        if (auto *t = tab()) removal_dialog(*t);
        help_share_dialogs();
        if (auto *t = tab()) { asset_dialogs(*t); save_group_dialog(*t); runtime_actors_window(*t); composite_dialog(*t); sprite_sheet_dialog(*t); floor_dialog(*t); mk3_layout_dialog(*t); floor_library_window(*t); }
        library_audit_window();
        library_audit_runner_window();
        prompts();
        recover();
    }
};

// Deterministic input through ImGui's normal event path, used only by --studio-smoke.
#include "studio_asset_smoke.inc"
#include "studio_batch_smoke.inc"
#include "studio_checks_smoke.inc"
#include "studio_floor_smoke.inc"
#include "studio_background_smoke.inc"
#include "studio_mk3_layout_smoke.inc"
#include "studio_camera_checks_smoke.inc"
#include "studio_help_share_smoke.inc"
#include "studio_export_checks_smoke.inc"
#include "studio_stage_editing_smoke.inc"
#include "studio_asset_tray_smoke.inc"
#include "studio_budget_overlay_smoke.inc"

struct InteractionSmoke {
    ObjectId id = 0;
    int initial_x = 0;
    Point mouse;
    void input(App &app, int frame) {
        auto *t = app.tab();
        if (!t)
            return;
        auto &io = ImGui::GetIO();
        io.ConfigInputTrickleEventQueue = false;
        io.AddFocusEvent(true);
        if (frame == 14) {
            app.page = 0;
            app.snap = false;
            t->camera_preview = false;
            t->fit = true;
            t->move_layer = false;
            t->selected.clear();
            id = t->document.state().objects.front().id;
            initial_x = t->document.object(id)->object.depth;
        }
        if (frame == 15) {
            // Integer scale makes the movement assertion independent of SDL mouse quantization.
            t->view.zoom = 1;
            auto r = t->document.scene().front().rect;
            mouse = t->view.to_screen({r.x + 10, r.y + 10}, {app.canvas_rect.x, app.canvas_rect.y});
            io.AddMousePosEvent((float)mouse.x, (float)mouse.y);
        }
        if (frame == 16)
            io.AddMouseButtonEvent(0, true);
        if (frame == 17)
            io.AddMousePosEvent((float)(mouse.x + 32 * t->view.zoom), (float)mouse.y);
        if (frame == 18)
            io.AddMouseButtonEvent(0, false);
        if (frame == 20) {
            io.AddKeyEvent(ImGuiMod_Ctrl, true);
            io.AddKeyEvent(ImGuiKey_Z, true);
        }
        if (frame == 21) {
            io.AddKeyEvent(ImGuiKey_Z, false);
            io.AddKeyEvent(ImGuiMod_Ctrl, false);
        }
        if (frame == 22) {
            io.AddKeyEvent(ImGuiMod_Ctrl, true);
            io.AddKeyEvent(ImGuiKey_Y, true);
        }
        if (frame == 23) {
            io.AddKeyEvent(ImGuiKey_Y, false);
            io.AddKeyEvent(ImGuiMod_Ctrl, false);
        }
        if (frame == 24)
            io.AddMouseButtonEvent(0, true);
        if (frame == 25)
            io.AddMousePosEvent((float)(mouse.x + 64 * t->view.zoom), (float)mouse.y);
        if (frame == 26)
            io.AddKeyEvent(ImGuiKey_Escape, true);
        if (frame == 27) {
            io.AddKeyEvent(ImGuiKey_Escape, false);
            io.AddMouseButtonEvent(0, false);
        }
    }
    bool check(App &app, int frame) {
        if (frame != 18 && frame != 20 && frame != 22 && frame != 27)
            return true;
        auto *p = app.tab()->document.object(id);
        int expected = initial_x + (frame == 20 ? 0 : 32);
        if (!p || p->object.depth != expected) {
            std::fprintf(stderr, "bddtool interaction failed at frame %d: expected X %d, got %d\n",
                         frame, expected, p ? p->object.depth : -999);
            return false;
        }
        if (frame == 27)
            std::fprintf(
                stderr,
                "bddtool canvas drag, keyboard undo/redo and Escape cancellation passed.\n");
        return true;
    }
};

struct NavigationSmoke {
    uint64_t revision = 0;
    ObjectId selected = 0;
    Point before, mouse;
    void input(App &app, int frame) {
        if (!app.tab()) return;
        auto &t = *app.tab(); auto &io = ImGui::GetIO();
        io.ConfigInputTrickleEventQueue = false;
        io.AddFocusEvent(true);
        if (frame == 1) {
            app.page = 0; t.fit = false; t.camera_preview = false; t.show_animation = false;
            t.view.zoom = 1; t.view.pan = {-10000, -10000}; before = t.view.pan;
            selected = t.document.state().objects.front().id; t.selected = {selected};
            revision = t.document.state().revision;
            mouse = {app.canvas_rect.x + 80, app.canvas_rect.y + 80};
            io.AddMousePosEvent((float)mouse.x, (float)mouse.y);
        }
        if (frame == 2) io.AddMouseButtonEvent(0, true);
        if (frame == 3) io.AddMousePosEvent((float)mouse.x + 40, (float)mouse.y + 25);
        if (frame == 4) io.AddMouseButtonEvent(0, false);
        if (frame == 6 || frame == 9) {
            before = t.view.pan;
            auto bar = app.canvas_scrollbars[frame == 6 ? 1 : 0];
            io.AddMousePosEvent((float)(bar.x + bar.w * .75), (float)(bar.y + bar.h * .75));
        }
        if (frame == 7 || frame == 10) io.AddMouseButtonEvent(0, true);
        if (frame == 8 || frame == 11) io.AddMouseButtonEvent(0, false);
        if (frame == 12) {
            auto item = t.document.scene().front();
            t.hand_tool = true; t.view.pan = {item.rect.x - 30, item.rect.y - 30}; before = t.view.pan;
            mouse = {app.canvas_rect.x + 40, app.canvas_rect.y + 40};
            io.AddMousePosEvent((float)mouse.x, (float)mouse.y);
        }
        if (frame == 13) io.AddMouseButtonEvent(0, true);
        if (frame == 14) io.AddMousePosEvent((float)mouse.x + 25, (float)mouse.y + 10);
        if (frame == 15) io.AddMouseButtonEvent(0, false);
        if (frame == 16) {
            t.hand_tool = false; t.view.pan = {-10000, -10000}; before = t.view.pan;
            mouse = {app.canvas_rect.x + 50, app.canvas_rect.y + 50};
            io.AddMousePosEvent((float)mouse.x, (float)mouse.y);
        }
        if (frame == 17) { io.AddKeyEvent(ImGuiMod_Shift, true); io.AddMouseButtonEvent(0, true); }
        if (frame == 18) io.AddMousePosEvent((float)mouse.x + 30, (float)mouse.y + 20);
        if (frame == 19) { io.AddMouseButtonEvent(0, false); io.AddKeyEvent(ImGuiMod_Shift, false); }
        if (frame == 20 || frame == 24) {
            before = t.view.pan; io.AddMousePosEvent((float)mouse.x, (float)mouse.y);
            if (frame == 24) io.AddKeyEvent(ImGuiKey_Space, true);
            io.AddMouseButtonEvent(frame == 20 ? 2 : 0, true);
        }
        if (frame == 21 || frame == 25) io.AddMousePosEvent((float)mouse.x + 20, (float)mouse.y + 15);
        if (frame == 22 || frame == 26) {
            io.AddMouseButtonEvent(frame == 22 ? 2 : 0, false);
            if (frame == 26) io.AddKeyEvent(ImGuiKey_Space, false);
        }
        if (frame == 27) {
            auto bar = app.canvas_scrollbars[0];
            mouse = {bar.x + bar.w * .5, bar.y + bar.h * .5};
            io.AddMousePosEvent((float)mouse.x, (float)mouse.y);
            io.AddMouseButtonEvent(0, true);
        }
        if (frame == 28) io.AddMousePosEvent((float)mouse.x - 20, (float)mouse.y);
        if (frame == 29) io.AddMouseButtonEvent(0, false);
        if (frame == 30) t.fit = true;
    }
    bool check(App &app, int frame) {
        if (frame < 1 || !app.tab()) return true;
        auto &t = *app.tab();
        bool ok = t.document.state().revision == revision && !t.document.transaction_active();
        auto delta = [&](double x, double y) {
            return std::abs(t.view.pan.x - before.x + x) < .001 &&
                   std::abs(t.view.pan.y - before.y + y) < .001;
        };
        if (frame == 4) ok &= delta(40, 25) && t.selected == std::vector<ObjectId>{selected};
        if (frame == 8) ok &= t.view.pan.y > before.y;
        if (frame == 11) ok &= t.view.pan.x > before.x;
        if (frame == 15) ok &= delta(25, 10);
        if (frame == 18) ok &= app.marquee && !app.panning && delta(0, 0);
        if (frame == 19) ok &= !app.marquee && delta(0, 0);
        if (frame == 22 || frame == 26) ok &= delta(20, 15) && !app.panning;
        if (frame == 27) before = t.view.pan;
        if (frame == 29) ok &= t.view.pan.x < before.x;
        if (!ok) std::fprintf(stderr, "Canvas navigation smoke failed at frame %d: pan %.2f,%.2f before %.2f,%.2f revision %llu selected %zu.\n", frame, t.view.pan.x, t.view.pan.y, before.x, before.y, (unsigned long long)t.document.state().revision, t.selected.size());
        return ok;
    }
};

struct AnimationSmoke {
    std::shared_ptr<const AssetBank> bank;
    uint64_t revision = 0;
    size_t paused_step = 0;
    double paused_time = 0;
    void input(App &app, int frame) {
        auto *t = app.tab();
        if (!t)
            return;
        auto &io = ImGui::GetIO();
        io.ConfigInputTrickleEventQueue = false;
        io.AddFocusEvent(true);
        if (frame == 0) {
            bank = t->document.state().assets;
            revision = t->document.state().revision;
        }
        if (frame == 14)
            app.page = 0;
        if (frame == 16 || frame == 20 || frame == 24) {
            auto p = frame == 20 ? app.animation_next_point : app.animation_pause_point;
            io.AddMousePosEvent((float)p.x, (float)p.y);
        }
        if (frame == 17 || frame == 21 || frame == 25)
            io.AddMouseButtonEvent(0, true);
        if (frame == 18 || frame == 22 || frame == 26)
            io.AddMouseButtonEvent(0, false);
    }
    bool check(App &app, int frame) {
        auto *t = app.tab();
        if (!t || !t->animation.ready() || t->document.state().assets != bank ||
            t->document.state().revision != revision)
            return false;
        if (frame == 18) {
            if (t->play_animation)
                return false;
            paused_step = t->animation.frame_at(t->animation_seconds);
            paused_time = t->animation_seconds;
        }
        if (frame == 19 && t->animation_seconds != paused_time)
            return false;
        if (frame == 22 &&
            (t->play_animation || t->animation.frame_at(t->animation_seconds) !=
                                      (paused_step + 1) % t->animation.sequence.size()))
            return false;
        if (frame == 26 && !t->play_animation)
            return false;
        if (frame == 27)
            std::fprintf(
                stderr, "Animation pause, frame stepping, resume and document isolation passed.\n");
        return true;
    }
};

void theme() {
    ImGui::StyleColorsDark();
    auto &s = ImGui::GetStyle();
    s.WindowPadding = ImVec2(12, 10);
    s.FramePadding = ImVec2(9, 5);
    s.ItemSpacing = ImVec2(8, 7);
    s.WindowRounding = 0;
    s.ChildRounding = 5;
    s.FrameRounding = 4;
    s.TabRounding = 4;
    s.PopupRounding = 5;
    s.ScrollbarSize = 12;
    s.ChildBorderSize = 1;
    s.WindowBorderSize = 0;
    auto *c = s.Colors;
    c[ImGuiCol_WindowBg] = ImVec4(.065f, .079f, .096f, 1);
    c[ImGuiCol_ChildBg] = ImVec4(.084f, .102f, .123f, 1);
    c[ImGuiCol_PopupBg] = ImVec4(.105f, .125f, .15f, 1);
    c[ImGuiCol_MenuBarBg] = ImVec4(.065f, .079f, .096f, 1);
    c[ImGuiCol_Border] = ImVec4(.16f, .19f, .23f, 1);
    c[ImGuiCol_Text] = ImVec4(.85f, .89f, .93f, 1);
    c[ImGuiCol_TextDisabled] = ImVec4(.48f, .56f, .64f, 1);
    c[ImGuiCol_FrameBg] = ImVec4(.12f, .15f, .18f, 1);
    c[ImGuiCol_FrameBgHovered] = accent_surface(.32f);
    c[ImGuiCol_FrameBgActive] = accent_surface(.50f);
    c[ImGuiCol_Button] = ImVec4(.14f, .18f, .22f, 1);
    c[ImGuiCol_ButtonHovered] = accent_surface(.40f);
    c[ImGuiCol_ButtonActive] = accent_surface(.60f);
    c[ImGuiCol_Header] = accent_surface(.35f);
    c[ImGuiCol_HeaderHovered] = accent_surface(.45f);
    c[ImGuiCol_HeaderActive] = accent_surface(.60f);
    c[ImGuiCol_CheckMark] = accent;
    c[ImGuiCol_SliderGrab] = accent;
    c[ImGuiCol_SliderGrabActive] = ImVec4(.30f, .62f, .95f, 1);
    c[ImGuiCol_Tab] = ImVec4(.09f, .12f, .15f, 1);
    c[ImGuiCol_TabActive] = accent_surface(.30f);
    c[ImGuiCol_TabHovered] = accent_surface(.50f);
    c[ImGuiCol_TabUnfocusedActive] = accent_surface(.20f);
    c[ImGuiCol_TextSelectedBg] = ImVec4(accent.x, accent.y, accent.z, .35f);
    c[ImGuiCol_NavHighlight] = accent;
    c[ImGuiCol_DragDropTarget] = accent;
}
} // namespace

int run(int argc, char **argv) {
    bool smoke = argc >= 3 && std::string(argv[1]) == "--studio-smoke";
    bdd_prepare_app_identity();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        std::fprintf(stderr, "studio: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    App app;
    if (char *pref = SDL_GetPrefPath("midway-bddtool", "studio")) {
        app.recent_stages_file = (fs::u8path(pref) / "recent-stages.txt").u8string();
        SDL_free(pref);
        std::string recent_error;
        if (!app.recent_stages.load(app.recent_stages_file, recent_error)) app.error = recent_error;
    }
    app.session_stamp = (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
    std::string window_title = std::string("bddtool ") + BDDVIEW_APP_VERSION;
    app.window =
        SDL_CreateWindow(window_title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1440, 900,
                         SDL_WINDOW_RESIZABLE | (smoke ? SDL_WINDOW_HIDDEN : SDL_WINDOW_SHOWN));
    if (!app.window) {
        SDL_Quit();
        return 1;
    }
    SDL_SetWindowMinimumSize(app.window, 900, 640);
    bdd_set_app_icon(app.window);
    app.renderer =
        SDL_CreateRenderer(app.window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!app.renderer)
        app.renderer = SDL_CreateRenderer(app.window, -1, SDL_RENDERER_SOFTWARE);
    if (!app.renderer) {
        SDL_DestroyWindow(app.window);
        SDL_Quit();
        return 1;
    }
    app.textures.renderer = app.renderer;
    app.block_textures.renderer = app.renderer;
    app.replace_textures.renderer = app.renderer;
    app.compare_diff.renderer = app.compare_overlay.renderer = app.replace_diff.renderer = app.renderer;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;
    theme();
    const char *fonts[] = {"C:/Windows/Fonts/segoeui.ttf",
                           "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                           "/System/Library/Fonts/SFNS.ttf"};
    bool font = false;
    for (const char *path : fonts)
        if (fs::exists(path)) {
            font = io.Fonts->AddFontFromFileTTF(path, 16) != nullptr;
            if (font)
                break;
        }
    if (!font)
        io.Fonts->AddFontDefault();
    ImGui_ImplSDL2_InitForSDLRenderer(app.window, app.renderer);
    ImGui_ImplSDLRenderer2_Init(app.renderer);
    editor_project_storage_init();
    if (smoke) {
        app.smoke_dir = argv[2];
        fs::create_directories(fs::u8path(app.smoke_dir));
        if (argc >= 4 && std::string(argv[3]) != "--demo")
            app.open(argv[3]);
        else
            app.add(Document::demo());
    } else if (argc >= 2 && std::string(argv[1]) == "--studio-demo")
        app.add(Document::demo());
    else if (argc >= 2)
        app.open(argv[1]);
    int frames = 0, rc = 0;
    InteractionSmoke interactions;
    AssetToolsSmoke asset_smoke;
    BatchImportSmoke batch_smoke;
    ChecksSmoke checks_smoke;
    BackgroundSmoke background_smoke;
    bool test_background = smoke && argc >= 5 && std::string(argv[4]) == "--background";
    FloorSmoke floor_smoke;
    FloorLibrarySmoke floor_library_smoke;
    Mk3LayoutSmoke layout_smoke;
    bool test_layout = smoke && argc >= 5 && std::string(argv[4]) == "--mk3-layout";
    if (test_layout && argc >= 6) layout_smoke.source = argv[5];
    bool test_floor_library = smoke && argc >= 5 && std::string(argv[4]) == "--floor-library";
    if (test_floor_library && argc >= 6) floor_library_smoke.path = argv[5];
    if (test_floor_library && argc >= 7) floor_library_smoke.runtime_source = argv[6];
    bool test_floors = test_floor_library || (smoke && argc >= 5 && std::string(argv[4]) == "--floors");
    ExportChecksSmoke export_checks_smoke;
    bool test_export_checks = smoke && argc >= 5 && std::string(argv[4]) == "--export-checks";
    HelpShareSmoke help_share_smoke;
    bool test_help_share = smoke && argc >= 5 && std::string(argv[4]) == "--help-share";
    CameraChecksSmoke camera_checks_smoke;
    bool test_camera_checks = smoke && argc >= 5 && std::string(argv[4]) == "--camera-checks";
    StageEditingSmoke stage_editing_smoke;
    bool test_stage_editing = smoke && argc >= 5 && std::string(argv[4]) == "--stage-editing";
    AssetTraySmoke asset_tray_smoke;
    bool test_asset_tray = smoke && argc >= 5 && std::string(argv[4]) == "--asset-tray";
    BudgetOverlaySmoke budget_overlay_smoke;
    bool test_budget_overlay = smoke && argc >= 5 && std::string(argv[4]) == "--budget-overlay";
    bool test_checks = smoke && argc >= 5 && std::string(argv[4]) == "--checks";
    bool test_batch_import = smoke && argc >= 5 && std::string(argv[4]) == "--batch-import";
    bool test_asset_tools = smoke && argc >= 5 && std::string(argv[4]) == "--asset-tools";
    if (test_asset_tools && argc >= 6) asset_smoke.img_path = argv[5];
    NavigationSmoke navigation_smoke;
    bool test_navigation = smoke && argc >= 5 && std::string(argv[4]) == "--navigation";
    AnimationSmoke animation_smoke;
    bool test_animation = smoke && argc >= 5 && std::string(argv[4]) == "--animations";
    bool test_review = smoke && argc >= 5 && std::string(argv[4]) == "--optimize-review";
    bool test_receipts = smoke && argc >= 7 && std::string(argv[4]) == "--artwork-receipts";
    bool test_reviewed_build = smoke && argc >= 7 && std::string(argv[4]) == "--reviewed-build";
    if (test_reviewed_build && app.tab()) {
        std::snprintf(app.tab()->reviewed_job, sizeof app.tab()->reviewed_job, "%s", argv[5]);
        std::snprintf(app.tab()->game_root, sizeof app.tab()->game_root, "%s", argv[6]);
    }
    if (test_receipts && app.tab()) {
        auto &t = *app.tab();
        t.receipt_before = std::make_unique<RomReceipt>(capture_rom_receipt(argv[5]));
        t.receipt_after = std::make_unique<RomReceipt>(capture_rom_receipt(argv[6]));
        auto artwork = compare_packed_artwork(t.receipt_before->artwork, t.receipt_after->artwork);
        bool expect_regression = argc >= 8 && std::string(argv[7]) == "--expect-regression";
        if (!t.receipt_before->valid || !t.receipt_after->valid || !artwork.available ||
            (artwork.regressions != 0) != expect_regression) {
            std::fprintf(stderr, "Artwork receipt smoke failed: %s | %s | %s\n",
                         t.receipt_before->error.c_str(), t.receipt_after->error.c_str(),
                         artwork.report.c_str());
            rc = 1;
            app.running = false;
        }
    }
    bool test_shared = smoke && argc >= 5 && std::string(argv[4]) == "--shared";
    bool test_palette_reuse = smoke && argc >= 5 && std::string(argv[4]) == "--palette-reuse";
    bool test_subframes = smoke && argc >= 5 && std::string(argv[4]) == "--subframes";
    bool test_palettes = smoke && argc >= 5 && std::string(argv[4]) == "--palettes";
    bool test_art_audit = smoke && argc >= 5 && std::string(argv[4]) == "--art-audit";
    bool test_animation_library = smoke && argc >= 5 && std::string(argv[4]) == "--animation-library";
    bool test_animation_analysis = test_animation_library ||
        (smoke && argc >= 5 && std::string(argv[4]) == "--animation-analysis");
    bool test_visibility = smoke && argc >= 5 && std::string(argv[4]) == "--visibility";
    bool test_compare = smoke && argc >= 5 && std::string(argv[4]) == "--compare";
    bool test_groups = smoke && argc >= 5 && std::string(argv[4]) == "--groups";
    bool test_actors = smoke && argc >= 5 && std::string(argv[4]) == "--actors";
    bool test_library_audit = smoke && argc >= 6 && std::string(argv[4]) == "--library-audit";
    bool test_library_runner = smoke && argc >= 5 && std::string(argv[4]) == "--library-audit-runner";
    if (test_library_runner) {
        app.library_audit_runner_open = true;
        std::snprintf(app.library_audit_game, sizeof app.library_audit_game, "%s", fs::current_path().u8string().c_str());
        std::snprintf(app.library_audit_parent, sizeof app.library_audit_parent, "%s", app.smoke_dir.c_str());
    }
    if (test_library_audit) {
        std::string why;
        if (!load_library_audit(argv[5], app.library_audit, why)) {
            std::fprintf(stderr, "Library audit UI fixture failed: %s\n", why.c_str()); rc = 1; app.running = false;
        } else app.library_audit_open = true;
    }
    bool actors_real = false; // Set once: a real stage sidecar is never written by the smoke.
    bool test_optimize = test_review || test_shared || test_palette_reuse || test_subframes || test_compare ||
                         (smoke && argc >= 5 && std::string(argv[4]) == "--optimize");
    bool test_pattern_suggest = smoke && argc >= 5 && std::string(argv[4]) == "--pattern-suggest";
    bool test_pattern_discover = smoke && argc >= 5 && std::string(argv[4]) == "--pattern-discover";
    bool test_pattern = test_pattern_discover || test_pattern_suggest ||
                        (smoke && argc >= 5 && std::string(argv[4]) == "--pattern");
    if (test_pattern && app.tab()) {
        auto &t = *app.tab();
        t.pattern_options.plane = (int)t.document.state().planes.size() - 1;
        t.pattern_options.span = 128;
        t.pattern_options.offset = 128;
        t.pattern_input = t.document.state().assets;
        t.pattern_revision = t.document.state().revision;
        t.pattern_source_plane = t.pattern_options.plane;
        t.pattern_source_cache =
            pattern_source(t.document.state(), t.pattern_options.plane, t.pattern_source_error);
        if (t.pattern_source_cache.assets)
            t.pattern_options.image = t.pattern_source_cache.assets->data.images.back().idx;
        t.optimize_mode = 1;
        if (test_pattern_discover)
            app.start_pattern_search(t);
        else
            app.start_pattern(t, test_pattern_suggest);
        app.page = 3;
    }
    if (test_optimize && app.tab()) {
        auto &t = *app.tab();
        t.optimize_options.deep = true;
        if (test_subframes) {
            int image = t.document.state().assets->data.images.front().idx;
            app.open_subframe_workshop(t, image);
        } else {
            app.start_optimization(t, test_palette_reuse ? 2 : test_shared ? 1 : 0);
            app.page = 3;
        }
    }
    if (test_palettes && app.tab()) {
        auto &t = *app.tab();
        int image = t.document.state().assets->data.images.front().idx, next = -1;
        if (!t.document.copy_palette_for_image(image, 0, app.error, next)) {
            rc = 1; app.running = false;
        } else {
            t.palette_plan = std::make_unique<PaletteConsolidation>(find_exact_palette_consolidation(t.document));
            t.optimize_mode = 7;
            app.page = 3;
        }
    }
    if (test_art_audit && app.tab()) {
        app.start_art_audit(*app.tab());
        app.tab()->optimize_mode = 4;
        app.page = 3;
    }
    if (test_animation_analysis && app.tab()) {
        auto &t = *app.tab();
        if (test_animation_library) {
            auto path = (fs::u8path(t.game_root) / "data" / "MKBGANI.IMG").u8string();
            t.animation_library = std::make_unique<AnimationLibrary>(inspect_animation_library(path));
            t.animation_library_selected.assign(t.animation_library->images.size(), 0);
            for (size_t i = 0; i < t.animation_library->images.size(); i++)
                if (t.animation_library->images[i].label.rfind("TREEANI", 0) == 0)
                    t.animation_library_selected[i] = 1;
            t.animation_library_ticks = 7;
            std::snprintf(t.animation_library_filter, sizeof t.animation_library_filter, "TREEANI");
            app.start_img_analysis(t);
        } else app.start_animation_analysis(t);
        t.optimize_mode = 6; app.page = 3;
    }
    if (test_visibility && app.tab()) {
        auto &t = *app.tab();
        t.visibility_options = {0, 8, 0, 4};
        app.start_visibility(t);
        t.optimize_mode = 5; app.page = 3;
    }
    auto optimize_deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(test_pattern_discover ? 120 : 40);
    while (app.running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL2_ProcessEvent(&event);
            if (event.type == SDL_QUIT)
                app.quit_pending = true;
            if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST)
                app.cancel_gesture();
            if (event.type == SDL_DROPFILE) {
                std::string path = event.drop.file;
                SDL_free(event.drop.file);
                std::string ext = fs::u8path(path).extension().u8string();
                for (char &c : ext)
                    if (c >= 'A' && c <= 'Z')
                        c += 'a' - 'A';
                if (ext == ".bdb" || ext == ".bdd")
                    app.open(path);
                else
                    app.import_image(path);
            }
        }
        ImGui_ImplSDLRenderer2_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        if (smoke && argc >= 5 && std::string(argv[4]) == "--file-info") {
            if (frames == 9)
                io.AddMousePosEvent(io.DisplaySize.x - 50, 12);
            if (frames == 10 || frames == 11)
                io.AddMouseButtonEvent(0, frames == 10);
            if (frames == 15 || frames == 16)
                io.AddKeyEvent(ImGuiKey_Escape, frames == 15);
        }
        if (test_animation_library) {
            if (frames == 8 || frames == 14) {
                auto point = frames == 8 ? app.animation_library_edit_point : app.animation_library_close_point;
                io.AddMousePosEvent((float)point.x, (float)point.y);
            }
            if (frames == 9 || frames == 10 || frames == 15 || frames == 16)
                io.AddMouseButtonEvent(0, frames == 9 || frames == 15);
        }
        if (test_export_checks) export_checks_smoke.input(app, frames);
        if (test_background) background_smoke.input(app, frames);
        if (test_floor_library) floor_library_smoke.input(app, frames);
        else if (test_floors) floor_smoke.input(app, frames);
        if (test_layout) layout_smoke.input(app, frames);
        if (test_help_share) help_share_smoke.input(app, frames);
        if (test_camera_checks) camera_checks_smoke.input(app, frames);
        if (test_stage_editing) stage_editing_smoke.input(app, frames);
        if (test_asset_tray) asset_tray_smoke.input(app, frames);
        if (test_budget_overlay) budget_overlay_smoke.input(app, frames);
        if (test_checks) checks_smoke.input(app, frames);
        if (test_asset_tools) asset_smoke.input(app, frames);
        if (test_batch_import) batch_smoke.input(app, frames);
        if (test_navigation) navigation_smoke.input(app, frames);
        if (smoke && argc < 4)
            interactions.input(app, frames);
        if (test_animation)
            animation_smoke.input(app, frames);
        ImGui::NewFrame();
        if (test_reviewed_build) app.page = 2;
        if (test_receipts && app.tab()) {
            app.page = 3;
            app.tab()->optimize_mode = 3;
        }
        app.frame();
        if (test_export_checks && !export_checks_smoke.check(app, frames)) { rc = 1; app.running = false; }
        if (test_background && !background_smoke.check(app, frames)) { rc = 1; app.running = false; }
        if (test_floor_library && !floor_library_smoke.check(app, frames)) { rc = 1; app.running = false; }
        else if (test_floors && !test_floor_library && !floor_smoke.check(app, frames)) { rc = 1; app.running = false; }
        if (test_layout && !layout_smoke.check(app, frames)) { rc = 1; app.running = false; }
        if (test_help_share && !help_share_smoke.check(app, frames)) { rc = 1; app.running = false; }
        if (test_camera_checks && !camera_checks_smoke.check(app, frames)) { rc = 1; app.running = false; }
        if (test_stage_editing && !stage_editing_smoke.check(app, frames)) { rc = 1; app.running = false; }
        if (test_asset_tray && !asset_tray_smoke.check(app, frames)) { rc = 1; app.running = false; }
        if (test_budget_overlay && !budget_overlay_smoke.check(app, frames)) { rc = 1; app.running = false; }
        if (test_checks && !checks_smoke.check(app, frames)) { rc = 1; app.running = false; }
        if (test_batch_import && !batch_smoke.check(app, frames)) { rc = 1; app.running = false; }
        if (test_asset_tools && !asset_smoke.check(app, frames)) { rc = 1; app.running = false; }
        if (test_navigation && !navigation_smoke.check(app, frames)) {
            rc = 1; app.running = false;
        }
        if (smoke && argc < 4 && !interactions.check(app, frames)) {
            rc = 1;
            app.running = false;
        }
        if (test_animation_library && app.tab() &&
            ((frames == 11 && !app.tab()->animation_library_open) ||
             (frames == 17 && app.tab()->animation_library_open))) {
            std::fprintf(stderr, "IMG picker open/close smoke failed at frame %d.\n", frames);
            rc = 1; app.running = false;
        }
        if (test_animation && !animation_smoke.check(app, frames)) {
            std::fprintf(stderr, "Animation UI smoke failed at frame %d.\n", frames);
            rc = 1;
            app.running = false;
        }
        ImGui::Render();
        SDL_SetRenderDrawColor(app.renderer, 17, 20, 25, 255);
        SDL_RenderClear(app.renderer);
        ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), app.renderer);
        if (smoke && (frames == 3 || frames == 7 || frames == 11 || frames == 31 ||
                      (test_floor_library && frames == 27) ||
                      ((test_animation || test_review) && frames == 23) ||
                      ((test_asset_tools || test_batch_import || test_help_share || test_compare) && (frames == 13 || frames == 19 || frames == 23)))) {
            int w, h;
            SDL_GetRendererOutputSize(app.renderer, &w, &h);
            std::vector<uint8_t> rgba((size_t)w * h * 4);
            std::string name = test_library_runner ? ("library-runner-" + std::to_string(frames) + ".png") : test_library_audit ? ("library-audit-" + std::to_string(frames) + ".png") : test_batch_import ? ("batch-" + std::to_string(frames) + ".png") : test_asset_tools ? ("asset-tools-" + std::to_string(frames) + ".png") : test_compare ? ("compare-" + std::to_string(frames) + ".png") : test_groups ? ("groups-" + std::to_string(frames) + ".png") : test_actors ? ("actors-" + std::to_string(frames) + ".png") : test_review ? (frames == 7 ? "savings-map.png" : frames == 11 ? "stage-comparison.png" : frames == 23 ? "rom-receipt.png" : frames == 31 ? "rom-comparison.png" : "review.png")
                               : frames == 3     ? "stage.png"
                               : frames == 7   ? "compact.png"
                               : frames == 11  ? "assets.png"
                               : frames == 23  ? "animation.png"
                               : frames == 27  ? "floor-libraries.png"
                               : test_animation_analysis ? "animation-analysis.png"
                               : test_visibility ? "visibility.png"
                               : test_art_audit ? "art-audit.png"
                               : test_palettes ? "palettes.png"
                               : test_optimize ? "optimize.png"
                               : test_pattern  ? "pattern.png"
                                               : "game-export.png";
            auto path = (fs::u8path(app.smoke_dir) / name).u8string();
            if (SDL_RenderReadPixels(app.renderer, nullptr, SDL_PIXELFORMAT_ABGR8888, rgba.data(),
                                     w * 4) != 0 ||
                !stbi_write_png(path.c_str(), w, h, 4, rgba.data(), w * 4))
                rc = 1;
        }
        SDL_RenderPresent(app.renderer);
        if (smoke) {
            if (test_animation_analysis && app.tab()) {
                auto &t = *app.tab();
                if (t.animation_analysis_job.valid()) {
                    if (std::chrono::steady_clock::now() > optimize_deadline) { rc = 1; app.running = false; }
                    SDL_Delay(10); continue;
                }
                if (!t.animation_analysis || !t.animation_analysis->error.empty()) {
                    std::fprintf(stderr, "Animation analysis failed: %s\n", t.animation_analysis ? t.animation_analysis->error.c_str() : "missing result");
                    rc = 1; app.running = false;
                }
                if (test_animation_library && t.animation_analysis && t.animation_analysis->error.empty() &&
                    (!t.animation_analysis->source.manual_sequence ||
                     t.animation_analysis->source.frame_ticks != 7 ||
                     t.animation_analysis->source.sequence.size() != 7 ||
                     t.animation.manual_sequence)) {
                    std::fprintf(stderr, "Manual IMG analysis changed the runtime overlay or preview contract.\n");
                    rc = 1; app.running = false;
                }
                if (frames == 8) t.animation_alternative = 1;
                if (frames == 18) { t.animation_alternative = 2; t.animation_analysis_play = false; t.animation_analysis_step = 5; }
                if (frames == 24) t.animation_alternative = 3;
                if (frames == 28) { t.animation_alternative = 4; t.animation_piece_outlines = true; }
            }
            if (test_visibility && app.tab()) {
                auto &t = *app.tab();
                if (t.visibility_job.valid()) {
                    if (std::chrono::steady_clock::now() > optimize_deadline) { rc = 1; app.running = false; }
                    SDL_Delay(10); continue;
                }
                if (!t.visibility_plan || !t.visibility_plan->analyzed) {
                    std::fprintf(stderr, "Visibility UI failed: %s\n", t.visibility_plan ? t.visibility_plan->error.c_str() : "no result");
                    rc = 1; app.running = false;
                }
                if (frames == 8) t.visibility_choice = 0;
                if (frames == 18) {
                    t.compare_visibility = true; t.compare_pattern = false; t.compare_open = true;
                    t.compare_camera = {4, 2};
                }
            }
            if (test_art_audit && app.tab()) {
                auto &t = *app.tab();
                if (t.audit_job.valid()) {
                    if (std::chrono::steady_clock::now() > optimize_deadline) { rc = 1; app.running = false; }
                    SDL_Delay(10); continue;
                }
                if (!t.art_audit || !t.art_audit->error.empty()) {
                    std::fprintf(stderr, "Art audit failed: %s\n", t.art_audit ? t.art_audit->error.c_str() : "no result");
                    rc = 1; app.running = false;
                }
                if (frames == 8) { t.audit_unplaced_only = false; t.audit_choice = 0; }
            }
            if (test_review && app.tab() && app.tab()->receipt_job.valid()) {
                if (std::chrono::steady_clock::now() > optimize_deadline) { rc = 1; app.running = false; }
                SDL_Delay(10); continue;
            }
            if (test_pattern && app.tab() && (app.tab()->pattern_job.valid() || app.tab()->pattern_search_job.valid())) {
                if (std::chrono::steady_clock::now() > optimize_deadline) {
                    rc = 1;
                    app.running = false;
                }
                SDL_Delay(10);
                continue;
            }
            if (test_pattern && (!app.tab() || !app.tab()->pattern_plan || !app.tab()->pattern_plan->valid)) {
                std::fprintf(stderr, "Pattern UI did not produce a valid proposal.\n");
                rc = 1;
                app.running = false;
            }
            if (test_optimize && app.tab() && app.tab()->optimize_job.valid()) {
                if (std::chrono::steady_clock::now() > optimize_deadline) {
                    app.tab()->optimize_progress->cancel = true;
                    rc = 1;
                    app.running = false;
                }
                SDL_Delay(10);
                continue;
            }
            if (test_optimize &&
                (!app.tab() || !app.tab()->optimize_plan || !app.tab()->optimize_plan->verified)) {
                std::fprintf(stderr, "Optimizer UI did not produce a verified proposal.\n");
                rc = 1;
                app.running = false;
            }
            if (test_subframes && app.tab() && app.tab()->optimize_plan &&
                app.tab()->optimize_plan->options.source_image !=
                    app.tab()->document.state().assets->data.images.front().idx) {
                std::fprintf(stderr, "Subframe UI lost the selected artwork scope.\n");
                rc = 1;
                app.running = false;
            }
            if (test_palettes &&
                (!app.tab() || !app.tab()->palette_plan || !app.tab()->palette_plan->verified ||
                 app.tab()->palette_plan->merges.size() != 1)) {
                std::fprintf(stderr, "Palette consolidation UI did not retain its verified review.\n");
                rc = 1;
                app.running = false;
            }
            frames++;
            if (test_library_audit) {
                if (frames == 5) app.library_audit_selected = 0;
                if (frames == 8 && (app.library_audit.rows.empty() || app.library_audit_selected != 0 ||
                                    !app.library_audit_open || app.library_audit.best_total <= 0)) {
                    std::fprintf(stderr, "Library audit UI did not retain its report and selected evidence row.\n");
                    rc = 1; app.running = false;
                }
            }
            if (test_actors && app.tab()) {
                auto &t = *app.tab();
                if (frames == 2) actors_real = t.actors_loaded;
                bool real = actors_real;
                if (frames == 2) {
                    if (!real) {
                        // Demo: a free actor with unresolvable art exercises placeholders and save.
                        t.actors_path = (fs::u8path(app.smoke_dir) / "DEMO.runtime.json").u8string();
                        RuntimeActor a; a.name = "smoke_actor"; a.x = 120; a.y = 60; a.delay_min_ticks = 300;
                        a.source_object = 0; a.replace_source = true;
                        a.frames = {{"NOSUCH1"}, {"NOSUCH2"}};
                        t.actors.actors = {a}; t.actor_selected = 0; t.actors_dirty = true;
                    }
                    t.actors_open = true;
                }
                if (frames == 5) { t.actors_simulate = true; t.actor_ticks = 600; t.actors_playing = false; }
                if (frames == 6) { t.actors_onion = true; t.actors_isolate = true; t.actor_onion_alpha = .35f; }
                if (frames == 8) {
                    bool ok = !t.actors.actors.empty() && t.actor_art;
                    if (ok && real) ok = !t.actor_art->frames.empty();
                    if (ok && !real) ok = t.actor_art->missing.size() == 2;
                    size_t visible = 0;
                    for (size_t i = 0; i < t.actors.actors.size(); ++i)
                        visible += actor_pose(t.actors, i, 600, true).visible;
                    auto replaced = actor_replaced_sources(t.actors, 600, true, t.document.state().objects.size());
                    if (!ok || !visible || !app.actors_visible(t) ||
                        (!real && (replaced.size() != 1 || replaced[0] != 0))) {
                        std::fprintf(stderr, "Runtime actors did not load art or pose (%zu visible): %s\n", visible, t.actors_status.c_str());
                        rc = 1; app.running = false;
                    }
                    // Edit, undo and redo through the window's history.
                    int x = t.actors.actors[0].x;
                    auto before = t.actors; t.actors.actors[0].x += 10;
                    app.actors_changed(t, before); app.actors_settle(t, true);
                    app.actors_step(t, false); bool undone = t.actors.actors[0].x == x;
                    app.actors_step(t, true); bool redone = t.actors.actors[0].x == x + 10;
                    if (!undone || !redone || !t.actors_dirty) {
                        std::fprintf(stderr, "Runtime actor undo/redo failed.\n"); rc = 1; app.running = false;
                    }
                    if (!real) {
                        auto expected = write_runtime_actors(t.actors);
                        if (!app.save_runtime_actors(t)) { std::fprintf(stderr, "%s\n", t.actors_status.c_str()); rc = 1; app.running = false; }
                        std::ifstream in(fs::u8path(t.actors_path), std::ios::binary); std::stringstream saved; saved << in.rdbuf();
                        if (saved.str() != expected || t.actors_dirty) { std::fprintf(stderr, "Sidecar save did not match.\n"); rc = 1; app.running = false; }
                    } else {
                        app.actors_step(t, false); t.actors_dirty = false; // Leave the real sidecar untouched.
                    }
                }
                if (frames == 10) t.actors_open = false;
                if (frames == 14 && rc == 0)
                    std::fprintf(stderr, "Runtime actors UI: %s sidecar, art, trigger simulation, undo/redo%s passed.\n",
                                 real ? "real" : "demo", real ? "" : " and save");
            }
            if (test_groups && app.tab()) {
                auto &t = *app.tab(); auto &io = ImGui::GetIO();
                io.ConfigInputTrickleEventQueue = false;
                if (frames == 2) {
                    auto scene = t.document.scene();
                    t.selected = {scene[0].id, scene[1].id};
                    app.open_save_group(t);
                }
                if (frames == 4 || frames == 5) io.AddKeyEvent(ImGuiKey_Enter, frames == 4);
                if (frames == 7) {
                    const auto &groups = t.document.state().groups;
                    if (groups.size() != 1 || groups[0].name != "Group 1" || groups[0].items.size() != 2 || ImGui::IsPopupOpen("Save artwork group", ImGuiPopupFlags_AnyPopupId)) {
                        std::fprintf(stderr, "Save group dialog did not save through Enter: %s\n", app.error.c_str());
                        rc = 1; app.running = false;
                    }
                }
                if (frames == 9) { t.group_options.copies = 3; t.group_options.alternate = true; t.group_options.gap = 8; }
                if (frames == 12) {
                    size_t before = t.document.state().objects.size();
                    if (!app.drop_group(t, 0, {300, 160}, t.camera) || t.selected.size() != 6 ||
                        t.document.state().objects.size() != before + 6) {
                        std::fprintf(stderr, "Group drop placed %zu items.\n", t.selected.size());
                        rc = 1; app.running = false;
                    }
                }
                if (frames == 16 && rc == 0)
                    std::fprintf(stderr, "Groups UI: save dialog, groups strip and alternating drop passed.\n");
            }
            if (test_compare && app.tab()) {
                auto &t = *app.tab();
                if (frames == 6) {
                    t.compare_open = true; t.compare_pattern = false; t.compare_camera = t.camera;
                    t.compare.mode = CompareMode::Overlay;
                }
                if (frames == 9) t.compare.mode = CompareMode::Difference;
                if (frames == 12 && (app.compare_diff.key.empty() || app.compare_diff.diff.width != kViewWidth ||
                                     app.compare_diff.diff.compared != uint64_t(kViewWidth) * kViewHeight)) {
                    std::fprintf(stderr, "Stage comparison did not build a camera-view difference.\n");
                    rc = 1; app.running = false;
                }
                if (frames == 14) {
                    // Recolor one opaque pixel of the first artwork and review it as a replacement.
                    t.compare_open = false; t.asset = 0;
                    const auto &bank = *t.document.state().assets;
                    const auto &im = bank.data.images[0];
                    int palette = app.asset_palette(t, 0);
                    ReplacementPixels next; next.ready = true; next.width = im.w; next.height = im.h; next.pixels = im.pix;
                    auto opaque = std::find_if(next.pixels.begin(), next.pixels.end(), [](uint8_t v) { return v != 0; });
                    int count = palette >= 0 ? bank.data.palettes[palette].count : 0;
                    if (opaque == next.pixels.end() || count < 3) {
                        std::fprintf(stderr, "Comparison fixture needs opaque artwork and three colors.\n");
                        rc = 1; app.running = false;
                    } else {
                        *opaque = uint8_t(*opaque % (count - 1) + 1);
                        app.begin_replace_review(t, palette, std::move(next), "smoke-replacement");
                        t.replace_compare.mode = CompareMode::Difference;
                    }
                }
                if (frames == 20) {
                    if (app.replace_diff.diff.changed != 1 || !app.error.empty()) {
                        std::fprintf(stderr, "Replacement difference reported %llu pixels: %s\n",
                                     (unsigned long long)app.replace_diff.diff.changed, app.error.c_str());
                        rc = 1; app.running = false;
                    }
                    t.replace_compare.mode = CompareMode::Wipe;
                }
                if (frames == 24 && rc == 0)
                    std::fprintf(stderr, "Comparison UI: overlay, stage difference and replacement difference passed.\n");
            }
            if (test_review && app.tab()) {
                auto &t = *app.tab();
                if (frames == 5) t.optimize_mode = 2;
                if (frames == 8) { t.optimize_mode = 0; t.compare_open = true; t.compare_camera = t.camera; }
                if (frames == 12) { t.compare_camera.x += 200; t.compare.split = .7f; }
                if (frames == 18) {
                    t.compare_open = false; t.optimize_mode = 3;
                    std::snprintf(t.rom_slot_filter.InputBuf, sizeof t.rom_slot_filter.InputBuf, "MK3CV");
                    t.rom_slot_filter.Build();
                    app.start_receipt(t, t.game_root);
                }
                if (frames == 24) {
                    if (!t.receipt_after || !t.receipt_after->valid) {
                        std::fprintf(stderr, "Receipt UI failed: %s\n", t.receipt_after ? t.receipt_after->error.c_str() : "missing result"); rc = 1;
                    } else t.receipt_before = std::make_unique<RomReceipt>(*t.receipt_after);
                }
            }
            if (test_stage_editing || test_asset_tray || test_budget_overlay) {
                if (frames >= (test_stage_editing || test_asset_tray ? 35 : 30)) app.running = false;
                continue;
            }
            if (frames == 4 && !test_asset_tools && !test_batch_import && !test_checks && !test_camera_checks && !test_help_share && !test_export_checks && !test_floors && !test_layout && !test_background && !test_palettes) {
                SDL_SetWindowSize(app.window, 1000, 720);
                if (app.tab() && !test_navigation)
                    app.tab()->fit = true;
            }
            if (frames == 8 && !test_actors && !test_optimize && !test_pattern && !test_art_audit && !test_visibility && !test_animation_analysis && !test_navigation && !test_checks && !test_camera_checks && !test_help_share && !test_export_checks && !test_floors && !test_layout && !test_background && !test_palettes)
                app.page = 1;
            if (frames == 29 && !test_actors && !test_optimize && !test_pattern && !test_art_audit && !test_visibility && !test_animation_analysis && !test_navigation && !test_checks && !test_camera_checks && !test_help_share && !test_export_checks && !test_floors && !test_layout && !test_background && !test_palettes) {
                app.page = 2;
                if (argc >= 5 && std::string(argv[4]) == "--prepare" && app.tab())
                    app.prepare_game(*app.tab());
            }
            if (frames >= 33)
                app.running = false;
        }
    }
    app.block_textures.clear();
    app.textures.clear();
    app.animation_textures.clear();
    app.floor_textures.clear();
    app.floor_draft_textures.clear();
    app.floor_thumbnails.clear();
    app.animation_analysis_before.clear();
    app.animation_analysis_after.clear();
    app.optimize_before_textures.clear();
    app.optimize_after_textures.clear();
    app.compare_before_textures.clear();
    app.compare_after_textures.clear();
    app.compare_diff.clear();
    for (auto &cache : app.actor_textures) cache.clear();
    app.compare_overlay.clear();
    app.replace_diff.clear();
    app.visibility_textures.clear();
    app.visibility_before_textures.clear();
    editor_project_storage_shutdown();
    ImGui_ImplSDLRenderer2_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(app.renderer);
    SDL_DestroyWindow(app.window);
    SDL_Quit();
    return rc;
}
} // namespace studio
