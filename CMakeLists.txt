cmake_minimum_required(VERSION 3.16)

set(BDDVIEW_DEFAULT_VERSION "1.0.13")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" BDDVIEW_DEFAULT_VERSION LIMIT_COUNT 1)
endif()
string(STRIP "${BDDVIEW_DEFAULT_VERSION}" BDDVIEW_DEFAULT_VERSION)

# Follow VERSION when this cache entry still contains the previous repository
# default. A deliberate -DBDDVIEW_RELEASE_VERSION override remains sticky.
if(NOT DEFINED BDDVIEW_CACHED_DEFAULT_VERSION)
    set(BDDVIEW_CACHED_DEFAULT_VERSION "1.0.13" CACHE INTERNAL
        "previous bddtool repository version" FORCE)
endif()
if(NOT DEFINED BDDVIEW_RELEASE_VERSION OR
   BDDVIEW_RELEASE_VERSION STREQUAL BDDVIEW_CACHED_DEFAULT_VERSION)
    set(BDDVIEW_RELEASE_VERSION "${BDDVIEW_DEFAULT_VERSION}" CACHE STRING
        "bddview application version" FORCE)
else()
    set(BDDVIEW_RELEASE_VERSION "${BDDVIEW_RELEASE_VERSION}" CACHE STRING
        "bddview application version")
endif()
set(BDDVIEW_CACHED_DEFAULT_VERSION "${BDDVIEW_DEFAULT_VERSION}" CACHE INTERNAL
    "previous bddtool repository version" FORCE)
string(STRIP "${BDDVIEW_RELEASE_VERSION}" BDDVIEW_RELEASE_VERSION)
if(NOT BDDVIEW_RELEASE_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+(\\.[0-9]+)?$")
    message(FATAL_ERROR "BDDVIEW_RELEASE_VERSION must be numeric semver, for example 1.0.2")
endif()

project(bddview VERSION "${BDDVIEW_RELEASE_VERSION}" LANGUAGES C CXX)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SDL2 REQUIRED)

# Shared, renderer-independent format and authoring libraries.
add_library(bdd_core STATIC platform/Core/utils/bdd_core.cpp platform/Core/utils/bdd_metadata.cpp platform/Core/utils/img_format.cpp)
target_include_directories(bdd_core PUBLIC platform)
add_library(bdd_studio_document STATIC platform/Core/studio_document.cpp platform/Core/studio_composite.cpp platform/Core/studio_game_export.cpp platform/Core/studio_game_build.cpp platform/Core/studio_cave_export.cpp platform/Core/studio_animation.cpp platform/Core/studio_animation_optimizer.cpp platform/Core/studio_optimizer.cpp platform/Core/studio_rom_receipt.cpp platform/Core/studio_packed_art.cpp platform/Core/studio_runtime_order.cpp platform/Core/studio_art_audit.cpp platform/Core/studio_visibility.cpp)
target_link_libraries(bdd_studio_document PUBLIC bdd_core)
target_sources(bdd_studio_document PRIVATE platform/Core/studio_mk3_layout.cpp)
target_sources(bdd_studio_document PRIVATE platform/Core/studio_palette_adjust.cpp)
target_sources(bdd_studio_document PRIVATE platform/Core/studio_sprite_sheet.cpp)
target_sources(bdd_studio_document PRIVATE platform/Core/studio_tga_export.cpp)
target_sources(bdd_studio_document PRIVATE platform/Core/studio_palette_file.cpp)
target_sources(bdd_studio_document PRIVATE platform/Core/studio_palette_usage.cpp)
target_sources(bdd_studio_document PRIVATE platform/Core/studio_view_compare.cpp)
target_sources(bdd_studio_document PRIVATE platform/Core/studio_groups.cpp)
target_sources(bdd_studio_document PRIVATE platform/Core/studio_runtime_actors.cpp)
target_sources(bdd_studio_document PRIVATE platform/Core/studio_library_audit.cpp)
target_sources(bdd_studio_document PRIVATE platform/Core/studio_recent_files.cpp)
target_sources(bdd_studio_document PRIVATE platform/Core/studio_palette_cycle.cpp)
target_sources(bdd_studio_document PRIVATE platform/Core/studio_image_replace.cpp)
target_sources(bdd_studio_document PRIVATE platform/Core/studio_asset_edit.cpp platform/Core/studio_validation.cpp platform/Core/studio_camera_checks.cpp platform/Core/studio_share.cpp platform/Core/studio_floor.cpp)
target_sources(bdd_studio_document PRIVATE platform/Core/studio_resize.cpp)
if(MSVC)
    target_compile_definitions(bdd_core PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_definitions(bdd_studio_document PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated/Core")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/platform/Core/app_version_resource.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/Core/app_version_resource.h"
    @ONLY
)

if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/platform/bddview.rc")
    set(BDDVIEW_RC platform/bddview.rc)
endif()

add_executable(bddview
    bddview.cpp
    platform/UI/studio/studio_app.cpp
    platform/UI/studio/studio_runtime_adapter.cpp
    platform/UI/studio/studio_export_smoke.cpp
    platform/bg_editor.cpp
    platform/Core/utils/app_diagnostics.cpp
    platform/Core/mk2_shared_paths.cpp
    platform/Core/bdd_metadata_editor.cpp
    platform/Core/utils/command_utils.cpp
    platform/Core/editor_bridge.cpp
    platform/Core/editor_commands.cpp
    platform/Core/editor_project_globals.cpp
    platform/Core/editor_project_storage.cpp
    platform/Core/image_lookup.cpp
    platform/Core/image_processing.cpp
    platform/Core/import_export.cpp
    platform/Core/mk2_analysis.cpp
    platform/Core/mk2_assembly_export.cpp
    platform/Core/project_header.cpp
    platform/Core/utils/path_utils.cpp
    platform/Core/project_snapshot.cpp
    platform/Core/recent_files.cpp
    platform/Core/stage_path_utils.cpp
    platform/Core/zip_writer.cpp
    platform/libs/stb_impl.cpp
    platform/Core/test_projects.cpp
    platform/Core/tga_import.cpp
    platform/Core/viewer_test_levels.cpp
    platform/Core/viewer_geometry.cpp
    platform/Core/viewer_cli_commands.cpp
    platform/Core/viewer_load.cpp
    platform/Core/viewer_save.cpp
    platform/Core/viewer_stage_io.cpp
    platform/Core/world_module_utils.cpp
    platform/UI/overlays/alignment_doctor_overlay.cpp
    platform/UI/assets/app_icon.cpp
    platform/UI/app/autosave.cpp
    platform/UI/panels/block_editor.cpp
    platform/UI/dialogs/background_picker.cpp
    platform/UI/view/canvas_scrollbars.cpp
    platform/UI/panels/checkpoints_panel.cpp
    platform/UI/actions/clipboard.cpp
    platform/UI/panels/document_tabs.cpp
    platform/UI/panels/empty_canvas_hint.cpp
    platform/UI/app/editor_command_processor.cpp
    platform/UI/app/editor_events.cpp
    platform/UI/app/editor_lifecycle.cpp
    platform/UI/app/editor_render.cpp
    platform/UI/actions/export_viewport.cpp
    platform/UI/app/PanelManager.cpp
    platform/UI/app/settings.cpp
    platform/UI/app/stage_open.cpp
    platform/UI/panels/gc_panel.cpp
    platform/UI/view/game_view_controls.cpp
    platform/UI/overlays/game_view_overlay.cpp
    platform/UI/dialogs/grid_settings.cpp
    platform/UI/panels/group_bpp_reducer_panel.cpp
    platform/UI/assets/image_asset_helpers.cpp
    platform/UI/assets/image_draw_helpers.cpp
    platform/UI/dialogs/image_index_editor.cpp
    platform/UI/panels/image_list.cpp
    platform/UI/dialogs/info_dialogs.cpp
    platform/UI/dialogs/img_import_picker.cpp
    platform/UI/panels/layers_panel.cpp
    platform/UI/panels/menu_bar.cpp
    platform/UI/panels/minimap.cpp
    platform/UI/tools/mk2_asset_tools.cpp
    platform/UI/tools/mk2_authoring_tools.cpp
    platform/UI/tools/mk2_auto_repair_suggestions.cpp
    platform/UI/tools/mk2_budget_relief_suggestions.cpp
    platform/UI/tools/mk2_camera_bookmarks.cpp
    platform/UI/tools/mk2_danger_palette_designer.cpp
    platform/UI/tools/mk2_duplicate_mirror_finder.cpp
    platform/UI/tools/mk2_image_cleanup_tools.cpp
    platform/UI/tools/mk2_import_workspace_tools.cpp
    platform/UI/tools/mk2_integration_summary.cpp
    platform/UI/tools/mk2_layer_stack_inspector.cpp
    platform/UI/tools/mk2_layer_presets.cpp
    platform/UI/tools/mk2_level_start_helper_tool.cpp
    platform/UI/tools/mk2_load2_doctor_tool.cpp
    platform/UI/tools/mk2_lod_stale_warning.cpp
    platform/UI/tools/mk2_mirrored_asset_tool.cpp
    platform/UI/tools/mk2_one_click_validation_run.cpp
    platform/UI/tools/mk2_palette_animation_tools.cpp
    platform/UI/tools/mk2_palette_sync_prompt.cpp
    platform/UI/tools/mk2_palette_usage_optimizer.cpp
    platform/UI/tools/mk2_pan_coverage_scanner.cpp
    platform/UI/tools/mk2_project_seed_tools.cpp
    platform/UI/tools/mk2_simple_level_dialog.cpp
    platform/UI/tools/mk2_smart_palette_grouper.cpp
    platform/UI/tools/mk2_preview_diff_tool.cpp
    platform/UI/tools/mk2_quick_tile_tools.cpp
    platform/UI/tools/mk2_rom_space_reclaim.cpp
    platform/UI/tools/mk2_runtime_extras_backend.cpp
    platform/UI/tools/mk2_runtime_extras_overlay.cpp
    platform/UI/tools/mk2_runtime_extras_tool.cpp
    platform/UI/tools/mk2_runtime_lod_import.cpp
    platform/UI/tools/mk2_runtime_actor_tool.cpp
    platform/UI/tools/mk2_safe_dedup_assistant.cpp
    platform/UI/tools/mk2_selected_bpp_reducer_tool.cpp
    platform/UI/tools/mk2_stage_handoff_tools.cpp
    platform/UI/tools/mk2_stage_config.cpp
    platform/UI/tools/mk2_wedge_risk_tool.cpp
    platform/UI/tools/mk2_stage_recipe_manifest.cpp
    platform/UI/tools/mk2_stage_fx_builder_tool.cpp
    platform/UI/tools/mk2_stage_layer_role_editor.cpp
    platform/UI/tools/mk2_stage_preview_dashboard.cpp
    platform/UI/tools/mk2_stage_readiness_gate.cpp
    platform/UI/tools/mk2_stage_wiring_check.cpp
    platform/UI/tools/mk2_stage_repair_mode.cpp
    platform/UI/tools/mk2_stage_start_camera_tool.cpp
    platform/UI/tools/mk2_template_wizard_tool.cpp
    platform/UI/tools/mk2_transparency_advisor.cpp
    platform/UI/tools/mk2_visual_diagnostics.cpp
    platform/UI/tools/mk2_workflow.cpp
    platform/UI/tools/stage_share_bundle.cpp
    platform/UI/tools/stage_share_media.cpp
    platform/UI/tools/mk2_workspace_import.cpp
    platform/UI/overlays/module_bounds_overlay.cpp
    platform/UI/actions/module_runtime_promote.cpp
    platform/UI/panels/modules_panel.cpp
    platform/UI/view/navigation.cpp
    platform/UI/dialogs/native_file_dialogs.cpp
    platform/UI/dialogs/new_project_dialog.cpp
    platform/UI/actions/object_actions.cpp
    platform/UI/panels/object_list.cpp
    platform/UI/actions/object_position_undo.cpp
    platform/UI/panels/pal_anim_panel.cpp
    platform/UI/actions/palette_actions.cpp
    platform/UI/tools/palette_blend_merge_tool.cpp
    platform/UI/tools/palette_color_tools.cpp
    platform/UI/panels/palette_editor.cpp
    platform/UI/widgets/path_field.cpp
    platform/UI/dialogs/preferences_panel.cpp
    platform/UI/assets/preview_image_file.cpp
    platform/UI/panels/properties_panel.cpp
    platform/UI/dialogs/quit_dialog.cpp
    platform/UI/dialogs/reference_settings.cpp
    platform/UI/view/right_panel_layout.cpp
    platform/UI/view/right_sidebar.cpp
    platform/UI/panels/right_rail_panels.cpp
    platform/UI/dialogs/save_error_popup.cpp
    platform/UI/actions/selection_helpers.cpp
    platform/UI/actions/stage_command_clipboard.cpp
    platform/UI/app/save_project.cpp
    platform/UI/overlays/sdl_alignment_guides.cpp
    platform/UI/sdl/sdl_object_picker.cpp
    platform/UI/sdl/sdl_path_input.cpp
    platform/UI/overlays/sdl_reference_overlay.cpp
    platform/UI/sdl/sdl_save_popup.cpp
    platform/UI/sdl/sdl_stage_open.cpp
    platform/UI/sdl/sdl_tga_file_dialog.cpp
    platform/UI/sdl/sdl_selection_rect.cpp
    platform/UI/sdl/sdl_tooltip.cpp
    platform/UI/overlays/sdl_view_hud.cpp
    platform/UI/overlays/sdl_world_grid_overlay.cpp
    platform/UI/overlays/sdl_world_markers.cpp
    platform/UI/sdl/sdl_world_objects.cpp
    platform/UI/panels/split_object_dialog.cpp
    platform/UI/panels/sprite_resize_dialog.cpp
    platform/UI/tools/small_artifact_finder.cpp
    platform/UI/sdl/sdl_bitmap_font.cpp
    platform/UI/sdl/sdl_drop_file.cpp
    platform/UI/sdl/sdl_image_grid_view.cpp
    platform/UI/sdl/sdl_keyboard_actions.cpp
    platform/UI/sdl/sdl_mouse_interaction.cpp
    platform/UI/sdl/sdl_mouse_wheel.cpp
    platform/UI/sdl/sdl_object_drag_autopan.cpp
    platform/UI/view/stage_overview.cpp
    platform/UI/view/status_bar.cpp
    platform/UI/panels/stats_panels.cpp
    platform/UI/dialogs/tile_fill_dialog.cpp
    platform/UI/panels/tile_preview.cpp
    platform/UI/panels/toolbar.cpp
    platform/UI/assets/texture_cache.cpp
    platform/UI/view/toast_notifications.cpp
    platform/UI/panels/undo_history_panel.cpp
    platform/UI/panels/debug_info_panel.cpp
    platform/UI/panels/workspace_panels.cpp
    platform/UI/dialogs/unsaved_action_dialog.cpp
    platform/UI/dialogs/verify_dialog.cpp
    platform/UI/view/welcome_screen.cpp
    platform/UI/overlays/world_context_overlay.cpp
    platform/UI/overlays/world_game_rect_overlay.cpp
    platform/UI/overlays/world_object_overlays.cpp
    platform/UI/view/world_view_helpers.cpp
    platform/undo_manager.cpp
    imgui/imgui.cpp
    imgui/imgui_draw.cpp
    imgui/imgui_tables.cpp
    imgui/imgui_widgets.cpp
    imgui/backends/imgui_impl_sdl2.cpp
    imgui/backends/imgui_impl_sdlrenderer2.cpp
    ${BDDVIEW_RC}
)

target_include_directories(bddview PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}/generated"
    platform
    imgui
    imgui/backends
)

target_compile_definitions(bddview PRIVATE BDDVIEW_VERSION="${PROJECT_VERSION}")
target_link_libraries(bddview PRIVATE bdd_studio_document)

if(TARGET SDL2::SDL2)
    target_link_libraries(bddview PRIVATE SDL2::SDL2)
else()
    target_include_directories(bddview PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(bddview PRIVATE ${SDL2_LIBRARIES})
endif()

if(TARGET SDL2::SDL2main)
    target_link_libraries(bddview PRIVATE SDL2::SDL2main)
endif()

if(MSVC)
    target_compile_options(bddview PRIVATE /W3)
    target_compile_definitions(bddview PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

if(WIN32)
    set_target_properties(bddview PROPERTIES WIN32_EXECUTABLE TRUE)
    add_custom_command(TARGET bddview POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:bddview>
            $<TARGET_FILE_DIR:bddview>
        COMMAND_EXPAND_LISTS
        VERBATIM
    )
endif()

if(NOT MSVC)
    target_compile_options(bddview PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Copy bundled runtime assets next to the exe
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/platform/assets/MaterialSymbolsSharp-Regular.ttf")
    add_custom_command(TARGET bddview POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:bddview>/assets"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/platform/assets/MaterialSymbolsSharp-Regular.ttf"
            "$<TARGET_FILE_DIR:bddview>/assets/MaterialSymbolsSharp-Regular.ttf"
        VERBATIM
    )
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/appicon.png")
    add_custom_command(TARGET bddview POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:bddview>/assets"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/appicon.png"
            "$<TARGET_FILE_DIR:bddview>/assets/appicon.png"
        VERBATIM
    )
endif()

if(APPLE)
    set_target_properties(bddview PROPERTIES
        BUILD_RPATH "@executable_path/../Frameworks"
        INSTALL_RPATH "@executable_path/../Frameworks"
    )
endif()

# ── bddtool: headless CLI (no SDL, no ImGui) ──────────────────────────
add_executable(bddtool platform/bddtool_cli.cpp)
target_link_libraries(bddtool PRIVATE bdd_core)
target_include_directories(bddtool PRIVATE platform)
if(MSVC)
    target_compile_options(bddtool PRIVATE /W3)
    target_compile_definitions(bddtool PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(bddtool PRIVATE -Wall -Wextra)
endif()

include(CTest)
add_executable(bdd_rom_verify platform/studio_rom_verify.cpp)
target_link_libraries(bdd_rom_verify PRIVATE bdd_studio_document)
add_dependencies(bddview bdd_rom_verify)
add_custom_target(studio_build_adapter ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:bdd_rom_verify>/verified_build"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/reviewed_stage_build.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/preserve_stage_pixels.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/verify_static_stage_packing.py"
        "$<TARGET_FILE_DIR:bdd_rom_verify>/verified_build"
)
add_dependencies(bddview studio_build_adapter)
add_executable(studio_savings_audit tools/studio_savings_audit.cpp)
target_link_libraries(studio_savings_audit PRIVATE bdd_studio_document)
add_custom_target(studio_library_audit_adapter ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:studio_savings_audit>/tools"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/audit_bdd_library.py"
        "$<TARGET_FILE_DIR:studio_savings_audit>/tools/audit_bdd_library.py"
)
add_dependencies(bddview studio_savings_audit studio_library_audit_adapter)
if(BUILD_TESTING)
    add_executable(studio_runtime_actors_tests tests/studio_runtime_actors_tests.cpp)
    target_link_libraries(studio_runtime_actors_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_runtime_actors COMMAND studio_runtime_actors_tests)
    add_executable(studio_library_audit_tests tests/studio_library_audit_tests.cpp)
    target_link_libraries(studio_library_audit_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_library_audit COMMAND studio_library_audit_tests "${CMAKE_CURRENT_BINARY_DIR}/studio-library-audit-data")
    add_executable(studio_recent_files_tests tests/studio_recent_files_tests.cpp)
    target_link_libraries(studio_recent_files_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_recent_files COMMAND studio_recent_files_tests "${CMAKE_CURRENT_BINARY_DIR}/studio-recent-files-data")
    add_executable(studio_palette_cycle_tests tests/studio_palette_cycle_tests.cpp)
    target_link_libraries(studio_palette_cycle_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_palette_cycle COMMAND studio_palette_cycle_tests)
    add_executable(studio_groups_tests tests/studio_groups_tests.cpp)
    target_link_libraries(studio_groups_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_groups COMMAND studio_groups_tests)
    add_executable(studio_view_compare_tests tests/studio_view_compare_tests.cpp)
    target_link_libraries(studio_view_compare_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_view_compare COMMAND studio_view_compare_tests)
    add_executable(studio_palette_usage_tests tests/studio_palette_usage_tests.cpp)
    target_link_libraries(studio_palette_usage_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_palette_usage COMMAND studio_palette_usage_tests)
    add_executable(studio_arrange_tests tests/studio_arrange_tests.cpp)
    target_link_libraries(studio_arrange_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_arrange COMMAND studio_arrange_tests)
    add_executable(studio_image_replace_tests tests/studio_image_replace_tests.cpp)
    target_link_libraries(studio_image_replace_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_image_replace COMMAND studio_image_replace_tests)
    add_executable(studio_palette_file_tests tests/studio_palette_file_tests.cpp)
    target_link_libraries(studio_palette_file_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_palette_file COMMAND studio_palette_file_tests)
    add_executable(studio_tga_export_tests tests/studio_tga_export_tests.cpp)
    target_link_libraries(studio_tga_export_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_tga_export COMMAND studio_tga_export_tests)
    add_executable(studio_sprite_sheet_tests tests/studio_sprite_sheet_tests.cpp)
    target_link_libraries(studio_sprite_sheet_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_sprite_sheet COMMAND studio_sprite_sheet_tests)
    add_executable(studio_palette_adjust_tests tests/studio_palette_adjust_tests.cpp)
    target_link_libraries(studio_palette_adjust_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_palette_adjust COMMAND studio_palette_adjust_tests)
    add_executable(studio_composite_tests tests/studio_composite_tests.cpp)
    target_link_libraries(studio_composite_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_composite COMMAND studio_composite_tests)
    add_executable(studio_share_tests tests/studio_share_tests.cpp platform/Core/zip_writer.cpp platform/libs/stb_impl.cpp)
    target_link_libraries(studio_share_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_share COMMAND studio_share_tests "${CMAKE_CURRENT_BINARY_DIR}/studio-share-test-data")
    add_executable(studio_camera_checks_tests tests/studio_camera_checks_tests.cpp)
    target_link_libraries(studio_camera_checks_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_camera_checks COMMAND studio_camera_checks_tests)
    add_executable(studio_document_tests tests/studio_document_tests.cpp)
    target_link_libraries(studio_document_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_document COMMAND studio_document_tests "${CMAKE_CURRENT_BINARY_DIR}/studio-test-data")
    add_executable(studio_game_export_tests tests/studio_game_export_tests.cpp)
    target_link_libraries(studio_game_export_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_game_export COMMAND studio_game_export_tests "${CMAKE_CURRENT_BINARY_DIR}/studio-export-test-data")
    add_test(NAME studio_runtime_export COMMAND bddview --studio-export-smoke "${CMAKE_CURRENT_BINARY_DIR}/studio-runtime-test-data")
    add_executable(studio_animation_optimizer_tests tests/studio_animation_optimizer_tests.cpp)
    target_link_libraries(studio_animation_optimizer_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_animation_optimizer COMMAND studio_animation_optimizer_tests)
    add_executable(studio_animation_tests tests/studio_animation_tests.cpp)
    add_executable(studio_floor_tests tests/studio_floor_tests.cpp)
    add_executable(studio_mk3_layout_tests tests/studio_mk3_layout_tests.cpp)
    target_link_libraries(studio_mk3_layout_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_mk3_layout COMMAND studio_mk3_layout_tests "${CMAKE_CURRENT_BINARY_DIR}/studio-mk3-layout-test-data")
    target_link_libraries(studio_floor_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_floor COMMAND studio_floor_tests "${CMAKE_CURRENT_BINARY_DIR}/studio-floor-test-data")
    target_link_libraries(studio_animation_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_animation COMMAND studio_animation_tests "${CMAKE_CURRENT_BINARY_DIR}/studio-animation-test-data")
    # Manual game integration check: needs private MK3CAVE assets and actual LOAD2 builds.
    add_executable(studio_stage_validation tests/studio_stage_validation.cpp)
    target_link_libraries(studio_stage_validation PRIVATE bdd_studio_document)
    add_executable(studio_validation_candidate tools/studio_validation_candidate.cpp)
    target_link_libraries(studio_validation_candidate PRIVATE bdd_studio_document)
    add_executable(studio_validation_checks_tests tests/studio_validation_checks_tests.cpp)
    target_link_libraries(studio_validation_checks_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_validation_checks COMMAND studio_validation_checks_tests)
    add_executable(studio_runtime_order_tests tests/studio_runtime_order_tests.cpp)
    target_link_libraries(studio_runtime_order_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_runtime_order COMMAND studio_runtime_order_tests "${CMAKE_CURRENT_BINARY_DIR}/studio-runtime-order-data")
    add_executable(studio_cave_export_tests tests/studio_cave_export_tests.cpp)
    target_link_libraries(studio_cave_export_tests PRIVATE bdd_studio_document)
    add_executable(studio_cave_profile_tests tests/studio_cave_profile_tests.cpp)
    target_link_libraries(studio_cave_profile_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_cave_profile COMMAND studio_cave_profile_tests "${CMAKE_CURRENT_BINARY_DIR}/studio-cave-test-data")
    add_executable(studio_optimizer_tests tests/studio_optimizer_tests.cpp)
    target_link_libraries(studio_optimizer_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_optimizer COMMAND studio_optimizer_tests "${CMAKE_CURRENT_BINARY_DIR}/studio-optimizer-test-data")
    add_executable(studio_rom_receipt_tests tests/studio_rom_receipt_tests.cpp)
    target_link_libraries(studio_rom_receipt_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_rom_receipt COMMAND studio_rom_receipt_tests "${CMAKE_CURRENT_BINARY_DIR}/studio-receipt-test-data")
    add_executable(studio_packed_art_tests tests/studio_packed_art_tests.cpp)
    target_link_libraries(studio_packed_art_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_packed_art COMMAND studio_packed_art_tests "${CMAKE_CURRENT_BINARY_DIR}/studio-packed-art-data")
    add_executable(studio_art_audit_tests tests/studio_art_audit_tests.cpp)
    target_link_libraries(studio_art_audit_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_art_audit COMMAND studio_art_audit_tests "${CMAKE_CURRENT_BINARY_DIR}/studio-art-audit-data")
    add_executable(studio_visibility_tests tests/studio_visibility_tests.cpp)
    target_link_libraries(studio_visibility_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_visibility COMMAND studio_visibility_tests "${CMAKE_CURRENT_BINARY_DIR}/studio-visibility-data")
endif()

if(BUILD_TESTING)
    add_executable(studio_field_rules_tests tests/studio_field_rules_tests.cpp)
    target_link_libraries(studio_field_rules_tests PRIVATE bdd_studio_document)
    add_test(NAME studio_field_rules COMMAND studio_field_rules_tests)
endif()
