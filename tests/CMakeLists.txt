add_executable(HyperBrowseTests
    smoke.cpp
    smoke_cache.cpp
    smoke_codec_metadata.cpp
    smoke_decode.cpp
    smoke_enumeration.cpp
    smoke_fileops.cpp
    smoke_main_window.cpp
    smoke_model.cpp
    smoke_metadata.cpp
    smoke_policy.cpp
    smoke_runtime.cpp
    smoke_saved_search.cpp
    smoke_settings.cpp
    smoke_shell.cpp
    smoke_thumbnails.cpp
    smoke_viewer.cpp
    smoke_viewer_overlays.cpp
    smoke_watch.cpp
    ../src/app/Application.cpp
)

add_executable(HyperBrowsePerformanceBenchmark
    cache_benchmark.cpp
)

target_compile_features(HyperBrowsePerformanceBenchmark PRIVATE cxx_std_20)
target_link_libraries(HyperBrowsePerformanceBenchmark PRIVATE HyperBrowseCore)

target_compile_features(HyperBrowseTests PRIVATE cxx_std_20)

target_link_libraries(HyperBrowseTests PRIVATE HyperBrowseCore)

if(HYPERBROWSE_ENABLE_LIBRAW)
    if(TARGET HyperBrowseRawHelper)
        add_dependencies(HyperBrowseTests HyperBrowseRawHelper)
        add_custom_command(TARGET HyperBrowseTests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_FILE:HyperBrowseRawHelper>"
                "$<TARGET_FILE_DIR:HyperBrowseTests>")
    endif()
endif()

if(HYPERBROWSE_BUNDLED_CUDA_RUNTIME_DLLS)
    foreach(_hyperbrowse_cuda_runtime_dll IN LISTS HYPERBROWSE_BUNDLED_CUDA_RUNTIME_DLLS)
        add_custom_command(TARGET HyperBrowseTests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${_hyperbrowse_cuda_runtime_dll}"
                "$<TARGET_FILE_DIR:HyperBrowseTests>")
    endforeach()
endif()

target_compile_definitions(HyperBrowseTests PRIVATE
    HYPERBROWSE_TESTS_SOURCE_DIR=L"${CMAKE_CURRENT_SOURCE_DIR}"
)

add_custom_command(TARGET HyperBrowseTests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:HyperBrowseTests>/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/../assets/toolbar-icons"
        "$<TARGET_FILE_DIR:HyperBrowseTests>/assets/toolbar-icons")

add_test(NAME HyperBrowseSmoke COMMAND HyperBrowseTests)
add_test(NAME HyperBrowseSingleInstanceSmoke COMMAND HyperBrowseTests --single-instance)
set_tests_properties(HyperBrowseSingleInstanceSmoke PROPERTIES TIMEOUT 120)
add_test(NAME HyperBrowsePerformanceBenchmark COMMAND HyperBrowsePerformanceBenchmark)
add_test(NAME HyperBrowseJpegOrientationSmoke COMMAND HyperBrowseTests --jpeg-orientation)
set_tests_properties(HyperBrowseJpegOrientationSmoke PROPERTIES TIMEOUT 30)
add_test(NAME HyperBrowseFolderHistorySmoke COMMAND HyperBrowseTests --folder-history)
add_test(NAME HyperBrowseFolderWatchSmoke COMMAND HyperBrowseTests --folder-watch)
set_tests_properties(HyperBrowseFolderWatchSmoke PROPERTIES TIMEOUT 20)
add_test(NAME HyperBrowseFileOperationMediaCacheSmoke COMMAND HyperBrowseTests --file-operation-media-cache)
add_test(NAME HyperBrowseViewerFitSmoke COMMAND HyperBrowseTests --viewer-fit)
add_test(NAME HyperBrowseViewerHdrProbeSmoke COMMAND HyperBrowseTests --viewer-hdr-probe)
set_tests_properties(HyperBrowseViewerHdrProbeSmoke PROPERTIES TIMEOUT 30)
add_test(NAME HyperBrowseD500LinearRawSmoke COMMAND HyperBrowseTests --d500-linear-raw)
add_test(NAME HyperBrowseViewerOverlaySmoke COMMAND HyperBrowseTests --viewer-overlays)
set_tests_properties(HyperBrowseViewerOverlaySmoke PROPERTIES TIMEOUT 90)
add_test(NAME HyperBrowseViewerInteractionSmoke COMMAND HyperBrowseTests --viewer-interaction)
add_test(NAME HyperBrowseViewerDeleteFocusSmoke COMMAND HyperBrowseTests --viewer-delete-focus)
set_tests_properties(HyperBrowseViewerDeleteFocusSmoke PROPERTIES TIMEOUT 90)
set_tests_properties(HyperBrowseSmoke PROPERTIES TIMEOUT 300)
set_tests_properties(HyperBrowseViewerInteractionSmoke PROPERTIES TIMEOUT 120)
add_test(NAME HyperBrowseRuntimePolicySmoke COMMAND HyperBrowseTests --runtime)
add_test(NAME HyperBrowseGamepadPolicySmoke COMMAND HyperBrowseTests --gamepad-policy)
add_test(NAME HyperBrowsePairedRawJpegSmoke COMMAND HyperBrowseTests --paired-raw-jpeg)
add_test(NAME HyperBrowseCompareSessionPolicySmoke COMMAND HyperBrowseTests --compare-session-policy)
add_test(NAME HyperBrowseColorManagementSmoke COMMAND HyperBrowseTests --color-management)
set_tests_properties(HyperBrowseColorManagementSmoke PROPERTIES TIMEOUT 120)
add_test(NAME HyperBrowseCodecReadinessSmoke COMMAND HyperBrowseTests --codec-readiness)
set_tests_properties(HyperBrowseCodecReadinessSmoke PROPERTIES TIMEOUT 30)
add_test(NAME HyperBrowseCodecReadinessWindowSmoke COMMAND HyperBrowseTests --codec-readiness-window)
set_tests_properties(HyperBrowseCodecReadinessWindowSmoke PROPERTIES TIMEOUT 30)
add_test(NAME HyperBrowseSavedSearchSmoke COMMAND HyperBrowseTests --saved-searches)
set_tests_properties(HyperBrowseSavedSearchSmoke PROPERTIES TIMEOUT 120)
add_test(NAME HyperBrowseThumbnailPersistenceSmoke COMMAND HyperBrowseTests --thumbnail-persistence)
add_test(NAME HyperBrowseThumbnailPathSafetySmoke COMMAND HyperBrowseTests --thumbnail-path-safety)
add_test(NAME HyperBrowseThumbnailMaintenanceSmoke COMMAND HyperBrowseTests --thumbnail-maintenance)
add_test(NAME HyperBrowseThumbnailStaleCompletionSmoke COMMAND HyperBrowseTests --thumbnail-stale-completion)
add_test(NAME HyperBrowseThumbnailFailureSmoke COMMAND HyperBrowseTests --thumbnail-failure)
add_test(NAME HyperBrowseFileRenameSmoke COMMAND HyperBrowseTests --file-rename)
add_test(NAME HyperBrowseInlineRenameSmoke COMMAND HyperBrowseTests --inline-rename)
set_tests_properties(HyperBrowseInlineRenameSmoke PROPERTIES TIMEOUT 90)
add_test(NAME HyperBrowseWindowChromeSmoke COMMAND HyperBrowseTests --window-chrome)
set_tests_properties(HyperBrowseWindowChromeSmoke PROPERTIES TIMEOUT 60)
add_test(NAME HyperBrowseQuickSendSmoke COMMAND HyperBrowseTests --quick-send)
set_tests_properties(HyperBrowseQuickSendSmoke PROPERTIES TIMEOUT 90)
add_test(NAME HyperBrowseFileOperationSmoke COMMAND HyperBrowseTests --file-operations)
set_tests_properties(HyperBrowseFileOperationSmoke PROPERTIES TIMEOUT 60)
add_test(NAME HyperBrowseAppTextSizeSmoke COMMAND HyperBrowseTests --app-text-size)
add_test(NAME HyperBrowseFolderTreeSelectionSmoke COMMAND HyperBrowseTests --folder-tree-selection)
add_test(NAME HyperBrowseFolderTreeRestoreSmoke COMMAND HyperBrowseTests --folder-tree-restore)
add_test(NAME HyperBrowseFolderTreeLargeSmoke COMMAND HyperBrowseTests --folder-tree-large)
set_tests_properties(HyperBrowseFolderTreeLargeSmoke PROPERTIES TIMEOUT 180)
add_test(NAME HyperBrowseAccessibilitySmoke COMMAND HyperBrowseTests --accessibility)
add_test(NAME HyperBrowseDialogGeometrySmoke COMMAND HyperBrowseTests --dialog-geometry)
add_test(NAME HyperBrowseSettingsSmoke COMMAND HyperBrowseTests --settings)
add_test(NAME HyperBrowseMultiViewerSettingsSmoke COMMAND HyperBrowseTests --multi-viewer-settings)
add_test(NAME HyperBrowseItemNumberNavigationSmoke COMMAND HyperBrowseTests --item-number-navigation)
add_test(NAME HyperBrowseUserMetadataSmoke COMMAND HyperBrowseTests --user-metadata)
add_test(NAME HyperBrowseExternalDropTargetSmoke COMMAND HyperBrowseTests --external-drop-target)
add_test(NAME HyperBrowseMenuMetricsSmoke COMMAND HyperBrowseTests --menu-metrics)
add_test(NAME HyperBrowseResponsivePanelSmoke COMMAND HyperBrowseTests --responsive-panel)
add_test(NAME HyperBrowseThemeTokensSmoke COMMAND HyperBrowseTests --theme-tokens)

if(HYPERBROWSE_BUILD_FUZZ_TESTS)
    add_executable(HyperBrowseBoundaryFuzz
        fuzz.cpp
    )

    target_compile_features(HyperBrowseBoundaryFuzz PRIVATE cxx_std_20)
    target_link_libraries(HyperBrowseBoundaryFuzz PRIVATE HyperBrowseCore)
    add_dependencies(HyperBrowseTests HyperBrowseBoundaryFuzz)

    add_test(NAME HyperBrowsePersistentCacheFuzz COMMAND HyperBrowseBoundaryFuzz --persistent-cache)
    add_test(NAME HyperBrowseRawHelperProtocolFuzz COMMAND HyperBrowseBoundaryFuzz --raw-helper)
endif()
