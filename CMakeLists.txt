cmake_minimum_required(VERSION 3.23)

project(HyperBrowse VERSION 2.9.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(HYPERBROWSE_STATIC_MSVC_RUNTIME "Statically link the MSVC runtime to reduce deployed files" ON)

if(MSVC)
    if(HYPERBROWSE_STATIC_MSVC_RUNTIME)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    else()
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    endif()
endif()

set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
if(MSVC AND NOT HYPERBROWSE_STATIC_MSVC_RUNTIME)
    set(CMAKE_INSTALL_UCRT_LIBRARIES TRUE)
    include(InstallRequiredSystemLibraries)
endif()

set(HYPERBROWSE_INSTALLER_BIN_DIR "bin")
set(HYPERBROWSE_INSTALLER_DOC_DIR "docs")
set(HYPERBROWSE_USER_GUIDE "${CMAKE_CURRENT_SOURCE_DIR}/docs/user-guide.html")
set(HYPERBROWSE_USER_GUIDE_IMAGE "${CMAKE_CURRENT_SOURCE_DIR}/docs/MainWindow.PNG")

if(NOT EXISTS "${HYPERBROWSE_USER_GUIDE}")
    message(FATAL_ERROR "HyperBrowse user guide was not found: ${HYPERBROWSE_USER_GUIDE}")
endif()
if(NOT EXISTS "${HYPERBROWSE_USER_GUIDE_IMAGE}")
    message(FATAL_ERROR "HyperBrowse user guide image was not found: ${HYPERBROWSE_USER_GUIDE_IMAGE}")
endif()

set(HYPERBROWSE_VERSION_RESOURCE "${CMAKE_CURRENT_BINARY_DIR}/HyperBrowseVersion.rc")
set(HYPERBROWSE_BUILD_INFO_HEADER "${CMAKE_CURRENT_BINARY_DIR}/HyperBrowseBuildInfo.h")
set(HYPERBROWSE_PORTABLE_README "${CMAKE_CURRENT_BINARY_DIR}/PortableREADME.txt")
set(HYPERBROWSE_RUNTIME_DEPENDENCIES "${CMAKE_CURRENT_BINARY_DIR}/RuntimeDependencies.txt")
set(HYPERBROWSE_THIRD_PARTY_NOTICES "${CMAKE_CURRENT_BINARY_DIR}/THIRD-PARTY-NOTICES.txt")
set(HYPERBROWSE_PACKAGING_CAPABILITIES "${CMAKE_CURRENT_BINARY_DIR}/PackagingCapabilities.txt")
set(HYPERBROWSE_INNO_SETUP_SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/HyperBrowseInstaller.iss")
set(HYPERBROWSE_TOOLBAR_ICONS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/assets/toolbar-icons")
set(HYPERBROWSE_APP_PUBLISHER "thetheosopher")
set(HYPERBROWSE_APP_PUBLISHER_URL "https://github.com/thetheosopher/HyperBrowse")
file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/HyperBrowse.ico" HYPERBROWSE_APP_ICON_PATH)

set(HYPERBROWSE_VERSION_TWEAK "${PROJECT_VERSION_TWEAK}")
if(HYPERBROWSE_VERSION_TWEAK STREQUAL "")
    set(HYPERBROWSE_VERSION_TWEAK 0)
endif()

option(HYPERBROWSE_WARNINGS_AS_ERRORS "Treat warnings as errors" OFF)
option(HYPERBROWSE_BUILD_TESTS "Build the HyperBrowse smoke/integration test suite" ON)
option(HYPERBROWSE_BUILD_FUZZ_TESTS "Build deterministic sanitizer/fuzz boundary tests" OFF)
option(HYPERBROWSE_ENABLE_LIBRAW "Build with vendored LibRaw support" ON)
option(HYPERBROWSE_ENABLE_NVJPEG "Enable optional nvJPEG acceleration plumbing" ON)
option(HYPERBROWSE_BUNDLE_CUDA_REDIST "Download and bundle NVIDIA CUDA runtime redistributables with HyperBrowse" ON)
set(HYPERBROWSE_INNO_SETUP_COMPILER "" CACHE FILEPATH "Optional path to the Inno Setup 6 compiler (ISCC.exe) used for release packaging")

include(CTest)

set(HYPERBROWSE_BUNDLED_CUDA_RUNTIME_DLLS "")
set(HYPERBROWSE_BUNDLED_CUDA_LICENSE_FILES "")
set(HYPERBROWSE_PORTABLE_MSVC_RUNTIME_LINE "- No separate Microsoft Visual C++ runtime DLLs; the runtime is linked statically into HyperBrowse.exe and HyperBrowseRawHelper.exe")
set(HYPERBROWSE_RUNTIME_DEPENDENCY_MSVC_LINE "No separate Microsoft Visual C++ runtime DLLs, because this build uses the static MSVC runtime")
set(HYPERBROWSE_PORTABLE_NVIDIA_RUNTIME_LINE "The app uses WIC by default and only uses nvJPEG when that optional runtime is available.")
set(HYPERBROWSE_RUNTIME_DEPENDENCY_NVIDIA_LINE "nvJPEG, because acceleration is optional and the application stays correct without NVIDIA runtime support")
set(HYPERBROWSE_PORTABLE_NVIDIA_CONTENT_LINE "")
set(HYPERBROWSE_PORTABLE_LIBRAW_CONTENT_LINE "")
set(HYPERBROWSE_RUNTIME_DEPENDENCY_RAW_LINE "LibRaw helper and LibRaw notices are omitted because this build has RAW support disabled")

if(HYPERBROWSE_ENABLE_LIBRAW)
    set(HYPERBROWSE_PORTABLE_LIBRAW_CONTENT_LINE "- HyperBrowseRawHelper.exe")
    set(HYPERBROWSE_RUNTIME_DEPENDENCY_RAW_LINE "HyperBrowseRawHelper.exe and statically linked LibRaw 0.22.1")
endif()

if(MSVC AND NOT HYPERBROWSE_STATIC_MSVC_RUNTIME)
    set(HYPERBROWSE_PORTABLE_MSVC_RUNTIME_LINE "- Microsoft Visual C++ runtime DLLs staged by CMake for this toolchain")
    set(HYPERBROWSE_RUNTIME_DEPENDENCY_MSVC_LINE "Microsoft Visual C++ runtime DLLs copied by CMake when the active toolchain requires them")
endif()

if(HYPERBROWSE_ENABLE_NVJPEG AND HYPERBROWSE_BUNDLE_CUDA_REDIST)
    include(cmake/BundleCudaRedistributables.cmake)
    hyperbrowse_prepare_cuda_redistributables(HYPERBROWSE_BUNDLED_CUDA_RUNTIME_DLLS HYPERBROWSE_BUNDLED_CUDA_LICENSE_FILES)
    set(HYPERBROWSE_PORTABLE_NVIDIA_CONTENT_LINE "- Bundled NVIDIA CUDA runtime DLLs: cudart64_12.dll and nvjpeg64_12.dll")
    set(HYPERBROWSE_PORTABLE_NVIDIA_RUNTIME_LINE "NVIDIA CUDA and nvJPEG runtime DLLs are bundled beside the executable, so nvJPEG does not depend on PATH or a machine-wide CUDA install.")
    set(HYPERBROWSE_RUNTIME_DEPENDENCY_NVIDIA_LINE "NVIDIA CUDA runtime DLLs (cudart64_12.dll and nvjpeg64_12.dll) downloaded from official NVIDIA redistributable archives and staged beside HyperBrowse.exe when nvJPEG support is enabled")
endif()

set(HYPERBROWSE_PACKAGE_CUDA_REDIST_ENABLED OFF)
set(HYPERBROWSE_PACKAGE_CUDA_RUNTIME_FILES "")
if(HYPERBROWSE_BUNDLED_CUDA_RUNTIME_DLLS)
    set(HYPERBROWSE_PACKAGE_CUDA_REDIST_ENABLED ON)
    set(_hyperbrowse_cuda_runtime_names "")
    foreach(_hyperbrowse_cuda_runtime_dll IN LISTS HYPERBROWSE_BUNDLED_CUDA_RUNTIME_DLLS)
        get_filename_component(_hyperbrowse_cuda_runtime_name "${_hyperbrowse_cuda_runtime_dll}" NAME)
        list(APPEND _hyperbrowse_cuda_runtime_names "${_hyperbrowse_cuda_runtime_name}")
    endforeach()
    list(JOIN _hyperbrowse_cuda_runtime_names ";" HYPERBROWSE_PACKAGE_CUDA_RUNTIME_FILES)
endif()

configure_file(cmake/HyperBrowseVersion.rc.in "${HYPERBROWSE_VERSION_RESOURCE}" @ONLY)
configure_file(cmake/HyperBrowseBuildInfo.h.in "${HYPERBROWSE_BUILD_INFO_HEADER}" @ONLY)
configure_file(cmake/PortableREADME.txt.in "${HYPERBROWSE_PORTABLE_README}" @ONLY)
configure_file(cmake/RuntimeDependencies.txt.in "${HYPERBROWSE_RUNTIME_DEPENDENCIES}" @ONLY)
configure_file(cmake/ThirdPartyNotices.txt.in "${HYPERBROWSE_THIRD_PARTY_NOTICES}" @ONLY)
configure_file(cmake/PackagingCapabilities.txt.in "${HYPERBROWSE_PACKAGING_CAPABILITIES}" @ONLY)
configure_file(cmake/HyperBrowseInstaller.iss.in "${HYPERBROWSE_INNO_SETUP_SCRIPT}" @ONLY)

if(MSVC)
    add_compile_options(/permissive- /Zc:__cplusplus /W4 /EHsc /utf-8 /FS /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN)
    if(HYPERBROWSE_WARNINGS_AS_ERRORS)
        add_compile_options(/WX)
    endif()
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
    if(HYPERBROWSE_WARNINGS_AS_ERRORS)
        add_compile_options(-Werror)
    endif()
endif()

if(HYPERBROWSE_ENABLE_LIBRAW)
    add_subdirectory(external/libraw EXCLUDE_FROM_ALL)
endif()

# ---------------------------------------------------------------------------
# HyperBrowseCore — static library shared by the application and tests so each
# translation unit is compiled exactly once per build.
# ---------------------------------------------------------------------------
add_library(HyperBrowseCore STATIC
    src/browser/BrowserModel.cpp
    src/browser/BrowserPane.cpp
    src/browser/BrowserPaneD2D.cpp
    src/browser/BrowserPaneDetailsList.cpp
    src/browser/BrowserPaneGdi.cpp
    src/browser/BrowserPaneLayout.cpp
    src/browser/BrowserPaneMessages.cpp
    src/cache/DiskThumbnailCache.cpp
    src/cache/ThumbnailCache.cpp
    src/decode/ImageDecoder.cpp
    src/decode/NvJpegDecoder.cpp
    src/decode/RawHelperProtocol.cpp
    src/decode/WicColorTransform.cpp
    src/decode/WicThumbnailDecoder.cpp
    src/services/BatchConvertService.cpp
    src/services/DisplayColorService.cpp
    src/services/FileAssociationService.cpp
    src/services/FileOperationService.cpp
    src/services/FolderEnumerationService.cpp
    src/services/QuickAccessDirectoryMetadataService.cpp
    src/services/FolderTreeEnumerationService.cpp
    src/services/FolderWatchService.cpp
    src/services/ImageMetadataService.cpp
    src/services/SavedSearchStore.cpp
    src/services/ImageCommandService.cpp
    src/services/JpegTransformService.cpp
    src/services/ThumbnailScheduler.cpp
    src/services/UserMetadataStore.cpp
    src/services/XmpSidecar.cpp
    src/services/WicCodecReadinessService.cpp
    src/viewer/CompareSessionPolicy.cpp
    src/render/D2DRenderer.cpp
    src/ui/DiagnosticsWindow.cpp
    src/ui/BrowserItemScopeCollector.cpp
    src/ui/CommandBarController.cpp
    src/ui/CommandBarPainter.cpp
    src/ui/CacheStatsPainter.cpp
    src/ui/ClipboardFileTransfer.cpp
    src/ui/BrowserPresentationPersistence.cpp
    src/ui/DetailsPanelHistogram.cpp
    src/ui/DetailsPanelChromePainter.cpp
    src/ui/DetailsPanelHistogramPainter.cpp
    src/ui/DetailsPanelSurfacePainter.cpp
    src/ui/DetailsPanelTextPainter.cpp
    src/ui/DetailsPanelLayout.cpp
    src/ui/DialogShell.cpp
    src/ui/DisplaySurfaceRecoveryPolicy.cpp
    src/ui/ImageWorkflowPersistence.cpp
    src/ui/MenuPainter.cpp
    src/ui/ItemNumberNavigationPolicy.cpp
    src/ui/PerformanceSettingsPersistence.cpp
    src/ui/PairedRawJpegResolver.cpp
    src/ui/QuickAccessDestinationBuilder.cpp
    src/ui/QuickAccessMenuBuilder.cpp
    src/ui/QuickAccessPainter.cpp
    src/ui/QuickAccessPathList.cpp
    src/ui/QuickAccessLayout.cpp
    src/ui/QuickAccessShortcutEditPolicy.cpp
    src/ui/QuickSendPersistence.cpp
    src/ui/QuickSendConfirmation.cpp
    src/ui/RightPaneHitTester.cpp
    src/ui/ExternalDropTarget.cpp
    src/ui/FileCommandController.cpp
    src/ui/GamepadInputPolicy.cpp
    src/ui/FileOperationJournal.cpp
    src/ui/FileOperationReconciler.cpp
    src/ui/FilingResumePersistence.cpp
    src/ui/FolderEnumerationCoordinator.cpp
    src/ui/FolderLoadCoordinator.cpp
    src/ui/FolderTreeDropPolicy.cpp
    src/ui/FolderTreeDragController.cpp
    src/ui/FolderTreeController.cpp
    src/ui/FolderWatchChangeCoordinator.cpp
    src/ui/FolderHistory.cpp
    src/ui/PerformanceHud.cpp
    src/ui/MainWindow.cpp
    src/ui/MainWindowAppDialogs.cpp
    src/ui/MainWindowContextMenus.cpp
    src/ui/MainWindowDetailsPanel.cpp
    src/ui/MainWindowFileOps.cpp
    src/ui/MainWindowExperimentalSettings.cpp
    src/ui/MainWindowFocus.cpp
    src/ui/MainWindowFolderTree.cpp
    src/ui/MainWindowInput.cpp
    src/ui/MainWindowLayout.cpp
    src/ui/MainWindowMenuState.cpp
    src/ui/MainWindowMessages.cpp
    src/ui/MainWindowPerformanceSettings.cpp
    src/ui/MainWindowPersistence.cpp
    src/ui/MainWindowQuickAccess.cpp
    src/ui/MainWindowSlideshowAssociations.cpp
    src/ui/MainWindowShell.cpp
    src/ui/MainWindowViewers.cpp
    src/ui/MainWindowDialogs.cpp
    src/ui/MenuMessageHandling.cpp
    src/ui/MainWindowAccessibility.cpp
    src/ui/QuickSend.cpp
    src/ui/ShellDragSource.cpp
    src/ui/ShellPainter.cpp
    src/ui/SelectionRatingPolicy.cpp
    src/ui/SettingsLayout.cpp
    src/ui/SelectedPathPersistence.cpp
    src/ui/ViewerItemSelectionPolicy.cpp
    src/ui/ViewerPendingOperationState.cpp
    src/ui/ViewerSynchronizer.cpp
    src/ui/StatusBarPainter.cpp
    src/ui/ToolbarIconLibrary.cpp
    src/ui/ViewCommandController.cpp
    src/ui/WindowAsyncMessageRouter.cpp
    src/ui/SavedSearchController.cpp
    src/ui/WindowBoundsPersistence.cpp
    src/ui/WindowTimerRouter.cpp
    src/ui/ViewerSettingsPersistence.cpp
    src/util/Diagnostics.cpp
    src/util/Log.cpp
    src/viewer/ViewerHdrProbe.cpp
    src/viewer/ViewerRawHdr.cpp
    src/viewer/ViewerWindow.cpp
    src/viewer/ViewerOverlay.cpp
    src/viewer/ViewerOverlayDialog.cpp
    src/viewer/ViewerWindowOverlays.cpp
    src/viewer/ViewerWindowCompare.cpp
    src/viewer/ViewerWindowContextMenu.cpp
    src/viewer/ViewerWindowMessages.cpp
    src/viewer/ViewerWindowNavigation.cpp
    src/viewer/ViewerWindowRendering.cpp
    src/viewer/ViewerWindowSettings.cpp
    src/viewer/ViewerWindowView.cpp
)

target_include_directories(HyperBrowseCore
    PUBLIC
        src
        external/nanosvg
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}"
)

target_link_libraries(HyperBrowseCore PUBLIC
    advapi32
    comctl32
    dwmapi
    d2d1
    d3d11
    dwrite
    dxgi
    dxguid
    mscms
    msimg32
    oleacc
    propsys
    uxtheme
    windowscodecs
    shell32
    shlwapi
    wtsapi32
    Xinput9_1_0
)

if(HYPERBROWSE_ENABLE_LIBRAW)
    target_link_libraries(HyperBrowseCore PUBLIC HyperBrowse::LibRaw)
    target_compile_definitions(HyperBrowseCore PUBLIC HYPERBROWSE_ENABLE_LIBRAW=1)
endif()

if(HYPERBROWSE_ENABLE_NVJPEG)
    target_compile_definitions(HyperBrowseCore PUBLIC HYPERBROWSE_ENABLE_NVJPEG=1)
endif()

if(MSVC)
    target_compile_definitions(HyperBrowseCore PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

add_executable(HyperBrowse WIN32
    src/app/WinMain.cpp
    src/app/Application.cpp
    "${HYPERBROWSE_VERSION_RESOURCE}"
)

target_link_libraries(HyperBrowse PRIVATE HyperBrowseCore)

if(MSVC)
    target_compile_definitions(HyperBrowse PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

if(HYPERBROWSE_ENABLE_LIBRAW)
    add_executable(HyperBrowseRawHelper
        src/tools/RawHelperMain.cpp
        src/cache/ThumbnailCache.cpp
        src/decode/ImageDecoder.cpp
        src/decode/NvJpegDecoder.cpp
        src/decode/RawHelperProtocol.cpp
        src/decode/WicColorTransform.cpp
        src/decode/WicThumbnailDecoder.cpp
        src/services/WicCodecReadinessService.cpp
        src/util/Diagnostics.cpp
        "${HYPERBROWSE_VERSION_RESOURCE}"
    )

    target_include_directories(HyperBrowseRawHelper PRIVATE
        src
    )

    target_link_libraries(HyperBrowseRawHelper PRIVATE
        mscms
        msimg32
        propsys
        shell32
        shlwapi
        windowscodecs
        HyperBrowse::LibRaw
    )

    target_compile_definitions(HyperBrowseRawHelper PRIVATE HYPERBROWSE_ENABLE_LIBRAW=1)

    if(HYPERBROWSE_ENABLE_NVJPEG)
        target_compile_definitions(HyperBrowseRawHelper PRIVATE HYPERBROWSE_ENABLE_NVJPEG=1)
    endif()

    if(MSVC)
        target_compile_definitions(HyperBrowseRawHelper PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()

    set_target_properties(HyperBrowseRawHelper PROPERTIES
        OUTPUT_NAME "HyperBrowseRawHelper"
        VERSION ${PROJECT_VERSION}
    )

    add_dependencies(HyperBrowse HyperBrowseRawHelper)
    add_custom_command(TARGET HyperBrowse POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:HyperBrowseRawHelper>"
            "$<TARGET_FILE_DIR:HyperBrowse>")
endif()

set_target_properties(HyperBrowse PROPERTIES
    OUTPUT_NAME "HyperBrowse"
    VERSION ${PROJECT_VERSION}
)

add_custom_command(TARGET HyperBrowse POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E remove_directory "$<TARGET_FILE_DIR:HyperBrowse>/assets")

add_custom_command(TARGET HyperBrowse POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:HyperBrowse>/docs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${HYPERBROWSE_USER_GUIDE}"
        "$<TARGET_FILE_DIR:HyperBrowse>/docs/user-guide.html"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${HYPERBROWSE_USER_GUIDE_IMAGE}"
        "$<TARGET_FILE_DIR:HyperBrowse>/docs/MainWindow.PNG")

if(HYPERBROWSE_BUNDLED_CUDA_RUNTIME_DLLS)
    foreach(_hyperbrowse_cuda_runtime_dll IN LISTS HYPERBROWSE_BUNDLED_CUDA_RUNTIME_DLLS)
        add_custom_command(TARGET HyperBrowse POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${_hyperbrowse_cuda_runtime_dll}"
                "$<TARGET_FILE_DIR:HyperBrowse>")
    endforeach()
endif()

install(TARGETS HyperBrowse
    RUNTIME DESTINATION "."
    COMPONENT Portable)

install(TARGETS HyperBrowse
    RUNTIME DESTINATION "${HYPERBROWSE_INSTALLER_BIN_DIR}"
    COMPONENT Runtime)

if(HYPERBROWSE_ENABLE_LIBRAW)
    install(TARGETS HyperBrowseRawHelper
        RUNTIME DESTINATION "."
        COMPONENT Portable)

    install(TARGETS HyperBrowseRawHelper
        RUNTIME DESTINATION "${HYPERBROWSE_INSTALLER_BIN_DIR}"
        COMPONENT Runtime)
endif()

install(FILES "${HYPERBROWSE_PORTABLE_README}"
    DESTINATION "."
    COMPONENT Portable
    RENAME "README.txt")

install(FILES "${HYPERBROWSE_RUNTIME_DEPENDENCIES}"
    DESTINATION "."
    COMPONENT Portable
    RENAME "RUNTIME-DEPENDENCIES.txt")

install(FILES "${HYPERBROWSE_PORTABLE_README}"
    DESTINATION "${HYPERBROWSE_INSTALLER_DOC_DIR}"
    COMPONENT Runtime
    RENAME "README-portable.txt")

install(FILES "${HYPERBROWSE_RUNTIME_DEPENDENCIES}"
    DESTINATION "${HYPERBROWSE_INSTALLER_DOC_DIR}"
    COMPONENT Runtime
    RENAME "runtime-dependencies.txt")

install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
    DESTINATION "."
    COMPONENT Portable
    RENAME "LICENSE.txt")

install(FILES "${HYPERBROWSE_THIRD_PARTY_NOTICES}"
    DESTINATION "."
    COMPONENT Portable)

install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/external/nanosvg/LICENSE.txt"
    DESTINATION "licenses"
    COMPONENT Portable
    RENAME "NanoSVG-LICENSE.txt")

install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
    DESTINATION "${HYPERBROWSE_INSTALLER_DOC_DIR}"
    COMPONENT Runtime
    RENAME "LICENSE.txt")

install(FILES "${HYPERBROWSE_THIRD_PARTY_NOTICES}"
    DESTINATION "${HYPERBROWSE_INSTALLER_DOC_DIR}"
    COMPONENT Runtime)

install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/external/nanosvg/LICENSE.txt"
    DESTINATION "${HYPERBROWSE_INSTALLER_DOC_DIR}/licenses"
    COMPONENT Runtime
    RENAME "NanoSVG-LICENSE.txt")

if(HYPERBROWSE_ENABLE_LIBRAW)
    install(FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/external/libraw/COPYRIGHT"
        "${CMAKE_CURRENT_SOURCE_DIR}/external/libraw/LICENSE.LGPL"
        "${CMAKE_CURRENT_SOURCE_DIR}/external/libraw/LICENSE.CDDL"
        DESTINATION "licenses"
        COMPONENT Portable)

    install(FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/external/libraw/COPYRIGHT"
        "${CMAKE_CURRENT_SOURCE_DIR}/external/libraw/LICENSE.LGPL"
        "${CMAKE_CURRENT_SOURCE_DIR}/external/libraw/LICENSE.CDDL"
        DESTINATION "${HYPERBROWSE_INSTALLER_DOC_DIR}/licenses"
        COMPONENT Runtime)
endif()

install(FILES
    "${HYPERBROWSE_USER_GUIDE}"
    "${HYPERBROWSE_USER_GUIDE_IMAGE}"
    DESTINATION "${HYPERBROWSE_INSTALLER_DOC_DIR}"
    COMPONENT Portable)

install(FILES
    "${HYPERBROWSE_USER_GUIDE}"
    "${HYPERBROWSE_USER_GUIDE_IMAGE}"
    DESTINATION "${HYPERBROWSE_INSTALLER_DOC_DIR}"
    COMPONENT Runtime)

if(HYPERBROWSE_BUNDLED_CUDA_RUNTIME_DLLS)
    install(PROGRAMS ${HYPERBROWSE_BUNDLED_CUDA_RUNTIME_DLLS}
        DESTINATION "."
        COMPONENT Portable)

    install(PROGRAMS ${HYPERBROWSE_BUNDLED_CUDA_RUNTIME_DLLS}
        DESTINATION "${HYPERBROWSE_INSTALLER_BIN_DIR}"
        COMPONENT Runtime)
endif()

if(HYPERBROWSE_BUNDLED_CUDA_LICENSE_FILES)
    list(GET HYPERBROWSE_BUNDLED_CUDA_LICENSE_FILES 0 _hyperbrowse_cudart_license)
    list(GET HYPERBROWSE_BUNDLED_CUDA_LICENSE_FILES 1 _hyperbrowse_nvjpeg_license)

    install(FILES "${_hyperbrowse_cudart_license}"
        DESTINATION "."
        COMPONENT Portable
        RENAME "NVIDIA-CUDA-RUNTIME-LICENSE.txt")
    install(FILES "${_hyperbrowse_nvjpeg_license}"
        DESTINATION "."
        COMPONENT Portable
        RENAME "NVIDIA-NVJPEG-LICENSE.txt")

    install(FILES "${_hyperbrowse_cudart_license}"
        DESTINATION "${HYPERBROWSE_INSTALLER_DOC_DIR}"
        COMPONENT Runtime
        RENAME "nvidia-cuda-runtime-license.txt")
    install(FILES "${_hyperbrowse_nvjpeg_license}"
        DESTINATION "${HYPERBROWSE_INSTALLER_DOC_DIR}"
        COMPONENT Runtime
        RENAME "nvidia-nvjpeg-license.txt")
endif()

if(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
    install(PROGRAMS ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS}
        DESTINATION "."
        COMPONENT Portable)

    install(PROGRAMS ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS}
        DESTINATION "${HYPERBROWSE_INSTALLER_BIN_DIR}"
        COMPONENT Runtime)
endif()

if(HYPERBROWSE_BUILD_TESTS AND BUILD_TESTING)
    add_subdirectory(tests)
endif()

set(_hyperbrowse_release_artifact_dependencies HyperBrowse)
if(HYPERBROWSE_ENABLE_LIBRAW)
    list(APPEND _hyperbrowse_release_artifact_dependencies HyperBrowseRawHelper)
endif()
if(HYPERBROWSE_BUILD_TESTS AND BUILD_TESTING)
    list(APPEND _hyperbrowse_release_artifact_dependencies HyperBrowseTests)
endif()

set(_hyperbrowse_release_package_command
    -ExecutionPolicy Bypass
    -NoProfile
    -File "${CMAKE_CURRENT_SOURCE_DIR}/tools/PackageRelease.ps1"
    -ProjectRoot "${CMAKE_CURRENT_SOURCE_DIR}"
    -BuildDir "${CMAKE_BINARY_DIR}"
    -Configuration "$<CONFIG>"
    -SkipBuild)

if(HYPERBROWSE_INNO_SETUP_COMPILER)
    list(APPEND _hyperbrowse_release_package_command
        -InnoSetupCompiler "${HYPERBROWSE_INNO_SETUP_COMPILER}")
endif()

if(NOT (HYPERBROWSE_BUILD_TESTS AND BUILD_TESTING))
    list(APPEND _hyperbrowse_release_package_command -SkipTests)
endif()

add_custom_target(HyperBrowseReleaseArtifacts
    COMMAND powershell.exe ${_hyperbrowse_release_package_command}
    BYPRODUCTS
        "${CMAKE_BINARY_DIR}/dist/HyperBrowse-${PROJECT_VERSION}-portable-win64.zip"
        "${CMAKE_BINARY_DIR}/dist/HyperBrowse-${PROJECT_VERSION}-installer.exe"
    DEPENDS ${_hyperbrowse_release_artifact_dependencies}
    USES_TERMINAL
    VERBATIM)
