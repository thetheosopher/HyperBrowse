#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "browser/BrowserModel.h"
#include "cache/ThumbnailCache.h"
#include "services/DisplayColorService.h"
#include "viewer/CompareSessionPolicy.h"
#include "viewer/EscapeKeyBehavior.h"
#include "viewer/ViewerOverlay.h"
#include "ui/DetailsPanelHistogram.h"
#include "util/BackgroundExecutor.h"
#include "util/ResourceSizing.h"
#include "util/UiTextSize.h"

namespace hyperbrowse::services
{
    struct ImageMetadata;
}

namespace hyperbrowse::viewer
{
    class ViewerHdrProbe;
    class ViewerRawHdr;
    struct ViewerRawHdrFrame;

    enum class CompareDirection : int
    {
        Previous = -1,
        Next = 1,
    };

    enum class MouseWheelBehavior : int
    {
        Zoom = 0,
        Navigate = 1,
    };

    enum class TransitionStyle : int
    {
        Cut = 0,
        Crossfade = 1,
        Slide = 2,
        KenBurns = 3,
        Random = 4,
        FadeToBlack = 5,
        DiagonalSlide = 6,
        Push = 7,
        CenterWipe = 8,
        VenetianBlinds = 9,
        SplitWipe = 10,
        HorizontalBlinds = 11,
        CheckerboardWipe = 12,
        ZoomFade = 13,
        BlurCrossfade = 14,
        MotionBlur = 15,
        ColorWash = 16,
        SepiaDrift = 17,
        Flashbulb = 18,
        Prism = 19,
        MonochromeReveal = 20,
    };

    enum class QuickSendOperation : int
    {
        Move = 0,
        Copy = 1,
    };

    struct CompareTileMetadata
    {
        int rating{};
        std::wstring tags;
    };

    class ViewerWindow
    {
    public:
        static constexpr UINT kZoomChangedMessage = WM_APP + 60;
        static constexpr UINT kActivityChangedMessage = WM_APP + 61;
        static constexpr UINT kClosedMessage = WM_APP + 62;
        static constexpr UINT kDeleteRequestedMessage = WM_APP + 65;
        static constexpr UINT kStartFolderSlideshowMessage = WM_APP + 66;
        static constexpr UINT kQuickSendRequestedMessage = WM_APP + 70;
        static constexpr UINT kContextMenuCommandMessage = WM_APP + 68;
        static constexpr UINT kDroppedFileMessage = WM_APP + 69;
        static constexpr UINT kCurrentItemChangedMessage = WM_APP + 74;
        static constexpr UINT kContextMenuCopyPath = 1;
        static constexpr UINT kContextMenuRevealInExplorer = 2;
        static constexpr UINT kContextMenuProperties = 3;
        static constexpr UINT kContextMenuImageInformation = 4;
        static constexpr UINT kContextMenuSetWallpaper = 5;
        static constexpr UINT kContextMenuDelete = 6;
        static constexpr UINT kContextMenuDeletePermanently = 7;
        static constexpr UINT kContextMenuCopyImage = 8;
        static constexpr UINT kContextMenuToggleInfoOverlays = 9;
        static constexpr UINT kContextMenuToggleFullMetadata = 10;
        static constexpr UINT kContextMenuToggleCompareViewSync = 11;
        static constexpr UINT kContextMenuRefreshCompareTileMetadata = 12;
        static constexpr UINT kContextMenuConfigureOverlays = 13;
        static constexpr UINT kContextMenuTogglePaneBase = 14;
        static constexpr UINT kContextMenuSetCompareRatingBase = 20;
        static constexpr UINT kContextMenuEditCompareTags = 26;
        static constexpr UINT kContextMenuSetCompareRatingReject = 27;
        static constexpr UINT kCompareTileReadyMessage = WM_APP + 78;
        static constexpr WPARAM kDeleteRequestPermanent = 0x1;

        explicit ViewerWindow(HINSTANCE instance);
        ~ViewerWindow();

        bool Open(HWND owner,
                  std::vector<browser::BrowserItem> items,
                  int selectedIndex,
                  bool darkTheme,
                  HMONITOR targetMonitor = nullptr);
        HWND Hwnd() const noexcept;
        bool IsOpen() const noexcept;
        bool IsFullScreen() const noexcept;
        int CurrentIndex() const noexcept;
        std::wstring CurrentFilePath() const;
        int CurrentZoomPercent() const noexcept;
        int RotationQuarterTurns() const noexcept;
        POINT PanOffset() const noexcept;
        bool AreInfoOverlaysVisible() const noexcept;
        InfoOverlayTextSize OverlayTextSize() const noexcept;
        bool IsFullMetadataVisible() const noexcept;
        void StartSlideshow(UINT intervalMs = 3000);
        void StopSlideshow();
        bool IsSlideshowActive() const noexcept;
        UINT SlideshowIntervalMs() const noexcept;
        void SetCompareMode(bool enabled, CompareDirection direction = CompareDirection::Next);
        bool IsCompareModeEnabled() const noexcept;
        bool BeginCompareSession(const std::vector<int>& tileIndexes,
                     const std::vector<CompareTileMetadata>& candidateMetadata = {});
        bool HasCompareSession() const noexcept;
        bool IsCompareSessionActive() const noexcept;
        std::size_t CompareTileCount() const noexcept;
        int FocusedCompareTile() const noexcept;
        int CompareTileItemIndex(std::size_t tileIndex) const noexcept;
        bool AreCompareViewsSynchronized() const noexcept;
        bool SetCompareViewsSynchronized(bool synchronized);
        void UpdateCompareTileMetadata(std::wstring_view filePath, CompareTileMetadata metadata);
        static bool DefaultInfoOverlaysVisible();
        static InfoOverlayTextSize DefaultOverlayTextSize();
        static bool DefaultFullMetadataVisible();
        static bool DefaultWindowedFullMetadataVisible();
        static bool DefaultFullScreenFullMetadataVisible();
        static void SetDefaultInfoOverlaysVisible(bool visible);
        static void SetDefaultOverlayTextSize(InfoOverlayTextSize size);
        static void SetDefaultFullMetadataVisible(bool visible);
        static void SetDefaultWindowedFullMetadataVisible(bool visible);
        static void SetDefaultFullScreenFullMetadataVisible(bool visible);
        void SetMouseWheelBehavior(MouseWheelBehavior behavior) noexcept;
        void SetKeyboardPanningInverted(bool inverted) noexcept;
        bool IsKeyboardPanningInverted() const noexcept;
        void SetEscapeKeyBehavior(EscapeKeyBehavior behavior) noexcept;
        void SetTransitionSettings(TransitionStyle style, UINT durationMs);
        void SetManualTransitionEnabled(bool enabled);
        void SetInfoOverlaysVisible(bool visible);
        void SetOverlayTextSize(InfoOverlayTextSize size);
        void SetFullMetadataVisible(bool visible);
        const ViewerOverlaySettings& OverlaySettings() const noexcept;
        void SetOverlaySettings(const ViewerOverlaySettings& settings);
        static ViewerOverlaySettings DefaultOverlaySettings();
        static bool SetDefaultOverlaySettings(const ViewerOverlaySettings& settings);
        static OverlaySizes MeasureOverlaySizes(SIZE viewport, UINT dpi, InfoOverlayTextSize size);
        OverlayLayout CurrentOverlayLayout() const;
        void SetAppTextSize(util::AppTextSize size);
        void SetMemoryPressureActive(bool active);
        void SetResourceProfile(util::ResourceProfile profile) noexcept;
        void SetPrefetchDepthOverride(int depth) noexcept;
        void SetDarkTheme(bool enabled);
        void SetColorManagementEnabled(bool enabled);
        bool IsColorManagementEnabled() const;
        void SetRawHdrEnabled(bool enabled);
        bool IsRawHdrEnabled() const noexcept;
        void SetColorProfileProvider(services::DisplayColorService::ProfileProvider provider);
        services::DisplayColorService::Statistics DisplayColorStatistics() const;
        void RefreshColorProfile(bool force = false);
        bool ReplaceItems(std::vector<browser::BrowserItem> items, int selectedIndex);
        bool GetDeleteCurrentPaths(std::wstring* sourcePath, std::wstring* preferredFocusPath) const;
        std::wstring FilingResumeTargetPathForMove() const;
        bool AdvanceAfterDeleteCurrent();
        void ToggleFitActualSize();
        void ApplyGamepadMotion(double zoomFactor, double panDeltaX, double panDeltaY);
        void RecoverDisplaySurface();
        void ShowQuickSendConfirmation(std::wstring message);
        void SetFileOperationActivity(std::wstring message);

    private:
        friend struct ViewerOverlayTestAccess;
        static constexpr const wchar_t* kWindowClassName = L"HyperBrowseViewerWindow";
        static constexpr UINT kDecodedImageMessage = WM_APP + 63;
        static constexpr UINT kPrefetchImageMessage = WM_APP + 64;
        static constexpr UINT kMetadataReadyMessage = WM_APP + 67;
        static constexpr UINT kHistogramReadyMessage = WM_APP + 80;

        enum class ZoomMode
        {
            Fit,
            FitHeight,
            FitWidth,
            Custom,
        };

        enum class WindowFitMode
        {
            Regular,
            Height,
            Width,
        };

        enum class LoadReason
        {
            Open,
            Navigation,
        };

        enum class RepaintMode
        {
            Full,
            InfoOverlayOnly,
        };

        struct AsyncState
        {
            std::atomic_uint64_t activeRequestId{0};
            std::atomic_uint64_t navigationGeneration{0};
            std::atomic_bool shutdown{false};
            std::atomic<HWND> targetWindow{nullptr};
        };

        struct CachedImageSlot
        {
            int index{-1};
            std::shared_ptr<const cache::CachedThumbnail> image;
            bool prefetched{};
        };

        struct CompareTileState
        {
            int itemIndex{-1};
            int pendingItemIndex{-1};
            std::uint64_t requestGeneration{};
            std::wstring filePath;
            std::wstring pendingFilePath;
            std::shared_ptr<const cache::CachedThumbnail> image;
            Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
            std::weak_ptr<const cache::CachedThumbnail> displayPixels;
            CompareTileMetadata metadata;
            NormalizedImageCenter imageCenter;
            double zoomRatio{1.0};
            int rotationQuarterTurns{};
            bool loading{};
            std::wstring errorMessage;
        };

        struct CompareAsyncState
        {
            std::atomic_uint64_t sessionGeneration{};
            std::array<std::atomic_uint64_t, 4> tileRequestGenerations{};
        };

        struct MenuDrawItemData
        {
            std::wstring text;
            bool separator{};
        };
        struct HistogramReady
        {
            std::uint64_t generation{};
            int index{-1};
            cache::ThumbnailCacheKey identity;
            std::shared_ptr<const cache::CachedThumbnail> source;
            ui::DetailsPanelHistogram::Result bins;
            std::wstring error;
        };

        bool RegisterWindowClass() const;
        void UpdateWindowTitle() const;
        void LoadCurrentImageAsync(LoadReason reason);
        void Navigate(int delta);
        void PromptForItemNumber();
        void NavigateToIndex(int targetIndex, bool forward, bool slideshowNavigation = false);
        int NavigationDeltaForPoint(POINT point) const noexcept;
        bool SetNavigationCursorForPoint(POINT point);
        void PrepareForImageChange(bool keepDisplayedImage = false);
        std::wstring_view PendingActivityText(bool includeInitialImageLoad) const;
        void ResetCachedImageSlots();
        void ResetPrefetchStatistics();
        int BasePrefetchRadius() const noexcept;
        int EffectivePrefetchRadius() const noexcept;
        void ScheduleAdjacentPrefetch(std::uint64_t navigationGeneration);
        void StartPrefetch(int index, std::uint64_t navigationGeneration);
        void SetCurrentImageSlot(int index,
                                 std::shared_ptr<const cache::CachedThumbnail> image,
                                 bool prefetched);
        void ClearCurrentMetadata(bool invalidateRequest = true);
        void LoadMetadataAsyncForIndex(int index);
        void ReapCompletedBackgroundTasks();
        void WaitForBackgroundTasks();
        void LogPrefetchStats() const;
        void ZoomBy(double factor, const POINT* anchorPoint = nullptr);
        void CompleteSmoothZoom();
        void FitToWindow();
        void FitToHeight();
        void FitToWidth();
        void SetActualSize();
        void RotateLeft();
        void RotateRight();
        void ToggleCompareMode();
        void ActivateComparedImage();
        bool CycleCompareCandidate(int direction);
        bool CycleAdjacentCompareCandidate(int direction);
        void ExitCompareForNavigation();
        void FocusCompareTileInternal(std::size_t tileIndex);
        void CaptureFocusedCompareView();
        void ApplyCompareViewToTiles();
        void RequestCompareTileImage(std::size_t tileIndex, int itemIndex, bool preserveCurrent);
        RECT CompareTileClientRect(std::size_t tileIndex) const;
        void EndCompareSessionPromoteFocused();
        void DrawCompareSession(ID2D1RenderTarget* renderTarget, float clientWidth, float clientHeight);
        void DrawCompareSessionGdi(HDC dc, const RECT& clientRect);
        void ToggleInfoOverlays();
        HMONITOR ResolveTargetMonitor(HMONITOR preferredMonitor) const noexcept;
        void SetWindowFitMode(WindowFitMode mode);
        bool ResizeWindowForFitMode(WindowFitMode mode, bool preservePosition);
        bool CurrentImageFitsWorkArea() const noexcept;
        void RefreshWindowFitForCurrentImage();
        void RestoreRegularWindowPlacement();
        void SetFullScreen(bool enabled, HMONITOR targetMonitor = nullptr);
        void ToggleFullScreen();
        void ApplyFullMetadataVisible(bool visible);
        void RefreshOverlayContent();
        void RefreshHistogram();
        void DrainHistogramResults(HWND window);
        LRESULT HandleHistogramReadyMessage(LPARAM lParam);
        std::shared_ptr<const cache::CachedThumbnail> OverlayImage() const;
        int OverlayImageIndex() const noexcept;
        std::wstring OverlayPaneText(OverlayPane pane, int width, int height, int zoom, bool presentingRawHdr = false) const;
        void DrawOverlaysGdi(HDC dc) const;
        void AdvanceSlideshow();
        void ShowNavigationMessage(std::wstring message);
        void ShowWraparoundMessage(bool forward);
        void NavigateToBoundary(bool first);
        void ClearWraparoundMessage();
        void ShowContextMenu(POINT screenPoint);
        void MeasureContextMenuItem(MEASUREITEMSTRUCT* measureItem) const;
        void DrawContextMenuItem(const DRAWITEMSTRUCT& drawItem) const;
        void PrepareContextMenuForOwnerDraw(
            HMENU menu,
            std::vector<std::unique_ptr<MenuDrawItemData>>& storage) const;
        void DispatchContextMenuCommand(UINT commandId);
        int DisplayedImageIndex() const noexcept;
        void QueueTransitionFromCurrent(bool forward, bool slideshowNavigation = false);
        void BeginTransitionFromPending();
        void StopTransition(bool clearPending = true);
        TransitionStyle ResolveActiveTransitionStyle() noexcept;
        void ResetViewState(bool preserveFitMode = false);
        RECT InfoOverlayTopPanelRect() const noexcept;
        bool PaintHdrFrame();
        std::shared_ptr<const ViewerRawHdrFrame> CurrentRawHdrFrame(bool canPresent);
        struct HdrOverlayContext
        {
            const ViewerRawHdrFrame& frame;
            ID2D1SolidColorBrush* fill{};
            ID2D1SolidColorBrush* border{};
            ID2D1SolidColorBrush* text{};
            float sdrWhiteScale{1.0f};
        };
        void DrawInfoOverlays(ID2D1RenderTarget* renderTarget,
                      float clientWidth,
                      float clientHeight,
                      int rotatedWidth,
                      int rotatedHeight,
                      int zoomPercent,
                      const cache::CachedThumbnail* compareImage,
                      CompareDirection activeCompareDirection,
                      bool topOnly,
                      const HdrOverlayContext* hdr = nullptr) const;
        void CalculatePanLimits(double& maxPanX, double& maxPanY) const;
        void ClampPanOffsets();
        bool CanPanHorizontally() const;
        bool CanPanVertically() const;
        CompareDirection ResolveCompareDirection(CompareDirection preferred) const noexcept;
        int CompareIndexForDirection(CompareDirection direction) const noexcept;
        int ActiveCompareIndex() const noexcept;
        double FitScaleForImage(const cache::CachedThumbnail& image, const RECT& clientRect) const;
        double FitHeightScaleForImage(const cache::CachedThumbnail& image, const RECT& clientRect) const;
        double FitWidthScaleForImage(const cache::CachedThumbnail& image, const RECT& clientRect) const;
        double FitScaleForClient(const RECT& clientRect) const;
        double FitHeightScaleForClient(const RECT& clientRect) const;
        double FitWidthScaleForClient(const RECT& clientRect) const;
        double EffectiveScaleForClient(const RECT& clientRect) const;
        void DrawImageBitmap(ID2D1RenderTarget* renderTarget,
                             ID2D1Bitmap* bitmap,
                             const cache::CachedThumbnail& image,
                             const RECT& clientRect,
                             float opacity,
                             float scaleMultiplier,
                             float offsetX,
                             float offsetY) const;
        bool DrawImageEffect(ID2D1RenderTarget* renderTarget,
                             ID2D1Image* imageSource,
                             const cache::CachedThumbnail& image,
                             const RECT& clientRect,
                             float opacity,
                             float scaleMultiplier,
                             float offsetX,
                             float offsetY,
                             D2D1_SIZE_F actualImageSize = {}) const;
        void RequestRepaint() const;
                    void RequestInfoOverlayRepaint();
        void NotifyZoomChanged(int zoomPercent);
        void NotifyActivityChanged(bool isActive) const;
        void NotifyCurrentItemChanged() const;
        void EnsureD2DRenderTarget();
        std::shared_ptr<const cache::CachedThumbnail> ImageForDisplay(
            int itemIndex, std::shared_ptr<const cache::CachedThumbnail> source) const;
        void ReleaseD2DResources();
        void RebuildD2DBrushes();
        void RebuildD2DTextFormats();
        LRESULT HandleDecodedImageMessage(LPARAM lParam);
        LRESULT HandleCompareTileReadyMessage(LPARAM lParam);
        LRESULT HandlePrefetchImageMessage(LPARAM lParam);
        LRESULT HandleMetadataReadyMessage(LPARAM lParam);
        LRESULT HandleMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
        static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

        HINSTANCE instance_{};
        HWND owner_{};
        HWND hwnd_{};
        std::vector<browser::BrowserItem> items_;
        std::vector<CompareTileState> compareTiles_;
        std::vector<CompareTileMetadata> compareCandidateMetadata_;
        std::shared_ptr<CompareAsyncState> compareAsyncState_;
        std::size_t focusedCompareTile_{};
        std::uint64_t compareSessionGeneration_{};
        bool compareSessionActive_{};
        bool compareViewsSynchronized_{true};
        int currentIndex_{-1};
        bool darkTheme_{};
        util::AppTextSize appTextSize_{util::kDefaultAppTextSize};
        HFONT menuFont_{};
        bool loading_{};
        std::wstring errorMessage_;
        util::ResourceProfile resourceProfile_{util::ResourceProfile::Balanced};
        int prefetchDepthOverride_{util::kAutomaticPrefetchDepth};
        bool memoryPressureActive_{};
        std::shared_ptr<const cache::CachedThumbnail> currentImage_;
        CachedImageSlot currentSlot_;
        CachedImageSlot previousSlot_;
        CachedImageSlot nextSlot_;
        std::shared_ptr<AsyncState> asyncState_;
        HBRUSH backgroundBrush_{};
        std::shared_ptr<const cache::CachedThumbnail> statusArt_;
        HCURSOR previousNavigationCursor_{};
        HCURSOR nextNavigationCursor_{};
        ZoomMode zoomMode_{ZoomMode::Fit};
        double customZoomScale_{1.0};
        int currentZoomPercent_{};
        int rotationQuarterTurns_{};
        double panOffsetX_{};
        double panOffsetY_{};
        double smoothZoomTargetPanX_{};
        double smoothZoomTargetPanY_{};
        bool compareMode_{};
        CompareDirection compareDirection_{CompareDirection::Next};
        int pendingNavigationDelta_{};
        POINT pendingNavigationPoint_{};
        bool infoOverlaysVisible_{true};
        InfoOverlayTextSize infoOverlayTextSize_{InfoOverlayTextSize::Small};
        bool fullMetadataVisible_{};
        ViewerOverlaySettings overlaySettings_;
        std::shared_ptr<const cache::CachedThumbnail> histogramSource_;
        cache::ThumbnailCacheKey histogramIdentity_;
        std::shared_ptr<std::atomic_uint64_t> histogramGeneration_{std::make_shared<std::atomic_uint64_t>(0)};
        std::shared_ptr<std::atomic<std::shared_ptr<HistogramReady>>> histogramMailbox_{
            std::make_shared<std::atomic<std::shared_ptr<HistogramReady>>>()};
        ui::DetailsPanelHistogram::Result histogram_;
        bool histogramLoading_{};
        std::wstring histogramError_;
        std::atomic_uint64_t metadataRequestId_{0};
        bool metadataLoading_{};
        int currentMetadataIndex_{-1};
        std::shared_ptr<const services::ImageMetadata> currentMetadata_;
        std::wstring currentMetadataText_;
        MouseWheelBehavior mouseWheelBehavior_{MouseWheelBehavior::Zoom};
        bool keyboardPanningInverted_{};
        EscapeKeyBehavior escapeKeyBehavior_{EscapeKeyBehavior::ExitFullScreen};
        bool panning_{};
        POINT lastPanPoint_{};
        bool fullScreen_{};
        bool hasWindowedStateToRestore_{};
        WindowFitMode windowFitMode_{WindowFitMode::Regular};
        bool hasRegularPlacementBeforeFit_{};
        WINDOWPLACEMENT regularPlacementBeforeFit_{sizeof(WINDOWPLACEMENT)};
        bool slideshowActive_{};
        UINT slideshowIntervalMs_{3000};
        UINT_PTR slideshowTimerId_{};
        TransitionStyle transitionStyle_{TransitionStyle::Crossfade};
        TransitionStyle activeTransitionStyle_{TransitionStyle::Crossfade};
        UINT transitionDurationMs_{350};
        bool manualTransitionEnabled_{true};
        std::mt19937 transitionRandomEngine_{std::random_device{}()};
        bool transitionActive_{};
        bool transitionForward_{true};
        std::chrono::steady_clock::time_point transitionStartedAt_{};
        std::shared_ptr<const cache::CachedThumbnail> transitionFromImage_;
        std::weak_ptr<const cache::CachedThumbnail> transitionFromDisplayImage_;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> transitionFromBitmap_;
        int transitionFromIndex_{-1};
        std::shared_ptr<const cache::CachedThumbnail> pendingTransitionFromImage_;
        std::weak_ptr<const cache::CachedThumbnail> pendingTransitionFromDisplayImage_;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> pendingTransitionFromBitmap_;
        int pendingTransitionFromIndex_{-1};
        bool pendingTransitionForward_{true};
        bool pendingTransitionIsSlideshowNavigation_{};
        UINT_PTR transitionTimerId_{};
        DWORD windowedStyle_{};
        DWORD windowedExStyle_{};
        WINDOWPLACEMENT windowedPlacement_{sizeof(WINDOWPLACEMENT)};
        std::atomic_uint64_t prefetchRequestCount_{0};
        std::atomic_uint64_t prefetchCompletedCount_{0};
        std::atomic_uint64_t prefetchCancelledCount_{0};
        std::atomic_uint64_t prefetchHitCount_{0};
        std::atomic_uint64_t prefetchMissCount_{0};
        int slideshowNextPrefetchIndex_{-1};
        std::uint64_t slideshowNextPrefetchGeneration_{};
        bool slideshowAdvancePending_{};
        LoadReason pendingLoadReason_{LoadReason::Navigation};
        std::chrono::steady_clock::time_point pendingLoadStartedAt_{};
        bool pendingLoadActive_{};
        bool preserveDisplayedImageWhileLoading_{};
        std::wstring fileOperationActivity_;
        std::chrono::steady_clock::time_point fileOperationActivityStartedAt_{};
        std::wstring wraparoundMessage_;
        UINT_PTR wraparoundTimerId_{};
        mutable RepaintMode repaintMode_{RepaintMode::Full};
        std::unique_ptr<hyperbrowse::util::BackgroundExecutor> backgroundExecutor_;
        std::unique_ptr<services::DisplayColorService> displayColors_;
        std::unique_ptr<ViewerHdrProbe> hdrProbe_;
        std::unique_ptr<ViewerRawHdr> rawHdr_;
        const bool hdrChartRequested_;

        Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> d2dRenderTarget_;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> d2dBackgroundBrush_;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> d2dTextBrush_;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> d2dMutedTextBrush_;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> d2dPanelFillBrush_;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> d2dPanelBorderBrush_;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> d2dMetadataPanelFillBrush_;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> d2dMetadataPanelBorderBrush_;
        Microsoft::WRL::ComPtr<IDWriteTextFormat> d2dNameFormat_;
        Microsoft::WRL::ComPtr<IDWriteTextFormat> d2dInfoFormat_;
        Microsoft::WRL::ComPtr<IDWriteTextFormat> d2dBottomInfoFormat_;
        Microsoft::WRL::ComPtr<IDWriteTextFormat> d2dMetadataFormat_;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> d2dCurrentImageBitmap_;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> d2dCompareImageBitmap_;
        std::weak_ptr<const cache::CachedThumbnail> d2dCurrentDisplayImage_;
        std::weak_ptr<const cache::CachedThumbnail> d2dCompareDisplayImage_;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> d2dStatusArtBitmap_;
        int d2dCurrentImageIndex_{-1};
        int d2dCompareImageIndex_{-1};

        double smoothZoomTarget_{1.0};
        double smoothZoomCurrent_{1.0};
        UINT_PTR smoothZoomTimerId_{};
        static constexpr UINT_PTR kSmoothZoomTimerId = 9002;
        static constexpr UINT kSmoothZoomIntervalMs = 16;
        static constexpr UINT_PTR kTransitionTimerId = 9003;
        static constexpr UINT kTransitionIntervalMs = 16;
        static constexpr UINT_PTR kWraparoundTimerId = 9004;
        static constexpr UINT kWraparoundMessageDurationMs = 2500;
        static constexpr UINT_PTR kImageLoadFeedbackTimerId = 9005;
        static constexpr UINT_PTR kFileOperationFeedbackTimerId = 9006;
        static constexpr std::chrono::milliseconds kActivityFeedbackDelay{250};
    };
}
