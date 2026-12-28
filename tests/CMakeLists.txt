# tests/CMakeLists.txt
# Minimal unit-test suite for VisIVO Visual Analytics.
#
# Requirements:
#   Qt::Test, Qt::Core, Qt::Network
#   No VTK, no QtWidgets, no live backend.
#
# Two ways to build:
#   1. As part of the main project (opt-in):
#        cmake -B build -DBUILD_TESTING=ON
#        cmake --build build --target VisIVOTests
#        ctest --test-dir build -V
#   2. Standalone (CI — avoids configuring VTK / Qt-Widgets / libdatachannel):
#        cmake -S tests -B build-tests
#        cmake --build build-tests
#        ctest --test-dir build-tests -V

cmake_minimum_required(VERSION 3.22)

# ── Dual-mode: standalone (CI) vs subdirectory of the main build ────────────
# The suite deliberately links only Qt Core/Network/Test, so it can be
# configured on its own without the heavy VTK / Qt-Widgets / WebRTC stack the
# full application requires. When configured standalone this file becomes the
# top-level project; VISIVO_ROOT then points back at the repository root so the
# `${VISIVO_ROOT}/src/...` source paths keep resolving in both modes.
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(VisIVOTests LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    get_filename_component(VISIVO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
else()
    set(VISIVO_ROOT "${PROJECT_SOURCE_DIR}")
endif()

# The headset pairing defaults header (VrPairingDefaults.h); a no-op when the
# main build already included it.
include(${VISIVO_ROOT}/cmake/VrPairingDefaults.cmake)

include(CTest)
enable_testing()

find_package(Qt6 REQUIRED COMPONENTS Test Core Network Concurrent)

# ── Shared support: BackendClient + DiagnosticsManager ──────────────────────
# Compiled once and reused by every test target that needs backend parsing.
# Does NOT depend on Qt::Widgets, VTK, or any UI component.
add_library(visivo_test_support STATIC
    ${VISIVO_ROOT}/src/app/BackendClient.cpp
    ${VISIVO_ROOT}/src/app/BackendClient_Tasks.cpp
    ${VISIVO_ROOT}/src/app/BackendClient_VrPair.cpp
    ${VISIVO_ROOT}/src/app/BackendClient_CubeLod.cpp
    ${VISIVO_ROOT}/src/app/BackendClient_Products.cpp
    ${VISIVO_ROOT}/src/thirdparty/qrcodegen/qrcodegen.cpp
    ${VISIVO_ROOT}/src/app/BackendUrl.cpp
    ${VISIVO_ROOT}/src/app/QuitWatchdog.cpp
    ${VISIVO_ROOT}/src/auth/OidcPkce.cpp
    ${VISIVO_ROOT}/src/app/LaunchOptions.cpp
    ${VISIVO_ROOT}/src/app/RecentDatasetsManager.cpp
    ${VISIVO_ROOT}/src/app/ClusterProfile.cpp
    ${VISIVO_ROOT}/src/app/ClusterConnection.cpp
    ${VISIVO_ROOT}/src/app/DiagnosticsManager.cpp
    ${VISIVO_ROOT}/src/app/ProductRecipe.cpp
    ${VISIVO_ROOT}/src/app/LassoReplay.cpp
    ${VISIVO_ROOT}/src/app/SharedSelection.cpp
    ${VISIVO_ROOT}/src/app/SofiaSuggest.cpp
    ${VISIVO_ROOT}/src/app/FinderTaskRun.cpp
    ${VISIVO_ROOT}/src/app/UpdateCheck.cpp
    ${VISIVO_ROOT}/src/vlkb/SourceTable.cpp
    ${VISIVO_ROOT}/src/AnalysisParamStore.cpp
    ${VISIVO_ROOT}/src/Settings.cpp
    ${VISIVO_ROOT}/src/skava/BackendRouting.cpp
    ${VISIVO_ROOT}/src/skava/SkavaClient.cpp
    ${VISIVO_ROOT}/src/skava/VoTable.cpp
    ${VISIVO_ROOT}/src/skava/NodeSoda.cpp
    ${VISIVO_ROOT}/src/skava/BrokerClient.cpp
    ${VISIVO_ROOT}/src/vtk/ImageLod.cpp
    ${VISIVO_ROOT}/src/vtk/CubeLodPlan.cpp
    ${VISIVO_ROOT}/src/gui/PvPathGeometry.cpp
    ${VISIVO_ROOT}/src/gui/OrbitPath.cpp
    ${VISIVO_ROOT}/src/gui/MovieEncoder.cpp
    ${VISIVO_ROOT}/src/gui/ParticleFrame.cpp
    ${VISIVO_ROOT}/src/gui/CopilotStatus.cpp
    ${VISIVO_ROOT}/src/gui/CopilotActionRouter.cpp
)
set_target_properties(visivo_test_support PROPERTIES AUTOMOC ON)
target_include_directories(visivo_test_support
    PUBLIC
        ${VISIVO_ROOT}/src
        ${VISIVO_ROOT}/src/app
        ${VISIVO_ROOT}/src/gui
        ${VISIVO_ROOT}/src/skava
        ${VISIVO_ROOT}/src/vtk
        ${PROJECT_BINARY_DIR}      # for generated headers (Version.h etc.)
)
target_link_libraries(visivo_test_support
    PUBLIC
        Qt::Core
        Qt::Network
)

# ── Combined test executable ─────────────────────────────────────────────────
add_executable(VisIVOTests
    main.cpp
    TestBackendClient.h
    test_backendclient.cpp
    TestCatalogueParser.h
    test_catalogue_parser.cpp
    TestBackendRouting.h
    test_backend_routing.cpp
    TestImageLod.h
    test_image_lod.cpp
    TestAnalysisParamStore.h
    test_analysis_param_store.cpp
    TestBackendContract.h
    test_backend_contract.cpp
    TestRemoteSliceCache.h
    test_remote_slice_cache.cpp
    TestCubeLayerPlane.h
    test_cube_layer_plane.cpp
    TestSliceDetailPlan.h
    test_slice_detail_plan.cpp
    TestLinkedWindowRegistry.h
    test_linked_window_registry.cpp
    TestPaneLayout.h
    test_pane_layout.cpp
    TestPaneVariables.h
    test_pane_variables.cpp
    TestPaneFields.h
    test_pane_fields.cpp
    TestSpectrumRow.h
    test_spectrum_row.cpp
    TestResultPlots.h
    test_result_plots.cpp
    TestPaneDebug.h
    test_pane_debug.cpp
    TestWindowGeometry.h
    test_window_geometry.cpp
    TestSharedRows.h
    test_shared_rows.cpp
    TestLinkedCameraSync.h
    test_linked_camera_sync.cpp
    TestSnapshotTimelineSteps.h
    test_snapshot_timeline_steps.cpp
    TestVolumeSeries.h
    test_volume_series.cpp
    TestBrightnessUnitPrefs.h
    test_brightness_unit_prefs.cpp
    TestSpectralUnitConvert.h
    test_spectral_unit_convert.cpp
    TestSpectralStripText.h
    test_spectral_strip_text.cpp
    TestCubeRegionGeom.h
    test_cube_region_geom.cpp
    TestCatalogueCsv.h
    test_catalogue_csv.cpp
    TestFitsHeaderString.h
    test_fits_header_string.cpp
    TestStokesCompanion.h
    test_stokes_companion.cpp
    TestProductOrigin.h
    test_product_origin.cpp
    TestToolResultRecord.h
    test_tool_result_record.cpp
    TestCubeToolGate.h
    test_cube_tool_gate.cpp
    TestCatalogueToolGate.h
    test_catalogue_tool_gate.cpp
    TestCommandGate.h
    TestSaveFitsAs.h
    TestLayerSourceChoice.h
    test_layer_source_choice.cpp
    test_command_gate.cpp
    TestToolClarity.h
    test_tool_clarity.cpp
    test_save_fits_as.cpp
    TestFileSheetPath.h
    test_file_sheet_path.cpp
    TestFieldSelection.h
    test_field_selection.cpp
    TestFieldCardModel.h
    test_field_card_model.cpp
    TestSimulationVolume.h
    TestDisplayFixes.h
    test_display_fixes.cpp
    TestPlutoCartesianView.h
    test_simulation_volume.cpp
    test_pluto_cartesian_view.cpp
    TestPlutoCompanions.h
    test_pluto_companions.cpp
    TestAmrView.h
    test_amr_view.cpp
    TestCubeLodGeometry.h
    test_cube_lod_geometry.cpp
    TestCubeLodPlan.h
    test_cube_lod_plan.cpp
    TestCubeLodGate.h
    test_cube_lod_gate.cpp
    TestCubeLodAssembly.h
    test_cube_lod_assembly.cpp
    TestCubeRenderHint.h
    test_cube_render_hint.cpp
    TestCubeLodAuto.h
    test_cube_lod_auto.cpp
    TestSpectralAxisInfer.h
    test_spectral_axis_infer.cpp
    TestKinematicLevelField.h
    test_kinematic_level_field.cpp
    TestKinematicRings.h
    test_kinematic_rings.cpp
    TestRayVoxelPick.h
    test_ray_voxel_pick.cpp
    TestSedBuilder.h
    test_sed_builder.cpp
    TestSedPlotStyle.h
    test_sed_plot_style.cpp
    TestMolecularLineClient.h
    test_molecular_line_client.cpp
    TestLteCoRequest.h
    test_lte_co_request.cpp
    TestPublicationFigure.h
    test_publication_figure.cpp
    TestAnnotationStyle.h
    test_annotation_style.cpp
    TestVlkbPosString.h
    test_vlkb_pos_string.cpp
    TestVlkbFixes.h
    test_vlkb_fixes.cpp
    TestRecipeReplay.h
    test_recipe_replay.cpp
    TestSkyOverlap.h
    test_sky_overlap.cpp
    TestCatalogueCosmology.h
    test_catalogue_cosmology.cpp
    TestFitsHeaderCard.h
    test_fits_header_card.cpp
    TestViewerModeState.h
    test_viewer_mode_state.cpp
    TestLutEditorPrefs.h
    test_lut_editor_prefs.cpp
    TestRemoteLevels.h
    test_remote_levels.cpp
    TestValueText.h
    test_value_text.cpp
    TestDefaultMask.h
    test_default_mask.cpp
    TestLutHistogram.h
    test_lut_histogram.cpp
    TestLutLogFloor.h
    test_lut_log_floor.cpp
    TestDialogPlacement.h
    test_dialog_placement.cpp
    TestRemoteCameraPreset.h
    test_remote_camera_preset.cpp
    TestPlaneRayPick.h
    test_plane_ray_pick.cpp
    TestCatalogueSelection.h
    test_catalogue_selection.cpp
    TestRemoteRenderQueue.h
    test_remote_render_queue.cpp
    TestRenderSessionCalls.h
    test_render_session_calls.cpp
    ${VISIVO_ROOT}/src/gui/RenderSessionCalls.cpp
    TestRegionFullRes.h
    test_region_full_res.cpp
    TestContourSettings.h
    test_contour_settings.cpp
    TestContourSets.h
    test_contour_sets.cpp
    TestToolParams.h
    test_tool_params.cpp
    TestLiveRegionSpectra.h
    test_live_region_spectra.cpp
    TestRegionModel.h
    test_region_model.cpp
    TestRegionFillMesh.h
    test_region_fill_mesh.cpp
    TestRegionFlux.h
    test_region_flux.cpp
    TestRegionMeasure.h
    test_region_measure.cpp
    TestDatasetName.h
    test_dataset_name.cpp
    TestVbtByteOrder.h
    test_vbt_byte_order.cpp
    TestCubeStatRows.h
    test_cube_stat_rows.cpp
    TestDockRowLayout.h
    test_dock_row_layout.cpp
    TestRecentReopen.h
    test_recent_reopen.cpp
    TestThresholdShare.h
    test_threshold_share.cpp
    TestVolumeOpacityRamp.h
    test_volume_opacity_ramp.cpp
    TestColourBarTicks.h
    TestColourBarLayout.h
    TestCameraFraming.h
    test_camera_framing.cpp
    test_colour_bar_layout.cpp
    TestViewportRefitGate.h
    test_viewport_refit_gate.cpp
    TestIsoLevels.h
    test_iso_levels.cpp
    test_colour_bar_ticks.cpp
    TestSequentialColors.h
    test_sequential_colors.cpp
    TestImageLayerContext.h
    test_image_layer_context.cpp
    TestProductPaneDisplay.h
    test_product_pane_display.cpp
    TestLayerCardGeometry.h
    test_layer_card_geometry.cpp
    TestLayerBlend.h
    test_layer_blend.cpp
    TestLayerSwipe.h
    test_layer_swipe.cpp
    TestImagePanels.h
    test_image_panels.cpp
    TestFieldOverlay.h
    test_field_overlay.cpp
    TestRegionReadout.h
    test_region_readout.cpp
    TestBackendUrlLocality.h
    test_backend_url_locality.cpp
    TestSkavaClient.h
    test_skava_client.cpp
    TestOidcPkce.h
    test_oidc_pkce.cpp
    TestOidcLoginFailure.h
    test_oidc_login_failure.cpp
    TestPvPathGeometry.h
    TestPvDisplay.h
    test_pv_display.cpp
    test_pv_path_geometry.cpp
    TestSliceToolRules.h
    test_slice_tool_rules.cpp
    TestOrbitPath.h
    test_orbit_path.cpp
    TestCubeAxesEdgeOn.h
    test_cube_axes_edge_on.cpp
    TestParticleFrame.h
    test_particle_frame.cpp
    TestRenderExportPlan.h
    test_render_export_plan.cpp
    TestMoviePlan.h
    test_movie_plan.cpp
    TestSeriesMoviePlan.h
    test_series_movie_plan.cpp
    TestMovieExporter.h
    test_movie_exporter.cpp
    TestSimulationMovie.h
    test_simulation_movie.cpp
    TestSnapshotMovieLive.h
    test_snapshot_movie_live.cpp
    ${VISIVO_ROOT}/src/gui/SnapshotMovie.cpp
    ${VISIVO_ROOT}/src/gui/MovieExporter.cpp
    TestProductRecipe.h
    test_product_recipe.cpp
    TestLineFitComponents.h
    test_line_fit_components.cpp
    TestSessionRemoval.h
    test_session_removal.cpp
    TestOverlayTreeRows.h
    test_overlay_tree_rows.cpp
    TestCatalogueOverlays.h
    test_catalogue_overlays.cpp
    TestCatalogueColumns.h
    test_catalogue_columns.cpp
    ${VISIVO_ROOT}/src/gui/CatalogueTableModel.cpp
    TestMeasurementList.h
    test_measurement_list.cpp
    TestArrowGesture.h
    test_arrow_gesture.cpp
    TestOpenSelection.h
    test_open_selection.cpp
    TestLayerSelection.h
    test_layer_selection.cpp
    TestExternalMap.h
    test_external_map.cpp
    TestLinkViewsMessage.h
    test_link_views_message.cpp
    TestMomentRange.h
    test_moment_range.cpp
    TestLassoReplay.h
    test_lasso_replay.cpp
    TestSofiaSuggest.h
    test_sofia_suggest.cpp
    TestUpdateCheck.h
    test_update_check.cpp
    TestSourceTable.h
    test_source_table.cpp
    TestBackendTaskFollow.h
    TestCosmologyTools.h
    test_cosmology_tools.cpp
    TestImageFitRequest.h
    test_image_fit_request.cpp
    test_backend_task_follow.cpp
    TestParticleLightReport.h
    test_particle_light_report.cpp
    TestParticleLayers.h
    test_particle_layers.cpp
    TestDiagnosticsTask.h
    test_diagnostics_task.cpp
    TestParticleProfiles.h
    test_particle_profiles.cpp
    TestSelectionStatistics.h
    test_selection_statistics.cpp
    TestAlmaArchive.h
    test_alma_archive.cpp
    TestMassFunctions.h
    test_mass_functions.cpp
    TestRunLog.h
    test_run_log.cpp
    TestParticleSmooth.h
    test_particle_smooth.cpp
    TestSnapshotState.h
    test_snapshot_state.cpp
    TestParticleTableRule.h
    test_particle_table_rule.cpp
    TestPointTableDisplay.h
    test_point_table_display.cpp
    TestSamp.h
    test_samp.cpp
    ${VISIVO_ROOT}/src/app/SampCallbackServer.cpp
    TestCopilotStatus.h
    test_copilot_status.cpp
    TestCopilotChoice.h
    test_copilot_choice.cpp
    TestProbeSpectrumFetch.h
    test_probe_spectrum_fetch.cpp
    TestSkyHeaderGate.h
    test_sky_header_gate.cpp
    TestWcsAxisTicks.h
    test_wcs_axis_ticks.cpp
    TestBoxAxisTicks.h
    test_box_axis_ticks.cpp
    TestCatalogueReproject.h
    test_catalogue_reproject.cpp
    TestRadioDisplay.h
    test_radio_display.cpp
    TestOpenJobMerge.h
    test_open_job_merge.cpp
    TestTaskQuitDrain.h
    test_task_quit_drain.cpp
    TestQuitWatchdog.h
    test_quit_watchdog.cpp
    TestVelocityLodGeometry.h
    test_velocity_lod_geometry.cpp
    TestSolidSplats.h
    test_solid_splats.cpp
    TestRaytraceViewRules.h
    test_raytrace_view_rules.cpp
    TestSystemQuitRedirect.h
    test_system_quit_redirect.cpp
    TestSupportedFormats.h
    test_supported_formats.cpp
    TestTypedPath.h
    test_typed_path.cpp
    TestFilePreview.h
    test_file_preview.cpp
    TestMissingRoute.h
    test_missing_route.cpp
    TestWorkspaceExportsView.h
    test_workspace_exports_view.cpp
    TestBackendWebrtcEnv.h
    test_backend_webrtc_env.cpp
    ${VISIVO_ROOT}/src/gui/BackendLocality.cpp
    TestBusyFeedback.h
    test_busy_feedback.cpp
    TestVrLink.h
    test_vr_link.cpp
    TestVrPair.h
    test_vr_pair.cpp
    TestSharedSelection.h
    test_shared_selection.cpp
    TestSharedSelectionLink.h
    test_shared_selection_link.cpp
    ${VISIVO_ROOT}/src/app/SharedSelectionLink.cpp
    TestVrHeadsetHub.h
    test_vr_headset_hub.cpp
    ${VISIVO_ROOT}/src/app/HeadsetHubLink.cpp
    TestVrSpectator.h
    test_vr_spectator.cpp
    ${VISIVO_ROOT}/src/app/VrSpectatorFeed.cpp
    TestVrHeadsetApp.h
    test_vr_headset_app.cpp
    ${VISIVO_ROOT}/src/app/VrAppLauncher.cpp
    TestBackendProcessTree.h
    test_backend_process_tree.cpp
    TestClusterConnection.h
    test_cluster_connection.cpp
)
set_target_properties(VisIVOTests PROPERTIES AUTOMOC ON)
target_include_directories(VisIVOTests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}    # find TestBackendClient.h etc.
    ${VISIVO_ROOT}/src
    ${VISIVO_ROOT}/src/app
    ${VISIVO_ROOT}/src/gui
    ${PROJECT_BINARY_DIR}
)
target_link_libraries(VisIVOTests PRIVATE
    visivo_test_support
    Qt::Test
    Qt::Gui          # QColor (the isosurface levels, IsoLevels.h); no window is made
    Qt::Concurrent   # the quit drain's test of a worker waiting on a queued job
)
# Let the contract test locate the shared header manifest in both build layouts.
target_compile_definitions(VisIVOTests PRIVATE
    VISIVO_REPO_ROOT="${VISIVO_ROOT}"
    VISIVO_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
)

# The sky matcher of AstroUtils (issue #522) and the cube window's sky (#741) need
# libwcs and CFITSIO, which the standalone CI configuration does not have: their
# tests are built with the main project only.
if (TARGET visivo_shared_core)
    target_sources(VisIVOTests PRIVATE TestAstroMatch.h test_astro_match.cpp
                                       TestCubeSky.h test_cube_sky.cpp)
    target_link_libraries(VisIVOTests PRIVATE visivo_shared_core)
    # The header-string readers of libwcs (hgets), which TestCubeSky calls directly.
    target_include_directories(VisIVOTests PRIVATE ${VISIVO_ROOT}/src/libwcs)
    target_compile_definitions(VisIVOTests PRIVATE VISIVO_TEST_ASTRO_MATCH)
endif()

# ── CTest registration ───────────────────────────────────────────────────────
# Both test classes live in the same binary; run them all in a single CTest entry.
# Verbose output is opt-in: CTEST_OUTPUT_ON_FAILURE=1  or  ctest -V
add_test(NAME VisIVOUnitTests COMMAND VisIVOTests)

# A process of its own: QCoreApplication::exit() inside it would end the event
# loops of every later test in VisIVOTests (TaskQuitDrain, issue #133).
add_executable(VisIVOQuitExitTest test_quit_exit_main.cpp)
target_include_directories(VisIVOQuitExitTest PRIVATE ${VISIVO_ROOT}/src ${PROJECT_BINARY_DIR})
target_link_libraries(VisIVOQuitExitTest PRIVATE visivo_test_support Qt::Concurrent)
add_test(NAME VisIVOQuitExit COMMAND VisIVOQuitExitTest)
set_tests_properties(VisIVOQuitExit PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
add_test(NAME VisIVOQuitExitGuiFollower COMMAND VisIVOQuitExitTest --gui-follower)
set_tests_properties(VisIVOQuitExitGuiFollower PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
add_test(NAME VisIVOQuitExitRender COMMAND VisIVOQuitExitTest --render)
set_tests_properties(VisIVOQuitExitRender PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
add_test(NAME VisIVOQuitExitRenderAboutToQuit COMMAND VisIVOQuitExitTest --render-about-to-quit)
set_tests_properties(VisIVOQuitExitRenderAboutToQuit PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
add_test(NAME VisIVOQuitExitRenderWhileQuitting COMMAND VisIVOQuitExitTest --render-quitting)
set_tests_properties(VisIVOQuitExitRenderWhileQuitting PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
add_test(NAME VisIVOQuitExitRenderSessions COMMAND VisIVOQuitExitTest --render-sessions)
set_tests_properties(VisIVOQuitExitRenderSessions PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
add_test(NAME VisIVOQuitExitRenderSessionsAboutToQuit
         COMMAND VisIVOQuitExitTest --render-sessions-about-to-quit)
set_tests_properties(VisIVOQuitExitRenderSessionsAboutToQuit PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
add_test(NAME VisIVOQuitExitStalledPool COMMAND VisIVOQuitExitTest --stalled-pool)
set_tests_properties(VisIVOQuitExitStalledPool PROPERTIES TIMEOUT 30
                     PASS_REGULAR_EXPRESSION "stalled in: application teardown")
add_test(NAME VisIVOQuitExitStalledStatic COMMAND VisIVOQuitExitTest --stalled-static)
set_tests_properties(VisIVOQuitExitStalledStatic PROPERTIES TIMEOUT 30
                     PASS_REGULAR_EXPRESSION "stalled in: static destructors")

# ── Widget tests ─────────────────────────────────────────────────────────────
# A process of its own that links QtWidgets (VisIVOTests deliberately does
# not): a window's real form, built by uic with its VTK view stubbed, driven
# with QTest's mouse. Only the base Qt is needed, as for the suite above.
find_package(Qt6 COMPONENTS Widgets)
if (TARGET Qt6::Widgets)
    qt_wrap_ui(VISIVO_WIDGET_TEST_FORMS ${VISIVO_ROOT}/ui/vtkWindowCatalogue3D.ui)
    add_executable(VisIVOSizeSliderDragTest
        test_size_slider_drag.cpp
        ${VISIVO_WIDGET_TEST_FORMS}
    )
    set_target_properties(VisIVOSizeSliderDragTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOSizeSliderDragTest PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/widget_stubs
        ${VISIVO_ROOT}/src/gui
        ${CMAKE_CURRENT_BINARY_DIR}
    )
    target_link_libraries(VisIVOSizeSliderDragTest PRIVATE Qt::Widgets Qt::Test)
    add_test(NAME VisIVOSizeSliderDrag COMMAND VisIVOSizeSliderDragTest)
    set_tests_properties(VisIVOSizeSliderDrag PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    # The picker of Add 2-D Map to Session (issue #584): an accepted dialog's
    # selection reaches the caller.
    add_executable(VisIVOExternalMapPickerTest
        test_external_map_picker.cpp
    )
    set_target_properties(VisIVOExternalMapPickerTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOExternalMapPickerTest PRIVATE ${VISIVO_ROOT}/src/gui)
    target_link_libraries(VisIVOExternalMapPickerTest PRIVATE Qt::Widgets Qt::Test)
    add_test(NAME VisIVOExternalMapPicker COMMAND VisIVOExternalMapPickerTest)
    set_tests_properties(VisIVOExternalMapPicker PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    # The colour picker every viewer uses opens on the current colour (#1114). The fault
    # needs a platform with a native colour panel, so macOS runs it on cocoa (the dialog
    # is never shown); offscreen has none.
    add_executable(VisIVOColourSheetTest
        test_colour_sheet.cpp
    )
    set_target_properties(VisIVOColourSheetTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOColourSheetTest PRIVATE
        ${VISIVO_ROOT}/src/gui ${VISIVO_ROOT}/src)
    target_link_libraries(VisIVOColourSheetTest PRIVATE Qt::Widgets Qt::Test)
    add_test(NAME VisIVOColourSheet COMMAND VisIVOColourSheetTest)
    if (APPLE)
        set_tests_properties(VisIVOColourSheet PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=cocoa" TIMEOUT 60)
    else()
        set_tests_properties(VisIVOColourSheet PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
    endif()

    # The pointer tools are one QActionGroup, and a tool that has run is released (#947).
    add_executable(VisIVOPointerToolGroupTest
        test_pointer_tool_group.cpp
    )
    set_target_properties(VisIVOPointerToolGroupTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOPointerToolGroupTest PRIVATE ${VISIVO_ROOT}/src/gui)
    # The tool tables are read as text (every tool must declare its role).
    target_compile_definitions(VisIVOPointerToolGroupTest PRIVATE
        VISIVO_REPO_ROOT="${VISIVO_ROOT}")
    target_link_libraries(VisIVOPointerToolGroupTest PRIVATE Qt::Widgets Qt::Test)
    add_test(NAME VisIVOPointerToolGroup COMMAND VisIVOPointerToolGroupTest)
    set_tests_properties(VisIVOPointerToolGroup PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    # VTK's default keys stop before a VTK view (issue #1091).
    add_executable(VisIVOViewKeysTest
        test_view_keys.cpp
        ${VISIVO_ROOT}/src/gui/ViewResetKey.cpp
    )
    set_target_properties(VisIVOViewKeysTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOViewKeysTest PRIVATE
        ${VISIVO_ROOT}/src ${VISIVO_ROOT}/src/gui ${VISIVO_ROOT}/src/vtk)
    target_link_libraries(VisIVOViewKeysTest PRIVATE Qt::Widgets Qt::Test)
    add_test(NAME VisIVOViewKeys COMMAND VisIVOViewKeysTest)
    set_tests_properties(VisIVOViewKeys PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    # The inline run strip of every long-running tool (#1011): states, delay, Cancel.
    add_executable(VisIVOToolRunStripTest
        test_tool_run_strip.cpp
        ${VISIVO_ROOT}/src/gui/ToolRunStrip.cpp
        ${VISIVO_ROOT}/src/gui/StatusMessageRoom.cpp
        ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
    )
    set_target_properties(VisIVOToolRunStripTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOToolRunStripTest PRIVATE
        ${VISIVO_ROOT}/src
        ${VISIVO_ROOT}/src/app
        ${VISIVO_ROOT}/src/gui
        ${VISIVO_ROOT}/src/gui/theme
    )
    target_link_libraries(VisIVOToolRunStripTest PRIVATE
        visivo_test_support Qt::Widgets Qt::Svg Qt::Test)
    add_test(NAME VisIVOToolRunStrip COMMAND VisIVOToolRunStripTest)
    set_tests_properties(VisIVOToolRunStrip PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    # A paused busy indicator leaves no line of its own in the status bar (#1013).
    add_executable(VisIVOBusyStatusPauseTest
        test_busy_status_pause.cpp
        ${VISIVO_ROOT}/src/gui/BusyStatus.cpp
    )
    set_target_properties(VisIVOBusyStatusPauseTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOBusyStatusPauseTest PRIVATE ${VISIVO_ROOT}/src/gui)
    target_link_libraries(VisIVOBusyStatusPauseTest PRIVATE Qt::Widgets Qt::Test)
    add_test(NAME VisIVOBusyStatusPause COMMAND VisIVOBusyStatusPauseTest)
    set_tests_properties(VisIVOBusyStatusPause PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    # A failed backend task shows its error in front.
    add_executable(VisIVOTaskFailureBoxTest
        test_task_failure_box.cpp
    )
    set_target_properties(VisIVOTaskFailureBoxTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOTaskFailureBoxTest PRIVATE
        ${VISIVO_ROOT}/src
        ${VISIVO_ROOT}/src/app
        ${VISIVO_ROOT}/src/gui
    )
    target_link_libraries(VisIVOTaskFailureBoxTest PRIVATE
        visivo_test_support Qt::Widgets Qt::Test)
    add_test(NAME VisIVOTaskFailureBox COMMAND VisIVOTaskFailureBoxTest)
    set_tests_properties(VisIVOTaskFailureBox PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    # Temporary status-bar messages keep their room (issue #508).
    add_executable(VisIVOStatusMessageRoomTest
        test_status_message_room.cpp
        ${VISIVO_ROOT}/src/gui/StatusMessageRoom.cpp
    )
    set_target_properties(VisIVOStatusMessageRoomTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOStatusMessageRoomTest PRIVATE ${VISIVO_ROOT}/src/gui)
    target_link_libraries(VisIVOStatusMessageRoomTest PRIVATE Qt::Widgets Qt::Test)
    add_test(NAME VisIVOStatusMessageRoom COMMAND VisIVOStatusMessageRoomTest)
    set_tests_properties(VisIVOStatusMessageRoom PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    # Remove from Session in the Session Data tree (issue #580): the Delete
    # key, the menu entry, the question and what the handler is handed. The
    # tree draws with the application theme, which reads the SVG icons.
    find_package(Qt6 QUIET COMPONENTS Svg)
    if (TARGET Qt6::Svg)
        add_executable(VisIVOSessionTreeRemovalTest
            test_session_tree_removal.cpp
            ${VISIVO_ROOT}/src/gui/SessionDataTree.cpp
            ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
            ${VISIVO_ROOT}/src/app/ProductRegistry.cpp
        )
        set_target_properties(VisIVOSessionTreeRemovalTest PROPERTIES AUTOMOC ON)
        target_include_directories(VisIVOSessionTreeRemovalTest PRIVATE
            ${VISIVO_ROOT}/src
            ${VISIVO_ROOT}/src/app
            ${VISIVO_ROOT}/src/gui
            ${VISIVO_ROOT}/src/gui/theme
        )
        target_link_libraries(VisIVOSessionTreeRemovalTest PRIVATE
            Qt::Widgets Qt::Svg Qt::Test)
        add_test(NAME VisIVOSessionTreeRemoval COMMAND VisIVOSessionTreeRemovalTest)
        set_tests_properties(VisIVOSessionTreeRemoval PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)

        # An Inspector row whose value has several lines takes their height, also when
        # a line shows after the row was sized (the Unit row in the cube window).
        add_executable(VisIVODockRowHeightTest
            test_dock_row_height.cpp
            ${VISIVO_ROOT}/src/gui/theme/DockWidgets.cpp
            ${VISIVO_ROOT}/src/gui/theme/SegmentedToggle.cpp
            ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        )
        set_target_properties(VisIVODockRowHeightTest PROPERTIES AUTOMOC ON)
        target_include_directories(VisIVODockRowHeightTest PRIVATE
            ${VISIVO_ROOT}/src
            ${VISIVO_ROOT}/src/app
            ${VISIVO_ROOT}/src/gui
        )
        target_link_libraries(VisIVODockRowHeightTest PRIVATE
            visivo_test_support Qt::Widgets Qt::Svg Qt::Test)
        add_test(NAME VisIVODockRowHeight COMMAND VisIVODockRowHeightTest)
        set_tests_properties(VisIVODockRowHeight PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

        # Profile Along Path (issue #494): what a deleted path and a removed
        # Session Data row each take with them (plot window, row, arrays).
        add_executable(VisIVOPathPlotBookTest
            test_path_plot_book.cpp
            ${VISIVO_ROOT}/src/app/ProductRegistry.cpp
        )
        set_target_properties(VisIVOPathPlotBookTest PROPERTIES AUTOMOC ON)
        target_include_directories(VisIVOPathPlotBookTest PRIVATE
            ${VISIVO_ROOT}/src
            ${VISIVO_ROOT}/src/app
            ${VISIVO_ROOT}/src/gui
        )
        target_link_libraries(VisIVOPathPlotBookTest PRIVATE Qt::Widgets Qt::Test)
        add_test(NAME VisIVOPathPlotBook COMMAND VisIVOPathPlotBookTest)
        set_tests_properties(VisIVOPathPlotBook PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)

        # A combo popup's disabled choices drawn dimmed, through a style's switch between
        # menu and list popups (VisivoTheme::dimDisabledComboItems).
        add_executable(VisIVOComboDimTest
            test_combo_dim.cpp
            ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        )
        set_target_properties(VisIVOComboDimTest PROPERTIES AUTOMOC ON)
        # The spin box arrows of the themed sheets (:/icons/chevron_*.svg).
        qt_add_resources(VisIVOComboDimTest combo_dim_icons
            PREFIX "/icons"
            BASE "${VISIVO_ROOT}/resources/icons"
            FILES
                ${VISIVO_ROOT}/resources/icons/chevron_up.svg
                ${VISIVO_ROOT}/resources/icons/chevron_down.svg
                ${VISIVO_ROOT}/resources/icons/chevron_up_light.svg
                ${VISIVO_ROOT}/resources/icons/chevron_down_light.svg
        )
        target_include_directories(VisIVOComboDimTest PRIVATE
            ${VISIVO_ROOT}/src
            ${VISIVO_ROOT}/src/app
            ${VISIVO_ROOT}/src/gui
            ${VISIVO_ROOT}/src/gui/theme
        )
        target_link_libraries(VisIVOComboDimTest PRIVATE Qt::Widgets Qt::Svg Qt::Test)
        add_test(NAME VisIVOComboDim COMMAND VisIVOComboDimTest)
        set_tests_properties(VisIVOComboDim PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)

        # No clipped labels in the narrow docks and panes (issue #584): the wrapping
        # strip and the Contours block at the Inspector's width. The colour map list
        # comes from VTK in the app, so the test supplies its own.
        add_executable(VisIVOReadableFieldsTest
            test_readable_fields.cpp
            ${VISIVO_ROOT}/src/gui/ContourSettingsPanel.cpp
            ${VISIVO_ROOT}/src/gui/ContourToolBlock.cpp
            ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        )
        set_target_properties(VisIVOReadableFieldsTest PROPERTIES AUTOMOC ON)
        target_include_directories(VisIVOReadableFieldsTest PRIVATE
            ${VISIVO_ROOT}/src
            ${VISIVO_ROOT}/src/app
            ${VISIVO_ROOT}/src/gui
            ${VISIVO_ROOT}/src/gui/theme
            ${VISIVO_ROOT}/src/vtk
        )
        target_link_libraries(VisIVOReadableFieldsTest PRIVATE Qt::Widgets Qt::Svg Qt::Test)
        add_test(NAME VisIVOReadableFields COMMAND VisIVOReadableFieldsTest)
        set_tests_properties(VisIVOReadableFields PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)

        # The Inspector's Provenance block follows the session (issue #584): it
        # clears when its product is removed. The registry holds a QWidget
        # pointer, so this needs QtWidgets too.
        add_executable(VisIVOProvenanceFollowTest
            test_provenance_follow.cpp
            ${VISIVO_ROOT}/src/app/ProductRegistry.cpp
            ${VISIVO_ROOT}/src/app/ProvenanceFollow.h
        )
        set_target_properties(VisIVOProvenanceFollowTest PROPERTIES AUTOMOC ON)
        target_include_directories(VisIVOProvenanceFollowTest PRIVATE
            ${VISIVO_ROOT}/src
            ${VISIVO_ROOT}/src/app
        )
        target_link_libraries(VisIVOProvenanceFollowTest PRIVATE Qt::Widgets Qt::Test)
        add_test(NAME VisIVOProvenanceFollow COMMAND VisIVOProvenanceFollowTest)
        set_tests_properties(VisIVOProvenanceFollow PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

        # The strip above the pane grid that the cube and the particle windows share
        # (PaneToolbar): its items, sizes, glyphs and enable rule. The pane glyphs are
        # Qt resources of the app; they are compiled in here too.
        add_executable(VisIVOPaneToolbarTest
            test_pane_toolbar.cpp
            ${VISIVO_ROOT}/src/gui/PaneToolbar.cpp
            ${VISIVO_ROOT}/src/gui/theme/SegmentedToggle.cpp
            ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        )
        set_target_properties(VisIVOPaneToolbarTest PROPERTIES AUTOMOC ON)
        qt_add_resources(VisIVOPaneToolbarTest pane_toolbar_icons
            PREFIX "/icons"
            BASE "${VISIVO_ROOT}/resources/icons"
            FILES
                ${VISIVO_ROOT}/resources/icons/pane_1.svg
                ${VISIVO_ROOT}/resources/icons/pane_2.svg
                ${VISIVO_ROOT}/resources/icons/pane_2_rows.svg
                ${VISIVO_ROOT}/resources/icons/pane_4.svg
                ${VISIVO_ROOT}/resources/icons/rail_viz.svg
        )
        target_include_directories(VisIVOPaneToolbarTest PRIVATE
            ${VISIVO_ROOT}/src
            ${VISIVO_ROOT}/src/app
            ${VISIVO_ROOT}/src/gui
            ${VISIVO_ROOT}/src/gui/theme
        )
        target_link_libraries(VisIVOPaneToolbarTest PRIVATE Qt::Widgets Qt::Svg Qt::Test)
        add_test(NAME VisIVOPaneToolbar COMMAND VisIVOPaneToolbarTest)
        set_tests_properties(VisIVOPaneToolbar PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)

        # What stands over each panel of the image window (ImagePanelChrome, issue #48):
        # PaneGrid's header, the active border, the title dropdown and the bar's host.
        add_executable(VisIVOImagePanelChromeTest
            test_image_panel_chrome.cpp
            ${VISIVO_ROOT}/src/gui/ImagePanelChrome.cpp
            ${VISIVO_ROOT}/src/gui/PaneGrid.cpp
            ${VISIVO_ROOT}/src/gui/theme/SegmentedToggle.cpp
            ${VISIVO_ROOT}/src/gui/VolumeColorbar.cpp
            ${VISIVO_ROOT}/src/gui/ColourBarColumn.cpp
            ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        )
        set_target_properties(VisIVOImagePanelChromeTest PROPERTIES AUTOMOC ON)
        target_include_directories(VisIVOImagePanelChromeTest PRIVATE
            ${VISIVO_ROOT}/src
            ${VISIVO_ROOT}/src/app
            ${VISIVO_ROOT}/src/gui
            ${VISIVO_ROOT}/src/gui/theme
        )
        target_link_libraries(VisIVOImagePanelChromeTest PRIVATE Qt::Widgets Qt::Svg Qt::Test)
        add_test(NAME VisIVOImagePanelChrome COMMAND VisIVOImagePanelChromeTest)
        set_tests_properties(VisIVOImagePanelChrome PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)

        # Nothing is cut or overlapped in a narrow window (#1067, #1069, #1070): the fitted
        # readout, the folding pane header and the tool prompt kept inside the plot.
        add_executable(VisIVONarrowLayoutTest
            test_narrow_layout.cpp
            ${VISIVO_ROOT}/src/gui/PaneGrid.cpp
            ${VISIVO_ROOT}/src/gui/PaneToolbar.cpp
            ${VISIVO_ROOT}/src/gui/StatusMessageRoom.cpp
            ${VISIVO_ROOT}/src/gui/ViewHintLabel.cpp
            ${VISIVO_ROOT}/src/gui/theme/SegmentedToggle.cpp
            ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        )
        set_target_properties(VisIVONarrowLayoutTest PROPERTIES AUTOMOC ON)
        target_include_directories(VisIVONarrowLayoutTest PRIVATE
            ${VISIVO_ROOT}/src
            ${VISIVO_ROOT}/src/app
            ${VISIVO_ROOT}/src/gui
            ${VISIVO_ROOT}/src/gui/theme
        )
        target_link_libraries(VisIVONarrowLayoutTest PRIVATE Qt::Widgets Qt::Svg Qt::Test)
        add_test(NAME VisIVONarrowLayout COMMAND VisIVONarrowLayoutTest)
        set_tests_properties(VisIVONarrowLayout PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)

        # What a pane's chrome never moves (issue #980): the armed border around a pane and the 3-D
        # colour-bar column against the channel strip and the pane's edge.
        add_executable(VisIVOPaneFrameGeometryTest
            test_pane_frame_geometry.cpp
            ${VISIVO_ROOT}/src/gui/PaneGrid.cpp
            ${VISIVO_ROOT}/src/gui/theme/SegmentedToggle.cpp
            ${VISIVO_ROOT}/src/gui/VolumeColorbar.cpp
            ${VISIVO_ROOT}/src/gui/ColourBarColumn.cpp
            ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        )
        set_target_properties(VisIVOPaneFrameGeometryTest PROPERTIES AUTOMOC ON)
        target_include_directories(VisIVOPaneFrameGeometryTest PRIVATE
            ${VISIVO_ROOT}/src
            ${VISIVO_ROOT}/src/app
            ${VISIVO_ROOT}/src/gui
            ${VISIVO_ROOT}/src/gui/theme
        )
        target_link_libraries(VisIVOPaneFrameGeometryTest PRIVATE Qt::Widgets Qt::Svg Qt::Test)
        add_test(NAME VisIVOPaneFrameGeometry COMMAND VisIVOPaneFrameGeometryTest)
        set_tests_properties(VisIVOPaneFrameGeometry PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)

        # The spectrum row pops out into a window of its own like a pane (issue #1025): the
        # placeholder in its place, the button, the window's close and a shut row docking it.
        add_executable(VisIVOPaneRowDetachTest
            test_pane_row_detach.cpp
            ${VISIVO_ROOT}/src/gui/PaneGrid.cpp
            ${VISIVO_ROOT}/src/gui/theme/SegmentedToggle.cpp
            ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        )
        set_target_properties(VisIVOPaneRowDetachTest PROPERTIES AUTOMOC ON)
        target_include_directories(VisIVOPaneRowDetachTest PRIVATE
            ${VISIVO_ROOT}/src
            ${VISIVO_ROOT}/src/app
            ${VISIVO_ROOT}/src/gui
            ${VISIVO_ROOT}/src/gui/theme
        )
        target_link_libraries(VisIVOPaneRowDetachTest PRIVATE Qt::Widgets Qt::Svg Qt::Test)
        add_test(NAME VisIVOPaneRowDetach COMMAND VisIVOPaneRowDetachTest)
        set_tests_properties(VisIVOPaneRowDetach PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)

        # The row of result plots under the image of an image window (issue #862): tabs,
        # pop-out and dock, and the plot freed when its tab closes. PaneGrid supplies the chrome.
        add_executable(VisIVOResultPlotRowTest
            test_result_plot_row.cpp
            ${VISIVO_ROOT}/src/gui/ResultPlotRow.cpp
            ${VISIVO_ROOT}/src/gui/ToolResultDialog.cpp
            ${VISIVO_ROOT}/src/gui/PaneGrid.cpp
            ${VISIVO_ROOT}/src/gui/theme/SegmentedToggle.cpp
            ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        )
        set_target_properties(VisIVOResultPlotRowTest PROPERTIES AUTOMOC ON)
        target_include_directories(VisIVOResultPlotRowTest PRIVATE
            ${VISIVO_ROOT}/src
            ${VISIVO_ROOT}/src/app
            ${VISIVO_ROOT}/src/gui
            ${VISIVO_ROOT}/src/gui/theme
        )
        target_link_libraries(VisIVOResultPlotRowTest PRIVATE Qt::Widgets Qt::Svg Qt::Test)
        add_test(NAME VisIVOResultPlotRow COMMAND VisIVOResultPlotRowTest)
        set_tests_properties(VisIVOResultPlotRow PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)

        # The docks' fit (issue #684): the left dock's states and the image
        # Inspector, built from the shared dock builders, must fit their column,
        # elide nothing and share one value column.
        add_executable(VisIVODockFitTest
            test_dock_fit.cpp
            # The bundled Lato: row labels are measured with the app's font.
            ${VISIVO_ROOT}/resources/fonts.qrc
            ${VISIVO_ROOT}/src/gui/PhysicalUnitsControl.cpp
            ${VISIVO_ROOT}/src/gui/theme/DockWidgets.cpp
            ${VISIVO_ROOT}/src/gui/theme/SegmentedToggle.cpp
            ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        )
        set_target_properties(VisIVODockFitTest PROPERTIES AUTOMOC ON AUTORCC ON)
        target_include_directories(VisIVODockFitTest PRIVATE
            ${VISIVO_ROOT}/src
            ${VISIVO_ROOT}/src/app
            ${VISIVO_ROOT}/src/gui
            ${VISIVO_ROOT}/src/gui/theme
            ${CMAKE_CURRENT_SOURCE_DIR}
        )
        target_link_libraries(VisIVODockFitTest PRIVATE
            visivo_test_support Qt::Widgets Qt::Svg Qt::Concurrent Qt::Test)
        add_test(NAME VisIVODockFit COMMAND VisIVODockFitTest)
        set_tests_properties(VisIVODockFit PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)

        # The analysis tools' parameter blocks of the right Inspector (#685), laid out
        # at the width the Inspector gives them: nothing cut (InspectorFitCheck.h).
        add_executable(VisIVOToolParamLayoutTest
            test_tool_param_layout.cpp
            InspectorFitCheck.h
            ${VISIVO_ROOT}/src/gui/ToolParamBlock.cpp
            ${VISIVO_ROOT}/src/gui/ToolRunStrip.cpp
            ${VISIVO_ROOT}/src/gui/MomentToolBlock.cpp
            ${VISIVO_ROOT}/src/gui/IsoLevelsPanel.cpp
            ${VISIVO_ROOT}/src/gui/KinematicModelBlock.cpp
            ${VISIVO_ROOT}/src/gui/LinewidthBlock.cpp
            ${VISIVO_ROOT}/src/gui/BaselineBlock.cpp
            ${VISIVO_ROOT}/src/gui/StackBlock.cpp
            ${VISIVO_ROOT}/src/gui/LteParamBlock.cpp
            ${VISIVO_ROOT}/src/gui/RgbToolBlock.cpp
            ${VISIVO_ROOT}/src/gui/FilterEditorBlocks.cpp
            ${VISIVO_ROOT}/src/gui/ParticleSmoothBlock.cpp
            # RegionPropertiesBlock converts positions through the backend.
            ${VISIVO_ROOT}/src/app/BackendClient_RegionRepro.cpp
            ${VISIVO_ROOT}/src/gui/RegionPropertiesBlock.cpp
            ${VISIVO_ROOT}/src/gui/RegionStyleEditor.cpp
            ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        )
        set_target_properties(VisIVOToolParamLayoutTest PROPERTIES AUTOMOC ON)
        # The theme's font and the icons that give a control its size (spin arrows,
        # check and radio indicators): the widths measured are the app's.
        qt_add_resources(VisIVOToolParamLayoutTest tool_param_layout_icons
            PREFIX "/icons"
            BASE "${VISIVO_ROOT}/resources/icons"
            FILES
                ${VISIVO_ROOT}/resources/icons/chevron_up.svg
                ${VISIVO_ROOT}/resources/icons/chevron_down.svg
                ${VISIVO_ROOT}/resources/icons/chevron_up_light.svg
                ${VISIVO_ROOT}/resources/icons/chevron_down_light.svg
                ${VISIVO_ROOT}/resources/icons/check.svg
                ${VISIVO_ROOT}/resources/icons/check_partial.svg
                ${VISIVO_ROOT}/resources/icons/radio_dot.svg
        )
        qt_add_resources(VisIVOToolParamLayoutTest tool_param_layout_fonts
            PREFIX "/fonts"
            BASE "${VISIVO_ROOT}/resources/fonts"
            FILES
                ${VISIVO_ROOT}/resources/fonts/Lato-Light.ttf
                ${VISIVO_ROOT}/resources/fonts/Lato-Regular.ttf
                ${VISIVO_ROOT}/resources/fonts/Lato-Bold.ttf
                ${VISIVO_ROOT}/resources/fonts/Lato-Black.ttf
        )
        target_include_directories(VisIVOToolParamLayoutTest PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${VISIVO_ROOT}/src
            ${VISIVO_ROOT}/src/app
            ${VISIVO_ROOT}/src/gui
            ${VISIVO_ROOT}/src/gui/theme
        )
        # LteParamBlock lists the session's datasets through the BackendClient.
        target_link_libraries(VisIVOToolParamLayoutTest PRIVATE
            visivo_test_support Qt::Widgets Qt::Svg Qt::Test Qt::Concurrent)
        add_test(NAME VisIVOToolParamLayout COMMAND VisIVOToolParamLayoutTest)
        set_tests_properties(VisIVOToolParamLayout PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)

        # The 2-D Gaussian fit's Inspector block and results table laid out at the
        # Inspector's width: no header text and no button elided (issue #493).
        add_executable(VisIVOImageFitLayoutTest
            test_image_fit_layout.cpp
            ${VISIVO_ROOT}/src/gui/ImageFitWidgets.cpp
            ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        )
        set_target_properties(VisIVOImageFitLayoutTest PROPERTIES AUTOMOC ON)
        # The theme's font and icons: the widths measured are the app's.
        qt_add_resources(VisIVOImageFitLayoutTest image_fit_layout_icons
            PREFIX "/icons"
            BASE "${VISIVO_ROOT}/resources/icons"
            FILES
                ${VISIVO_ROOT}/resources/icons/chevron_up.svg
                ${VISIVO_ROOT}/resources/icons/chevron_down.svg
                ${VISIVO_ROOT}/resources/icons/chevron_up_light.svg
                ${VISIVO_ROOT}/resources/icons/chevron_down_light.svg
                ${VISIVO_ROOT}/resources/icons/check.svg
                ${VISIVO_ROOT}/resources/icons/check_partial.svg
                ${VISIVO_ROOT}/resources/icons/radio_dot.svg
        )
        qt_add_resources(VisIVOImageFitLayoutTest image_fit_layout_fonts
            PREFIX "/fonts"
            BASE "${VISIVO_ROOT}/resources/fonts"
            FILES
                ${VISIVO_ROOT}/resources/fonts/Lato-Light.ttf
                ${VISIVO_ROOT}/resources/fonts/Lato-Regular.ttf
                ${VISIVO_ROOT}/resources/fonts/Lato-Bold.ttf
                ${VISIVO_ROOT}/resources/fonts/Lato-Black.ttf
        )
        target_include_directories(VisIVOImageFitLayoutTest PRIVATE
            ${VISIVO_ROOT}/src
            ${VISIVO_ROOT}/src/app
            ${VISIVO_ROOT}/src/gui
            ${VISIVO_ROOT}/src/gui/theme
        )
        target_link_libraries(VisIVOImageFitLayoutTest PRIVATE Qt::Widgets Qt::Svg Qt::Test)
        add_test(NAME VisIVOImageFitLayout COMMAND VisIVOImageFitLayoutTest)
        set_tests_properties(VisIVOImageFitLayout PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)

        # The spectral line fit's settings block at the Inspector's width (issue
        # #492): no label, combo, field or table column is cut, with eight components
        # shown and a result in the table. The theme's font and the icons that give a
        # control its size are compiled in: the widths measured are the app's.
        add_executable(VisIVOLineFitLayoutTest
            test_line_fit_layout.cpp
            ${VISIVO_ROOT}/src/gui/LineFitSettings.cpp
            ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        )
        set_target_properties(VisIVOLineFitLayoutTest PROPERTIES AUTOMOC ON)
        qt_add_resources(VisIVOLineFitLayoutTest line_fit_layout_icons
            PREFIX "/icons"
            BASE "${VISIVO_ROOT}/resources/icons"
            FILES
                ${VISIVO_ROOT}/resources/icons/chevron_up.svg
                ${VISIVO_ROOT}/resources/icons/chevron_down.svg
                ${VISIVO_ROOT}/resources/icons/chevron_up_light.svg
                ${VISIVO_ROOT}/resources/icons/chevron_down_light.svg
                ${VISIVO_ROOT}/resources/icons/check.svg
                ${VISIVO_ROOT}/resources/icons/check_partial.svg
                ${VISIVO_ROOT}/resources/icons/radio_dot.svg
        )
        qt_add_resources(VisIVOLineFitLayoutTest line_fit_layout_fonts
            PREFIX "/fonts"
            BASE "${VISIVO_ROOT}/resources/fonts"
            FILES
                ${VISIVO_ROOT}/resources/fonts/Lato-Light.ttf
                ${VISIVO_ROOT}/resources/fonts/Lato-Regular.ttf
                ${VISIVO_ROOT}/resources/fonts/Lato-Bold.ttf
                ${VISIVO_ROOT}/resources/fonts/Lato-Black.ttf
        )
        target_include_directories(VisIVOLineFitLayoutTest PRIVATE
            ${VISIVO_ROOT}/src
            ${VISIVO_ROOT}/src/app
            ${VISIVO_ROOT}/src/gui
            ${VISIVO_ROOT}/src/gui/theme
        )
        # Qt::Network: LineFitRequest.h reaches BackendClient.h, whose types it names.
        target_link_libraries(VisIVOLineFitLayoutTest PRIVATE Qt::Widgets Qt::Network Qt::Svg Qt::Test)
        add_test(NAME VisIVOLineFitLayout COMMAND VisIVOLineFitLayoutTest)
        set_tests_properties(VisIVOLineFitLayout PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
    endif()
endif()

# ── Where a component fit's maps sit (issue #493) ───────────────────────────
# The model and residual of a box fit are drawn over the box, not at the image's
# corner: the layer result carries the map's origin and spacing. Needs the VTK
# data classes only, so it is a process of its own and only built where VTK is.
if (NOT TARGET VTK::CommonDataModel)
    find_package(VTK QUIET COMPONENTS CommonCore CommonDataModel)
endif()
if (TARGET VTK::CommonDataModel)
    add_executable(VisIVOImageFitMapsTest test_image_fit_maps.cpp)
    set_target_properties(VisIVOImageFitMapsTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOImageFitMapsTest PRIVATE
        ${VISIVO_ROOT}/src ${VISIVO_ROOT}/src/gui)
    target_link_libraries(VisIVOImageFitMapsTest PRIVATE
        Qt::Core Qt::Test VTK::CommonCore VTK::CommonDataModel)
    add_test(NAME VisIVOImageFitMaps COMMAND VisIVOImageFitMapsTest)
    set_tests_properties(VisIVOImageFitMaps PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endif()

# ── The selected region's fill (issue #960) ──────────────────────────────────
# The real RegionListOverlay, attached to a renderer that is never rendered: the
# fill is a plain triangulation, so no GL context is needed. A process of its own
# (VTK, which VisIVOTests does not link), only built where VTK is found.
if (NOT TARGET VTK::RenderingCore)
    find_package(VTK QUIET COMPONENTS CommonCore CommonDataModel RenderingCore)
endif()
if (TARGET VTK::CommonDataModel AND TARGET VTK::RenderingCore AND TARGET Qt6::Gui)
    add_executable(VisIVORegionFillTest
        test_region_fill.cpp
        ${VISIVO_ROOT}/src/gui/RegionListOverlay.cpp
    )
    set_target_properties(VisIVORegionFillTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVORegionFillTest PRIVATE
        ${VISIVO_ROOT}/src ${VISIVO_ROOT}/src/gui)
    target_link_libraries(VisIVORegionFillTest PRIVATE
        Qt::Gui Qt::Test
        VTK::CommonCore VTK::CommonDataModel VTK::RenderingCore)
    add_test(NAME VisIVORegionFill COMMAND VisIVORegionFillTest)
    set_tests_properties(VisIVORegionFill PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endif()

# ── The 2-D fit inside the axes (#1068) ──────────────────────────────────────
# The camera fit the image window and the cube's 2-D panes share, on a window that is never
# rendered. Only built where VTK is found.
if (TARGET VTK::CommonDataModel AND TARGET VTK::RenderingCore)
    add_executable(VisIVOFitInGutterTest
        test_fit_in_gutter.cpp
        ${VISIVO_ROOT}/src/gui/CubeViewportGeometry.cpp
    )
    set_target_properties(VisIVOFitInGutterTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOFitInGutterTest PRIVATE
        ${VISIVO_ROOT}/src ${VISIVO_ROOT}/src/gui)
    target_link_libraries(VisIVOFitInGutterTest PRIVATE
        Qt::Core Qt::Test VTK::CommonCore VTK::CommonDataModel VTK::RenderingCore)
    add_test(NAME VisIVOFitInGutter COMMAND VisIVOFitInGutterTest)
    set_tests_properties(VisIVOFitInGutter PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endif()

# ── Save View As render test (issue #528) ────────────────────────────────────
# Needs VTK, QtGui and QtSvg, so it is a process of its own and only built where
# they are found (the main build has them; the standalone CI build skips it). It
# renders a small scene offscreen and skips itself, with a message, when no GL
# context can be made.
if (NOT TARGET VTK::RenderingOpenGL2)
    find_package(VTK QUIET COMPONENTS CommonCore FiltersSources InteractionWidgets
                 RenderingAnnotation RenderingCore RenderingOpenGL2)
endif()
find_package(Qt6 QUIET COMPONENTS Gui Svg)
if (TARGET VTK::RenderingOpenGL2 AND TARGET Qt6::Gui AND TARGET Qt6::Svg)
    add_executable(VisIVORenderExportTest
        test_render_export_render.cpp
        ${VISIVO_ROOT}/src/vtk/RenderExport.cpp
    )
    set_target_properties(VisIVORenderExportTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVORenderExportTest PRIVATE ${VISIVO_ROOT}/src)
    target_link_libraries(VisIVORenderExportTest PRIVATE
        Qt::Gui Qt::Svg Qt::Test
        VTK::CommonCore VTK::FiltersSources VTK::InteractionWidgets
        VTK::RenderingAnnotation VTK::RenderingCore VTK::RenderingOpenGL2)
    vtk_module_autoinit(TARGETS VisIVORenderExportTest
        MODULES VTK::RenderingOpenGL2 VTK::InteractionWidgets VTK::RenderingAnnotation)
    add_test(NAME VisIVORenderExport COMMAND VisIVORenderExportTest)
    set_tests_properties(VisIVORenderExport PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120 SKIP_REGULAR_EXPRESSION "SKIP")
endif()

# ── The isosurface, Local and Remote (issue #1113) ──────────────────────────
# The surface as the cube window makes and lights it, drawn offscreen. Same
# conditions as the test above; skips itself when no GL context can be made.
if (NOT TARGET VTK::FiltersCore)
    find_package(VTK QUIET COMPONENTS CommonCore CommonDataModel FiltersCore RenderingCore
                 RenderingOpenGL2)
endif()
if (TARGET VTK::FiltersCore AND TARGET VTK::RenderingOpenGL2 AND TARGET Qt6::Gui)
    add_executable(VisIVOIsoSurfaceLookTest test_iso_surface_look.cpp)
    set_target_properties(VisIVOIsoSurfaceLookTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOIsoSurfaceLookTest PRIVATE ${VISIVO_ROOT}/src)
    target_link_libraries(VisIVOIsoSurfaceLookTest PRIVATE
        Qt::Gui Qt::Test VTK::CommonCore VTK::CommonDataModel VTK::FiltersCore
        VTK::RenderingCore VTK::RenderingOpenGL2)
    vtk_module_autoinit(TARGETS VisIVOIsoSurfaceLookTest MODULES VTK::RenderingOpenGL2)
    add_test(NAME VisIVOIsoSurfaceLook COMMAND VisIVOIsoSurfaceLookTest)
    set_tests_properties(VisIVOIsoSurfaceLook PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120 SKIP_REGULAR_EXPRESSION "SKIP")
endif()

# ── Colour map editor and its panel ──────────────────────────────────────────
# The one editor widget the floating dialog and the panel under a viewer both
# host, built offscreen. Needs QtWidgets, QtPrintSupport (QCustomPlot) and the VTK
# data classes, so it is a process of its own and only built where they are found
# (the main build has them; the standalone CI build skips it).
find_package(Qt6 QUIET COMPONENTS Widgets PrintSupport Svg)
if (NOT TARGET VTK::FiltersStatistics)
    find_package(VTK QUIET COMPONENTS CommonCore CommonDataModel FiltersStatistics RenderingCore)
endif()
if (TARGET Qt6::Widgets AND TARGET Qt6::PrintSupport AND TARGET Qt6::Svg AND TARGET VTK::FiltersStatistics)
    qt_wrap_ui(VISIVO_LUT_PANEL_FORMS ${VISIVO_ROOT}/ui/LUTCustomizerWidget.ui)
    add_executable(VisIVOLutPanelTest
        test_lut_panel.cpp
        ${VISIVO_LUT_PANEL_FORMS}
        ${VISIVO_ROOT}/src/gui/LUTCustomizerWidget.cpp
        ${VISIVO_ROOT}/src/gui/LUTCustomizerDialog.cpp
        ${VISIVO_ROOT}/src/gui/LutPanelDock.cpp
        ${VISIVO_ROOT}/src/gui/ColormapIcon.cpp
        ${VISIVO_ROOT}/src/gui/theme/SegmentedToggle.cpp
        ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        ${VISIVO_ROOT}/src/vtk/ColorMaps.cpp
        ${VISIVO_ROOT}/src/vtk/LutScale.cpp
        ${VISIVO_ROOT}/src/qcustomplot/qcustomplot.cpp
    )
    set_target_properties(VisIVOLutPanelTest PROPERTIES AUTOMOC ON)
    # The image window's wiring of the editor is read as text.
    target_compile_definitions(VisIVOLutPanelTest PRIVATE VISIVO_REPO_ROOT="${VISIVO_ROOT}")
    target_include_directories(VisIVOLutPanelTest PRIVATE
        ${VISIVO_ROOT}/src
        ${VISIVO_ROOT}/src/app
        ${VISIVO_ROOT}/src/gui
        ${VISIVO_ROOT}/src/gui/theme
        ${VISIVO_ROOT}/src/vtk
        ${VISIVO_ROOT}/src/qcustomplot
        ${CMAKE_CURRENT_BINARY_DIR}
    )
    target_link_libraries(VisIVOLutPanelTest PRIVATE
        Qt::Widgets Qt::PrintSupport Qt::Svg Qt::Test
        VTK::CommonCore VTK::CommonDataModel VTK::FiltersStatistics VTK::RenderingCore)
    add_test(NAME VisIVOLutPanel COMMAND VisIVOLutPanelTest)
    set_tests_properties(VisIVOLutPanel PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endif()

# The one colour-map list (#997): six curated maps, the current map on top when it is
# not one of them, "More maps…" last, never MinMax. The real fill, on a real combo.
if (TARGET Qt6::Widgets AND TARGET VTK::FiltersStatistics)
    add_executable(VisIVOColourMapPickerTest
        test_colour_map_picker.cpp
        ${VISIVO_ROOT}/src/gui/ColourMapPicker.cpp
        ${VISIVO_ROOT}/src/gui/ColormapIcon.cpp
        ${VISIVO_ROOT}/src/vtk/ColorMaps.cpp
    )
    set_target_properties(VisIVOColourMapPickerTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOColourMapPickerTest PRIVATE
        ${VISIVO_ROOT}/src
        ${VISIVO_ROOT}/src/gui
        ${VISIVO_ROOT}/src/vtk
    )
    target_link_libraries(VisIVOColourMapPickerTest PRIVATE
        Qt::Widgets Qt::Test
        VTK::CommonCore VTK::CommonDataModel VTK::FiltersStatistics VTK::RenderingCore)
    add_test(NAME VisIVOColourMapPicker COMMAND VisIVOColourMapPickerTest)
    set_tests_properties(VisIVOColourMapPicker PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endif()

# The cube window's FIELDS cards (#825): FieldCardModel drawn by the image window's
# LayerCardDelegate, clicked offscreen. Needs the VTK colour maps (the card's strip).
if (TARGET Qt6::Widgets AND TARGET VTK::FiltersStatistics)
    add_executable(VisIVOFieldCardsTest
        test_field_cards_view.cpp
        ${VISIVO_ROOT}/src/gui/LayerCardDelegate.cpp
        ${VISIVO_ROOT}/src/gui/ColormapIcon.cpp
        ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        ${VISIVO_ROOT}/src/vtk/ColorMaps.cpp
        ${VISIVO_ROOT}/src/vtk/LutScale.cpp
    )
    set_target_properties(VisIVOFieldCardsTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOFieldCardsTest PRIVATE
        ${VISIVO_ROOT}/src
        ${VISIVO_ROOT}/src/app
        ${VISIVO_ROOT}/src/gui
        ${VISIVO_ROOT}/src/gui/theme
        ${VISIVO_ROOT}/src/vtk
    )
    target_link_libraries(VisIVOFieldCardsTest PRIVATE
        Qt::Widgets Qt::Svg Qt::Test
        VTK::CommonCore VTK::CommonDataModel VTK::FiltersStatistics VTK::RenderingCore)
    add_test(NAME VisIVOFieldCards COMMAND VisIVOFieldCardsTest)
    set_tests_properties(VisIVOFieldCards PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endif()

# The picture of several fields and the bars beside it (#825): the code the cube window's 2-D slice
# and a pane that shows another variable of the output (Add Field on that pane) draw their fields
# with, composed and stacked offscreen. Needs the VTK colour maps and QtWidgets (the bars).
if (TARGET Qt6::Widgets AND TARGET VTK::FiltersStatistics)
    add_executable(VisIVOFieldCompositeTest
        test_field_composite.cpp
        ${VISIVO_ROOT}/src/gui/FieldComposite.cpp
        ${VISIVO_ROOT}/src/gui/VolumeColorbar.cpp
        ${VISIVO_ROOT}/src/gui/ColourBarColumn.cpp
        ${VISIVO_ROOT}/src/vtk/ColorMaps.cpp
        ${VISIVO_ROOT}/src/vtk/LutScale.cpp
    )
    set_target_properties(VisIVOFieldCompositeTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOFieldCompositeTest PRIVATE
        ${VISIVO_ROOT}/src
        ${VISIVO_ROOT}/src/app
        ${VISIVO_ROOT}/src/gui
        ${VISIVO_ROOT}/src/gui/theme
        ${VISIVO_ROOT}/src/vtk
    )
    target_link_libraries(VisIVOFieldCompositeTest PRIVATE
        Qt::Widgets Qt::Test
        VTK::CommonCore VTK::CommonDataModel VTK::FiltersStatistics VTK::RenderingCore)
    add_test(NAME VisIVOFieldComposite COMMAND VisIVOFieldCompositeTest)
    set_tests_properties(VisIVOFieldComposite PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endif()

# ── The ray-traced settings in the particle window's dock (issue #740) ───────
# Every choice of every combo drawn in its popup, and the dock's column scrolling
# down to Render Still. The panel needs the VTK colour map classes and the OpenGL
# widget header (ParticleGLView.h), so it is a process of its own and only built
# where they are found (the main build has them; the standalone CI build skips it).
find_package(Qt6 QUIET COMPONENTS OpenGLWidgets)
if (TARGET Qt6::Widgets AND TARGET Qt6::Svg AND TARGET Qt6::OpenGLWidgets
    AND TARGET VTK::FiltersStatistics)
    add_executable(VisIVORaytracePanelUiTest
        test_raytrace_panel_ui.cpp
        ${VISIVO_ROOT}/resources/fonts.qrc
        ${VISIVO_ROOT}/src/gui/RaytraceSettingsPanel.cpp
        ${VISIVO_ROOT}/src/gui/ColormapIcon.cpp
        ${VISIVO_ROOT}/src/gui/theme/DockWidgets.cpp
        ${VISIVO_ROOT}/src/gui/theme/SegmentedToggle.cpp
        ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        ${VISIVO_ROOT}/src/vtk/ColorMaps.cpp
    )
    set_target_properties(VisIVORaytracePanelUiTest PROPERTIES AUTOMOC ON AUTORCC ON)
    qt_add_resources(VisIVORaytracePanelUiTest raytrace_panel_icons
        PREFIX "/icons"
        BASE "${VISIVO_ROOT}/resources/icons"
        FILES
            ${VISIVO_ROOT}/resources/icons/chevron_up.svg
            ${VISIVO_ROOT}/resources/icons/chevron_down.svg
            ${VISIVO_ROOT}/resources/icons/chevron_up_light.svg
            ${VISIVO_ROOT}/resources/icons/chevron_down_light.svg
    )
    target_include_directories(VisIVORaytracePanelUiTest PRIVATE
        ${VISIVO_ROOT}/src
        ${VISIVO_ROOT}/src/app
        ${VISIVO_ROOT}/src/gui
        ${VISIVO_ROOT}/src/gui/theme
        ${VISIVO_ROOT}/src/vtk
    )
    target_link_libraries(VisIVORaytracePanelUiTest PRIVATE
        Qt::Widgets Qt::Svg Qt::OpenGLWidgets Qt::Test
        VTK::CommonCore VTK::CommonDataModel VTK::RenderingCore)
    add_test(NAME VisIVORaytracePanelUi COMMAND VisIVORaytracePanelUiTest)
    set_tests_properties(VisIVORaytracePanelUi PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endif()

# ── One colour bar for every viewer (issue #682) ─────────────────────────────
# The bar drawn on screen and in a saved picture: same look in the PV plot and
# in a column, equal geometry across a strip, no halo, in a strip beside the data
# in a 2-D plot's PNG and in the 3-D views' export, in the screen's font. Needs
# QtWidgets, QtPrintSupport (QCustomPlot) and VTK (RenderExport.cpp links it), so
# it is a process of its own and only built where they are found.
if (TARGET Qt6::Widgets AND TARGET Qt6::PrintSupport AND TARGET Qt6::Svg
    AND TARGET VTK::RenderingOpenGL2)
    add_executable(VisIVOColourBarLookTest
        test_colour_bar_look.cpp
        ${VISIVO_ROOT}/src/gui/VolumeColorbar.cpp
        ${VISIVO_ROOT}/src/gui/ColourBarColumn.cpp
        ${VISIVO_ROOT}/src/gui/PlotColourBar.cpp
        ${VISIVO_ROOT}/src/gui/LutColourBar.cpp
        ${VISIVO_ROOT}/src/gui/CubeViewportGeometry.cpp
        ${VISIVO_ROOT}/src/gui/ContourLayer.cpp
        ${VISIVO_ROOT}/src/vtk/LutScale.cpp
        ${VISIVO_ROOT}/src/vtk/ColorMaps.cpp
        ${VISIVO_ROOT}/src/vtk/RenderExport.cpp
        ${VISIVO_ROOT}/src/qcustomplot/qcustomplot.cpp
    )
    set_target_properties(VisIVOColourBarLookTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOColourBarLookTest PRIVATE
        ${VISIVO_ROOT}/src
        ${VISIVO_ROOT}/src/gui
        ${VISIVO_ROOT}/src/vtk
        ${VISIVO_ROOT}/src/app
        ${VISIVO_ROOT}/src/qcustomplot
    )
    target_link_libraries(VisIVOColourBarLookTest PRIVATE
        Qt::Widgets Qt::PrintSupport Qt::Svg Qt::Test Qt::Concurrent
        VTK::CommonCore VTK::CommonDataModel VTK::FiltersCore VTK::FiltersSources VTK::InteractionWidgets
        VTK::RenderingAnnotation VTK::RenderingCore VTK::RenderingOpenGL2)
    vtk_module_autoinit(TARGETS VisIVOColourBarLookTest
        MODULES VTK::RenderingOpenGL2 VTK::InteractionWidgets VTK::RenderingAnnotation)
    add_test(NAME VisIVOColourBarLook COMMAND VisIVOColourBarLookTest)
    set_tests_properties(VisIVOColourBarLook PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endif()

# ── The armed tool's interactor style (issue #1102) ──────────────────────────
# Wheel zoom and middle-drag pan pass through while a region or ruler is armed. A
# process of its own: it needs VTK's render window, though no frame is drawn.
if (NOT TARGET VTK::InteractionStyle)
    find_package(VTK QUIET COMPONENTS CommonCore InteractionStyle RenderingCore RenderingOpenGL2)
endif()
if (TARGET VTK::InteractionStyle AND TARGET VTK::RenderingOpenGL2)
    add_executable(VisIVODrawingToolStyleTest
        test_drawing_tool_style.cpp
        ${VISIVO_ROOT}/src/vtk/DrawingToolInteractorStyle.cpp
        ${VISIVO_ROOT}/src/vtk/LutWindowLevelStyle.cpp
    )
    set_target_properties(VisIVODrawingToolStyleTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVODrawingToolStyleTest PRIVATE
        ${VISIVO_ROOT}/src/gui
        ${VISIVO_ROOT}/src/vtk
    )
    target_link_libraries(VisIVODrawingToolStyleTest PRIVATE
        Qt::Test Qt::Gui VTK::CommonCore VTK::InteractionStyle VTK::RenderingCore
        VTK::RenderingOpenGL2)
    vtk_module_autoinit(TARGETS VisIVODrawingToolStyleTest MODULES VTK::RenderingOpenGL2)
    add_test(NAME VisIVODrawingToolStyle COMMAND VisIVODrawingToolStyleTest)
    set_tests_properties(VisIVODrawingToolStyle PROPERTIES TIMEOUT 60)
endif()

# ── Reset on a map pane (issue #1139) ─────────────────────────────────────────
# Pane2DView's reset offscreen: no Invert, the product's map and range, said to the window.
# A process of its own: it needs QtWidgets, the Qt VTK widget and libwcs.
if (TARGET wcs AND TARGET Qt6::Widgets AND TARGET Qt6::Svg AND TARGET VTK::GUISupportQt
    AND TARGET VTK::RenderingOpenGL2 AND TARGET VTK::InteractionStyle)
    add_executable(VisIVOPaneLutResetTest
        test_pane_lut_reset.cpp
        ${VISIVO_ROOT}/src/gui/Pane2DView.cpp
        ${VISIVO_ROOT}/src/gui/ChannelOverlay.cpp
        ${VISIVO_ROOT}/src/gui/ViewResetKey.cpp
        ${VISIVO_ROOT}/src/gui/CubeWcsUtil.cpp
        ${VISIVO_ROOT}/src/gui/LutColourBar.cpp
        ${VISIVO_ROOT}/src/gui/ColourBarColumn.cpp
        ${VISIVO_ROOT}/src/gui/VolumeColorbar.cpp
        ${VISIVO_ROOT}/src/gui/CubeViewportGeometry.cpp
        ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        ${VISIVO_ROOT}/src/vtk/LutWindowLevelStyle.cpp
        ${VISIVO_ROOT}/src/vtk/LutScale.cpp
        ${VISIVO_ROOT}/src/vtk/ColorMaps.cpp
        ${VISIVO_ROOT}/src/vtk/RenderExport.cpp
    )
    set_target_properties(VisIVOPaneLutResetTest PROPERTIES AUTOMOC ON)
    # The cube window's Reset is read as text.
    target_compile_definitions(VisIVOPaneLutResetTest PRIVATE VISIVO_REPO_ROOT="${VISIVO_ROOT}")
    target_include_directories(VisIVOPaneLutResetTest PRIVATE
        ${VISIVO_ROOT}/src
        ${VISIVO_ROOT}/src/app
        ${VISIVO_ROOT}/src/gui
        ${VISIVO_ROOT}/src/gui/theme
        ${VISIVO_ROOT}/src/vtk
        ${VISIVO_ROOT}/src/libwcs
    )
    target_link_libraries(VisIVOPaneLutResetTest PRIVATE
        wcs Qt::Widgets Qt::Svg Qt::Test
        VTK::CommonCore VTK::CommonDataModel VTK::FiltersCore VTK::FiltersSources
        VTK::GUISupportQt VTK::ImagingCore VTK::InteractionStyle VTK::InteractionWidgets
        VTK::RenderingAnnotation VTK::RenderingCore VTK::RenderingFreeType VTK::RenderingOpenGL2)
    vtk_module_autoinit(TARGETS VisIVOPaneLutResetTest
        MODULES VTK::RenderingOpenGL2 VTK::InteractionStyle VTK::RenderingFreeType)
    add_test(NAME VisIVOPaneLutReset COMMAND VisIVOPaneLutResetTest)
    set_tests_properties(VisIVOPaneLutReset PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endif()

# ── Wheel over a plot in a scroll area (issue #1027) ──────────────────────────
# A plot takes every wheel event, so a scrolled grid of plots did not scroll under the
# pointer. A process of its own: it needs QtWidgets and QCustomPlot.
if (TARGET Qt6::Widgets AND TARGET Qt6::PrintSupport)
    add_executable(VisIVOWheelToScrollAreaTest
        test_wheel_to_scroll_area.cpp
        ${VISIVO_ROOT}/src/qcustomplot/qcustomplot.cpp
    )
    set_target_properties(VisIVOWheelToScrollAreaTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOWheelToScrollAreaTest PRIVATE
        ${VISIVO_ROOT}/src/gui
        ${VISIVO_ROOT}/src/qcustomplot
    )
    target_link_libraries(VisIVOWheelToScrollAreaTest PRIVATE
        Qt::Widgets Qt::PrintSupport Qt::Test)
    add_test(NAME VisIVOWheelToScrollArea COMMAND VisIVOWheelToScrollAreaTest)
    set_tests_properties(VisIVOWheelToScrollArea PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
endif()

# ── The pixel histogram's sample (issue #983) ────────────────────────────────
# The one sampling the image and the cube windows give the histogram widget. A process of
# its own: it needs the widget (QtWidgets, QCustomPlot) and the VTK image class.
if (TARGET Qt6::Widgets AND TARGET Qt6::PrintSupport AND TARGET Qt6::Svg
    AND TARGET VTK::CommonDataModel)
    add_executable(VisIVOPixelHistogramSampleTest
        test_pixel_histogram_sample.cpp
        ${VISIVO_ROOT}/src/gui/PixelHistogramWidget.cpp
        ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        ${VISIVO_ROOT}/src/qcustomplot/qcustomplot.cpp
    )
    set_target_properties(VisIVOPixelHistogramSampleTest PROPERTIES AUTOMOC ON)
    target_include_directories(VisIVOPixelHistogramSampleTest PRIVATE
        ${VISIVO_ROOT}/src
        ${VISIVO_ROOT}/src/app
        ${VISIVO_ROOT}/src/gui
        ${VISIVO_ROOT}/src/gui/theme
        ${VISIVO_ROOT}/src/qcustomplot
    )
    target_link_libraries(VisIVOPixelHistogramSampleTest PRIVATE
        Qt::Widgets Qt::PrintSupport Qt::Svg Qt::Test
        VTK::CommonCore VTK::CommonDataModel)
    add_test(NAME VisIVOPixelHistogramSample COMMAND VisIVOPixelHistogramSampleTest)
    set_tests_properties(VisIVOPixelHistogramSample PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endif()

# ── PV diagram path panel (issue #693) ───────────────────────────────────────
# The Start/End summaries of the path are whole at every width of the window or
# pane: they wrap instead of being cut at the right. A process of its own: it
# needs QtWidgets, QCustomPlot and VTK.
if (TARGET Qt6::Widgets AND TARGET Qt6::PrintSupport AND TARGET Qt6::Svg
    AND TARGET VTK::RenderingOpenGL2)
    add_executable(VisIVOPvHeaderLayoutTest
        test_pv_header_layout.cpp
        ${VISIVO_ROOT}/src/gui/PvDiagramWidget.cpp
        ${VISIVO_ROOT}/src/gui/PvPathGeometry.cpp
        ${VISIVO_ROOT}/src/gui/ContourLayer.cpp
        ${VISIVO_ROOT}/src/gui/VolumeColorbar.cpp
        ${VISIVO_ROOT}/src/gui/ColourBarColumn.cpp
        ${VISIVO_ROOT}/src/gui/PlotColourBar.cpp
        ${VISIVO_ROOT}/src/gui/theme/SegmentedToggle.cpp
        ${VISIVO_ROOT}/src/gui/theme/VisivoTheme.cpp
        ${VISIVO_ROOT}/src/vtk/ColorMaps.cpp
        ${VISIVO_ROOT}/src/vtk/LutScale.cpp
        ${VISIVO_ROOT}/src/qcustomplot/qcustomplot.cpp
        ${VISIVO_ROOT}/resources/fonts.qrc
    )
    # The bundled Lato: without it the metrics are the fallback font's.
    set_target_properties(VisIVOPvHeaderLayoutTest PROPERTIES AUTOMOC ON AUTORCC ON)
    target_include_directories(VisIVOPvHeaderLayoutTest PRIVATE
        ${VISIVO_ROOT}/src
        ${VISIVO_ROOT}/src/app
        ${VISIVO_ROOT}/src/gui
        ${VISIVO_ROOT}/src/gui/theme
        ${VISIVO_ROOT}/src/vtk
        ${VISIVO_ROOT}/src/qcustomplot
        ${CMAKE_CURRENT_BINARY_DIR}
    )
    target_link_libraries(VisIVOPvHeaderLayoutTest PRIVATE
        Qt::Widgets Qt::PrintSupport Qt::Svg Qt::Test
        VTK::CommonCore VTK::CommonDataModel VTK::FiltersCore VTK::FiltersStatistics
        VTK::RenderingCore VTK::RenderingOpenGL2)
    vtk_module_autoinit(TARGETS VisIVOPvHeaderLayoutTest MODULES VTK::RenderingOpenGL2)
    add_test(NAME VisIVOPvHeaderLayout COMMAND VisIVOPvHeaderLayoutTest)
    set_tests_properties(VisIVOPvHeaderLayout PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endif()
