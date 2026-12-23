#include "smoke_support.h"
#include "smoke_scenarios.h"

#include "smoke_policy.h"
#include "smoke_decode.h"
#include "smoke_model.h"
#include "smoke_metadata.h"
#include "smoke_runtime.h"
#include "smoke_watch.h"

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

using namespace hyperbrowse::tests::smoke;

int main(int argc, char* argv[])
{
    if (hyperbrowse::tests::IsUserMetadataChildScenario(argc, argv))
    {
        return hyperbrowse::tests::RunUserMetadataChildScenario(argc, argv);
    }

    try
    {
        ComScope comScope;
        ScopedSmokeEnvironmentCleanup smokeEnvironmentCleanup;
        HINSTANCE instance = GetModuleHandleW(nullptr);
        Expect(ConfigureSmokeEnvironment(), "Failed to configure the isolated smoke-test environment");
        {
            hyperbrowse::cache::DiskThumbnailCache environmentCache(1024 * 1024);
            Expect(fs::path(environmentCache.QueryStatistics().cacheDirectory) == gSmokeCacheDirectory,
                   "Default persistent cache did not use the isolated smoke-test directory");
            const fs::path explicitDirectory = gSmokeCacheDirectory / L"explicit";
            hyperbrowse::cache::DiskThumbnailCache explicitCache(1024 * 1024, explicitDirectory.wstring());
            Expect(fs::path(explicitCache.QueryStatistics().cacheDirectory) == explicitDirectory,
                   "Environment cache directory overrode an explicit cache directory");
        }
        INITCOMMONCONTROLSEX commonControls{};
        commonControls.dwSize = sizeof(commonControls);
        commonControls.dwICC = ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES | ICC_BAR_CLASSES | ICC_STANDARD_CLASSES;
        InitCommonControlsEx(&commonControls);

        TestWindowState state{};
        HWND hwnd = CreateTestWindow(&state, instance);
        Expect(hwnd != nullptr, "Failed to create the hidden test window");

        const bool viewerFitOnly = argc > 1 && std::string_view(argv[1]) == "--viewer-fit";
        const bool viewerOverlaysOnly = argc > 1 && std::string_view(argv[1]) == "--viewer-overlays";
        const bool viewerInteractionOnly = argc > 1 && std::string_view(argv[1]) == "--viewer-interaction";
        const bool viewerDeleteFocusOnly = argc > 1 && std::string_view(argv[1]) == "--viewer-delete-focus";
        const bool jpegOrientationOnly = argc > 1 && std::string_view(argv[1]) == "--jpeg-orientation";
        const bool codecReadinessOnly = argc > 1 && std::string_view(argv[1]) == "--codec-readiness";
        const bool codecReadinessWindowOnly = argc > 1 && std::string_view(argv[1]) == "--codec-readiness-window";
        const bool codecInventoryOnly = argc > 1 && std::string_view(argv[1]) == "--codec-inventory";
        const bool runtimeOnly = argc > 1 && std::string_view(argv[1]) == "--runtime";
        const bool singleInstanceOnly = argc > 1 && std::string_view(argv[1]) == "--single-instance";
        const bool savedSearchesOnly = argc > 1 && std::string_view(argv[1]) == "--saved-searches";
        const bool colorManagementOnly = argc > 1 && std::string_view(argv[1]) == "--color-management";
        const bool thumbnailPersistenceOnly = argc > 1 && std::string_view(argv[1]) == "--thumbnail-persistence";
        const bool thumbnailPathSafetyOnly = argc > 1 && std::string_view(argv[1]) == "--thumbnail-path-safety";
        const bool thumbnailMaintenanceOnly = argc > 1 && std::string_view(argv[1]) == "--thumbnail-maintenance";
        const bool thumbnailStaleCompletionOnly = argc > 1 && std::string_view(argv[1]) == "--thumbnail-stale-completion";
        const bool thumbnailFailureOnly = argc > 1 && std::string_view(argv[1]) == "--thumbnail-failure";
        const bool fileRenameOnly = argc > 1 && std::string_view(argv[1]) == "--file-rename";
        const bool fileOperationsOnly = argc > 1 && std::string_view(argv[1]) == "--file-operations";
        const bool appTextSizeOnly = argc > 1 && std::string_view(argv[1]) == "--app-text-size";
        const bool folderTreeSelectionOnly = argc > 1 && std::string_view(argv[1]) == "--folder-tree-selection";
        const bool folderTreeRestoreOnly = argc > 1 && std::string_view(argv[1]) == "--folder-tree-restore";
        const bool folderTreeLargeOnly = argc > 1 && std::string_view(argv[1]) == "--folder-tree-large";
        const bool folderWatchOnly = argc > 1 && std::string_view(argv[1]) == "--folder-watch";
        const bool windowChromeOnly = argc > 1 && std::string_view(argv[1]) == "--window-chrome";
        const bool quickSendOnly = argc > 1 && std::string_view(argv[1]) == "--quick-send";
        const bool inlineRenameOnly = argc > 1 && std::string_view(argv[1]) == "--inline-rename";
        const bool accessibilityOnly = argc > 1 && std::string_view(argv[1]) == "--accessibility";
        const bool dialogGeometryOnly = argc > 1 && std::string_view(argv[1]) == "--dialog-geometry";
        const bool settingsOnly = argc > 1 && std::string_view(argv[1]) == "--settings";
        const bool multiViewerSettingsOnly = argc > 1 && std::string_view(argv[1]) == "--multi-viewer-settings";
        const bool userMetadataOnly = argc > 1 && std::string_view(argv[1]) == "--user-metadata";
        const bool externalDropTargetOnly = argc > 1 && std::string_view(argv[1]) == "--external-drop-target";
        const bool nvJpegHardwareOnly = argc > 1 && std::string_view(argv[1]) == "--nvjpeg-hardware";
        const std::string_view selectedScenario = argc > 1 ? std::string_view(argv[1]) : std::string_view{};
        const bool policyOnly = hyperbrowse::tests::RunFocusedPolicyScenario(selectedScenario);
        if (policyOnly)
        {
        }
        else if (codecReadinessOnly)
        {
            hyperbrowse::tests::RunCodecReadinessScenarios();
        }
        else if (codecReadinessWindowOnly)
        {
            hyperbrowse::tests::RunCodecReadinessWindowScenarios(instance, hwnd);
        }
        else if (codecInventoryOnly)
        {
            std::wcout << hyperbrowse::tests::CaptureInstalledWicCodecReport();
        }
        else if (runtimeOnly)
        {
            hyperbrowse::tests::RunRuntimeScenarios();
        }
        else if (singleInstanceOnly)
        {
            RunSingleInstanceIdleClientScenario();
            RunResidentSingleInstanceScenario();
        }
        else if (savedSearchesOnly)
        {
            RunSavedSearchStoreScenario();
            RunSavedSearchControllerScenario(instance);
            RunSavedSearchMainWindowScenario(instance);
            RunSavedSearchFilterScenario(instance);
        }
        else if (colorManagementOnly)
        {
            hyperbrowse::tests::RunColorManagementScenarios();
            hyperbrowse::tests::RunColorManagementWindowScenarios(instance, hwnd);
            RunColorManagementSettingsScenario(instance);
        }
        else if (selectedScenario == "--viewer-hdr-probe" || selectedScenario == "--viewer-hdr-hardware")
        {
            RunViewerHdrProbeScenario(hwnd, selectedScenario == "--viewer-hdr-hardware");
        }
        else if (selectedScenario == "--viewer-raw-sdr-baseline")
        {
            RunViewerRawSdrBaseline(instance, hwnd);
        }
        else if (selectedScenario == "--viewer-generic-raw-hdr")
        {
            RunViewerGenericRawHdrScenario(instance, hwnd);
        }
        else if (selectedScenario == "--viewer-raw-hdr-pilot" || selectedScenario == "--viewer-d7000-raw-hdr-pilot"
                 || selectedScenario == "--viewer-pentax-k5-raw-hdr-pilot" || selectedScenario == "--viewer-canon-7d-raw-hdr-pilot"
                 || selectedScenario == "--viewer-canon-r6-raw-hdr-pilot" || selectedScenario == "--viewer-sony-a7s3-raw-hdr-pilot"
                 || selectedScenario == "--viewer-adobe-d500-raw-hdr-pilot")
        {
            const auto fixture = selectedScenario == "--viewer-adobe-d500-raw-hdr-pilot" ? RawHdrPilotFixture::AdobeD500
                : selectedScenario == "--viewer-sony-a7s3-raw-hdr-pilot" ? RawHdrPilotFixture::SonyA7S3
                : selectedScenario == "--viewer-canon-r6-raw-hdr-pilot" ? RawHdrPilotFixture::CanonR6
                : selectedScenario == "--viewer-canon-7d-raw-hdr-pilot" ? RawHdrPilotFixture::Canon7D
                : selectedScenario == "--viewer-pentax-k5-raw-hdr-pilot" ? RawHdrPilotFixture::PentaxK5
                : selectedScenario == "--viewer-d7000-raw-hdr-pilot" ? RawHdrPilotFixture::D7000 : RawHdrPilotFixture::D500;
            RunViewerRawHdrPilotScenario(instance, hwnd, fixture);
        }
        else if (selectedScenario == "--d500-linear-raw" || selectedScenario == "--d500-hdr-fixtures")
        {
            RunD500LinearRawScenario(selectedScenario == "--d500-hdr-fixtures");
        }
        else if (selectedScenario == "--d7000-hdr-fixtures" || selectedScenario == "--pentax-k5-hdr-fixtures"
                 || selectedScenario == "--canon-7d-hdr-fixtures" || selectedScenario == "--canon-r6-hdr-fixtures"
                 || selectedScenario == "--sony-a7s3-hdr-fixtures" || selectedScenario == "--adobe-d500-hdr-fixtures")
        {
            const auto fixture = selectedScenario == "--adobe-d500-hdr-fixtures" ? RawHdrPilotFixture::AdobeD500
                : selectedScenario == "--sony-a7s3-hdr-fixtures" ? RawHdrPilotFixture::SonyA7S3
                : selectedScenario == "--canon-r6-hdr-fixtures" ? RawHdrPilotFixture::CanonR6
                : selectedScenario == "--canon-7d-hdr-fixtures" ? RawHdrPilotFixture::Canon7D
                : selectedScenario == "--pentax-k5-hdr-fixtures" ? RawHdrPilotFixture::PentaxK5 : RawHdrPilotFixture::D7000;
            RunExpandedLinearRawScenario(fixture);
        }
        else if (selectedScenario == "--raw-decoder")
        {
            RunRawDecoderScenario();
        }
        else if (viewerOverlaysOnly)
        {
            RunViewerOverlayScenario(instance, hwnd);
        }
        else if (viewerFitOnly)
        {
            RunViewerWindowFitModeScenario(instance, hwnd);
        }
        else if (viewerDeleteFocusOnly)
        {
            RunViewerDeleteFocusScenario(instance);
        }
        else if (viewerInteractionOnly)
        {
            RunViewerWindowScenario(instance, hwnd);
        }
        else if (jpegOrientationOnly)
        {
            RunJpegOrientationAdjustmentScenario();
        }
        else if (thumbnailPersistenceOnly)
        {
            RunThumbnailReadyBeforePersistenceScenario(hwnd, &state);
        }
        else if (thumbnailPathSafetyOnly)
        {
            RunPersistentCacheCollisionAndLongPathScenario();
        }
        else if (thumbnailMaintenanceOnly)
        {
            RunThumbnailPersistenceMaintenanceScenario();
        }
        else if (thumbnailStaleCompletionOnly)
        {
            RunThumbnailStaleCompletionScenario(hwnd, &state);
            RunThumbnailDiskLookupRescheduleScenario(hwnd, &state);
        }
        else if (thumbnailFailureOnly)
        {
            RunThumbnailSchedulerFailureScenario(hwnd, &state);
        }
        else if (fileRenameOnly)
        {
            RunFileRenameOperationScenario(hwnd, &state);
        }
        else if (fileOperationsOnly)
        {
            RunFileRenameOperationScenario(hwnd, &state);
            RunFileOperationProgressScenario(hwnd, &state);
            RunFileOperationShutdownScenario();
            RunFileConflictPlanningScenario(hwnd, &state);
        }
        else if (appTextSizeOnly)
        {
            RunAppTextSizeScenario(instance);
        }
        else if (folderTreeSelectionOnly)
        {
            RunMainWindowKeyboardFocusScenario(instance);
        }
        else if (folderTreeRestoreOnly)
        {
            RunMainWindowFolderTreeScenario(instance);
        }
        else if (folderTreeLargeOnly)
        {
            RunMainWindowFolderTreeLargeScenario(instance);
        }
        else if (folderWatchOnly)
        {
            RunFolderWatchStartStopScenario(hwnd);
            RunFolderWatchSupersessionScenario(hwnd);
        }
        else if (windowChromeOnly)
        {
            RunMainWindowChromeScenario(instance);
        }
        else if (quickSendOnly)
        {
            RunQuickSendPolishScenario(instance);
        }
        else if (inlineRenameOnly)
        {
            RunBrowserInlineRenameScenario(instance);
        }
        else if (accessibilityOnly)
        {
            RunMainWindowAccessibilityScenario(instance);
        }
        else if (dialogGeometryOnly)
        {
            RunDialogDpiHelperScenario();
            RunDialogShellGeometryScenario();
            RunDialogGeometryScenario();
            RunSettingsLayoutGeometryScenario();
        }
        else if (settingsOnly)
        {
            RunDialogDpiHelperScenario();
            RunDialogShellGeometryScenario();
            RunSettingsLayoutGeometryScenario();
            RunDefaultSettingsScenario(instance);
            RunBackgroundServiceRetirementScenario();
        }
        else if (multiViewerSettingsOnly)
        {
            RunMultiViewerSettingsScenario(instance);
        }
        else if (userMetadataOnly)
        {
            hyperbrowse::tests::RunUserMetadataScenarios();
        }
        else if (externalDropTargetOnly)
        {
            RunExternalDropTargetDataObjectLifetimeScenario();
        }
        else if (nvJpegHardwareOnly)
        {
            Expect(argc > 2, "--nvjpeg-hardware requires a JPEG fixture path");
            RunNvJpegHardwareScenario(fs::path(argv[2]));
        }
        else
        {
            hyperbrowse::tests::RunPolicyScenarios();
            hyperbrowse::tests::RunRuntimeScenarios();
            RunSingleInstanceIdleClientScenario();
            RunResidentSingleInstanceScenario();
            RunEnumerationScenario(hwnd, &state);
            RunFolderTreeEnumerationScenario(hwnd, &state);
            RunFolderWatchStartStopScenario(hwnd);
            RunFolderWatchSupersessionScenario(hwnd);
            hyperbrowse::tests::RunWatchPolicyScenarios();
            RunThumbnailCacheNormalizationScenario();
            RunDiskThumbnailCacheCorruptionScenario();
            RunPersistentCacheCollisionAndLongPathScenario();
            RunRedactedDiagnosticsExportScenario();
            RunWicDecoderScenario();
            hyperbrowse::tests::RunColorManagementWindowScenarios(instance, hwnd);
            hyperbrowse::tests::RunCodecReadinessWindowScenarios(instance, hwnd);
            RunColorManagementSettingsScenario(instance);
            RunWicErrorReportingScenario();
            RunJpegOrientationAdjustmentScenario();
            RunImageCommandServiceScenario(hwnd, &state);
            RunBatchConvertCancellationScenario(hwnd, &state);
            RunFileRenameOperationScenario(hwnd, &state);
            RunFileOperationProgressScenario(hwnd, &state);
            RunFileOperationShutdownScenario();
            RunFileConflictPlanningScenario(hwnd, &state);
            RunThumbnailSchedulerWorkerAllocationScenario();
            RunPersistentThumbnailCacheCapacityScenario();
            RunThumbnailPersistenceMaintenanceScenario();
            RunThumbnailSchedulerScenario(hwnd, &state);
            RunThumbnailReadyBeforePersistenceScenario(hwnd, &state);
            RunThumbnailStaleCompletionScenario(hwnd, &state);
            RunThumbnailDiskLookupRescheduleScenario(hwnd, &state);
            RunThumbnailSchedulerFailureScenario(hwnd, &state);
            RunImageMetadataServiceScenario();
            RunSwarmUiMetadataExtractionScenario();
            hyperbrowse::tests::RunDecodePolicyScenarios();
            RunRawDecoderScenario();
            RunSavedSearchStoreScenario();
            RunSavedSearchControllerScenario(instance);
            RunSavedSearchMainWindowScenario(instance);
            RunSavedSearchFilterScenario(instance);
            RunBrowserPaneScenario(instance);
            hyperbrowse::tests::RunModelScenarios();
            RunViewerWindowScenario(instance, hwnd);
            RunAppTextSizeScenario(instance);
            RunMainWindowCascadeScenario(instance);
            RunStartupViewerEnumerationScenario(instance);
            RunViewerDeleteFocusScenario(instance);
            RunMainWindowFolderTreeScenario(instance);
            RunMainWindowChromeScenario(instance);
            RunBrowserInlineRenameScenario(instance);
            RunMainWindowKeyboardFocusScenario(instance);
            RunMainWindowAccessibilityScenario(instance);
            RunMainWindowTextInputAcceleratorScenario(instance);
            RunExternalDropTargetDataObjectLifetimeScenario();
            RunQuickSendPolishScenario(instance);
        }

        DestroyWindow(hwnd);
        UnregisterClassW(kTestWindowClassName, instance);

        std::cout << "HyperBrowse thumbnail pipeline smoke tests passed\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "HyperBrowse smoke test failed: " << exception.what() << '\n';
        return 1;
    }
}
