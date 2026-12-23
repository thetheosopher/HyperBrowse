#include "smoke_support.h"
#include "smoke_scenarios.h"

#include <cmath>
#include <future>
#include <DirectXPackedVector.h>
#include <map>
#include <numeric>
#include <psapi.h>
#include <tuple>

#include "viewer/ViewerOverlay.h"
#include "viewer/ViewerOverlayDialog.h"
#include "viewer/ViewerHdrProbe.h"
#include "viewer/ViewerRawHdr.h"
#include "viewer/ViewerWindowInternal.h"
#include "ui/SystemTheme.h"

namespace hyperbrowse::viewer
{
    struct ViewerHdrProbeTestAccess
    {
        static ID3D11Device* Device(const ViewerHdrProbeSurface& surface) { return surface.device_.Get(); }
        static ID3D11DeviceContext* Context(const ViewerHdrProbeSurface& surface) { return surface.immediateContext_.Get(); }
        static IDXGISwapChain1* SwapChain(const ViewerHdrProbeSurface& surface) { return surface.swapChain_.Get(); }
        static ID2D1Bitmap1* PhotoBitmap(const ViewerHdrProbeSurface& surface) { return surface.photoBitmap_.Get(); }
    };

    struct ViewerOverlayTestAccess
    {
        static auto Layout(const ViewerWindow& window) { return window.CurrentOverlayLayout(); }
        static auto Bins(const ViewerWindow& window) { return window.histogram_; }
        static bool Loading(const ViewerWindow& window) { return window.histogramLoading_; }
        static auto Source(const ViewerWindow& window) { return window.histogramSource_; }
        static auto DisplaySource(const ViewerWindow& window) { return window.OverlayImage(); }
        static bool ImageLoading(const ViewerWindow& window) { return window.loading_; }
        static bool PaintedImage(const ViewerWindow& window, int index) { return window.d2dCurrentImageIndex_ == index; }
        static auto RawHdrFrame(const ViewerWindow& window) { return window.rawHdr_->frame_; }
        static bool RawHdrPending(const ViewerWindow& window) { return window.rawHdr_->job_ != nullptr; }
        static bool RawHdrAttemptFinished(const ViewerWindow& window)
        {
            return window.rawHdr_->attempted_ && !window.rawHdr_->job_;
        }
        static auto ViewGeometry(const ViewerWindow& window)
        {
            return std::tuple{window.CurrentZoomPercent(), window.rotationQuarterTurns_, window.panOffsetX_, window.panOffsetY_};
        }
        static auto ActivityText(const ViewerWindow& window) { return window.PendingActivityText(false); }
        static auto HistogramText(const ViewerWindow& window) { return window.OverlayPaneText(OverlayPane::Histogram, 0, 0, 0); }
        static auto MetadataText(const ViewerWindow& window) { return window.OverlayPaneText(OverlayPane::FullMetadata, 0, 0, 0); }
        static bool MetadataReady(const ViewerWindow& window)
        {
            return !window.metadataLoading_ && window.currentMetadataIndex_ == window.OverlayImageIndex()
                && !window.currentMetadataText_.empty();
        }
        static bool HasEllipsisTrimming(const ViewerWindow& window)
        {
            auto& renderer = render::D2DRenderer::Instance();
            for (auto* format : {window.d2dNameFormat_.Get(), window.d2dInfoFormat_.Get(),
                                 window.d2dBottomInfoFormat_.Get(), window.d2dMetadataFormat_.Get()})
            {
                if (!format) return false;
                DWRITE_TRIMMING trimming{};
                Microsoft::WRL::ComPtr<IDWriteInlineObject> sign;
                if (FAILED(format->GetTrimming(&trimming, sign.GetAddressOf())) || !sign
                    || trimming.granularity != DWRITE_TRIMMING_GRANULARITY_CHARACTER) return false;
                if (format == window.d2dMetadataFormat_.Get()) continue;
                const auto layout = renderer.CreateTextLayout(std::wstring(512, L'W'), format, 120, 100);
                DWRITE_LINE_METRICS line{};
                UINT32 count{};
                if (!layout || FAILED(layout->GetLineMetrics(&line, 1, &count)) || count != 1 || !line.isTrimmed)
                    return false;
            }
            return true;
        }
        static auto PartialBounds(ViewerWindow& window)
        {
            const auto bounds = window.InfoOverlayTopPanelRect();
            window.RequestInfoOverlayRepaint();
            return bounds;
        }
        static void Command(ViewerWindow& window, UINT id) { window.DispatchContextMenuCommand(id); }
        static void Menu(ViewerWindow& window)
        {
            RECT rect{};
            GetWindowRect(window.Hwnd(), &rect);
            window.ShowContextMenu({rect.left + 100, rect.top + 100});
        }
        static void Focus(ViewerWindow& window, std::size_t tile) { window.FocusCompareTileInternal(tile); }
        static void Navigate(ViewerWindow& window, int index) { window.NavigateToIndex(index, index > window.currentIndex_); }
        static bool RejectStale(ViewerWindow& window)
        {
            auto stale = std::make_shared<ViewerWindow::HistogramReady>();
            stale->generation = window.histogramGeneration_->load() - 1;
            stale->source = window.OverlayImage();
            stale->index = window.OverlayImageIndex();
            stale->bins.peak = 999999;
            window.histogramMailbox_->store(stale);
            const auto before = window.histogram_.peak;
            window.HandleHistogramReadyMessage(0);
            return before == window.histogram_.peak;
        }
        static bool RejectWrongIdentity(ViewerWindow& window)
        {
            auto stale = std::make_shared<ViewerWindow::HistogramReady>();
            stale->generation = window.histogramGeneration_->load();
            stale->source = window.OverlayImage();
            stale->index = window.OverlayImageIndex();
            stale->identity.filePath = L"C:\\not-the-displayed-image.png";
            stale->bins.peak = 999999;
            window.histogramMailbox_->store(stale);
            const auto before = window.histogram_.peak;
            window.HandleHistogramReadyMessage(0);
            return before == window.histogram_.peak;
        }
        static bool PaintGdi(ViewerWindow& window)
        {
            RECT client{};
            GetClientRect(window.Hwnd(), &client);
            HDC screen = GetDC(window.Hwnd());
            HDC dc = CreateCompatibleDC(screen);
            HBITMAP bitmap = CreateCompatibleBitmap(screen, (std::max)(1L, client.right), (std::max)(1L, client.bottom));
            ReleaseDC(window.Hwnd(), screen);
            if (!dc || !bitmap)
            {
                if (dc) DeleteDC(dc);
                if (bitmap) DeleteObject(bitmap);
                return false;
            }
            const auto previous = SelectObject(dc, bitmap);
            window.DrawOverlaysGdi(dc);
            const auto layout = window.CurrentOverlayLayout();
            const auto& histogram = layout[static_cast<std::size_t>(OverlayPane::Histogram)];
            bool plotAtTop = true;
            if (histogram.visibility == OverlayVisibility::Shown && window.histogram_.visible)
            {
                const auto bounds = ViewerOverlayTextRect(histogram.rect,
                    ViewerOverlayMetricsForWindow(window.Hwnd(), window.infoOverlayTextSize_), OverlayPane::Histogram);
                plotAtTop = GetPixel(dc, static_cast<int>(std::ceil(bounds.left)), static_cast<int>(std::ceil(bounds.top)))
                    == PanelBorderColor(window.darkTheme_);
            }
            SelectObject(dc, previous);
            DeleteObject(bitmap);
            DeleteDC(dc);
            return plotAtTop;
        }
        static bool PaintHdrHistogram(ViewerWindow& window)
        {
            RECT client{};
            GetClientRect(window.Hwnd(), &client);
            auto* factory = render::D2DRenderer::Instance().D2DFactory();
            const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96.0f, 96.0f);
            Microsoft::WRL::ComPtr<ID2D1DCRenderTarget> renderTarget;
            tests::smoke::Expect(factory && SUCCEEDED(factory->CreateDCRenderTarget(&properties, renderTarget.GetAddressOf())),
                                 "Could not create the offscreen histogram render target");
            HDC screen = GetDC(window.Hwnd());
            HDC dc = CreateCompatibleDC(screen);
            HBITMAP bitmap = CreateCompatibleBitmap(screen, client.right, client.bottom);
            ReleaseDC(window.Hwnd(), screen);
            if (!dc || !bitmap)
            {
                if (dc) DeleteDC(dc);
                if (bitmap) DeleteObject(bitmap);
                return false;
            }
            const auto previous = SelectObject(dc, bitmap);
            const auto verify = [&]
            {
                Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> fill, border, text;
                if (FAILED(renderTarget->BindDC(dc, &client))
                    || FAILED(renderTarget->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), fill.GetAddressOf()))
                    || FAILED(renderTarget->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Lime), border.GetAddressOf()))
                    || FAILED(renderTarget->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), text.GetAddressOf())))
                    return false;
                const auto placement = window.CurrentOverlayLayout()[static_cast<std::size_t>(OverlayPane::Histogram)];
                if (placement.visibility != OverlayVisibility::Shown) return false;
                const auto metrics = ViewerOverlayMetricsForWindow(window.Hwnd(), window.infoOverlayTextSize_);
                const auto content = ViewerOverlayTextRect(placement.rect, metrics, OverlayPane::Histogram);
                ViewerRawHdrFrame frame;
                std::fill_n(frame.luminanceHistogram.begin() + 180, 41, 100u);
                std::fill_n(frame.rgbHistograms[0].begin() + 20, 21, 50u);
                std::fill_n(frame.rgbHistograms[1].begin() + 75, 21, 75u);
                std::fill_n(frame.rgbHistograms[2].begin() + 140, 21, 125u);
                const ViewerWindow::HdrOverlayContext hdr{frame, fill.Get(), border.Get(), text.Get()};
                renderTarget->SetDpi(96.0f, 96.0f);
                renderTarget->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
                renderTarget->BeginDraw();
                renderTarget->Clear(D2D1::ColorF(D2D1::ColorF::Blue));
                window.DrawInfoOverlays(renderTarget.Get(), 0, 0, 64, 32, 100, nullptr, window.compareDirection_, false, &hdr);
                if (FAILED(renderTarget->EndDraw())) return false;

                const auto width = content.right - content.left - 1.0f;
                const auto markerX = static_cast<int>(content.left + width * 0.4f);
                const auto markerY = static_cast<int>((content.top + content.bottom) / 2);
                const auto hasPixel = [&](int x, int y, int dx, int dy, const auto& matches)
                {
                    for (int delta = -1; delta <= 1; ++delta)
                        if (matches(GetPixel(dc, x + delta * dx, y + delta * dy))) return true;
                    return false;
                };
                const auto traceAt = [&](float bin, float count, const auto& matches)
                {
                    const float plotBottom = content.bottom - metrics.topInfoHeight;
                    const float plotHeight = plotBottom - content.top - metrics.topInfoHeight - 1.0f;
                    return hasPixel(static_cast<int>(content.left + width * bin / 255.0f),
                        static_cast<int>(plotBottom - plotHeight * count / 125.0f), 0, 1, matches);
                };
                const bool guide = hasPixel(markerX, markerY, 1, 0, [](COLORREF pixel) { return pixel == RGB(0, 255, 0); });
                const bool luminance = traceAt(200.0f, 100.0f, [](COLORREF pixel) { return pixel == RGB(255, 255, 255); });
                const bool red = traceAt(30.0f, 50.0f, [](COLORREF p) { return GetRValue(p) > GetGValue(p) + 60; });
                const bool green = traceAt(85.0f, 75.0f, [](COLORREF p) { return GetGValue(p) > GetBValue(p) + 60; });
                const bool blue = traceAt(150.0f, 125.0f, [](COLORREF p) { return GetBValue(p) > GetRValue(p) + 60; });
                if (!guide || !luminance || !red || !green || !blue)
                    std::cerr << "HDR histogram offscreen marker and Y/R/G/B traces: "
                              << guide << ", " << luminance << ", " << red << ", " << green << ", " << blue << '\n';
                return guide && luminance && red && green && blue && GetPixel(dc, markerX - 3, markerY) == RGB(0, 0, 0);
            };
            const bool painted = verify();
            SelectObject(dc, previous);
            DeleteObject(bitmap);
            DeleteDC(dc);
            return painted;
        }
        static bool BlockWorkers(ViewerWindow& window, std::shared_future<void> signal)
        {
            for (int i = 0; i < 6; ++i)
                if (!window.backgroundExecutor_->Post([signal] { signal.wait(); })) return false;
            return true;
        }
    };
}

namespace hyperbrowse::tests::smoke
{
    namespace
    {
        using namespace hyperbrowse::viewer;

        void ExpectValidLayout(const OverlayLayout& layout, SIZE viewport, int margin)
        {
            for (std::size_t i = 0; i < kOverlayPaneCount; ++i)
            {
                if (layout[i].visibility != OverlayVisibility::Shown) continue;
                const auto& rect = layout[i].rect;
                Expect(rect.left >= margin && rect.top >= margin && rect.right <= viewport.cx - margin
                    && rect.bottom <= viewport.cy - margin, "Overlay escaped viewport bounds");
                for (std::size_t j = i + 1; j < kOverlayPaneCount; ++j)
                {
                    if (layout[j].visibility != OverlayVisibility::Shown) continue;
                    RECT overlap{};
                    Expect(!IntersectRect(&overlap, &rect, &layout[j].rect), "Overlay panes overlap");
                }
            }
        }

        void ExpectMatchingWidths(const OverlayLayout& layout, const ViewerOverlaySettings& settings,
                                  const OverlaySizes& sizes)
        {
            for (std::size_t i = 0; i < kOverlayPaneCount; ++i)
            {
                if (layout[i].visibility != OverlayVisibility::Shown) continue;
                LONG width{};
                for (std::size_t j = 0; j < kOverlayPaneCount; ++j)
                    if (layout[j].visibility == OverlayVisibility::Shown && settings.panes[i].corner == settings.panes[j].corner)
                        width = (std::max)(width, sizes[j].cx);
                Expect(layout[i].rect.right - layout[i].rect.left == width,
                    "Overlay stack did not use its widest visible pane");
                Expect(layout[i].rect.bottom - layout[i].rect.top == sizes[i].cy,
                    "Matching overlay widths changed pane height");
            }
        }

        void RunMatchingWidths()
        {
            ViewerOverlaySettings settings;
            for (auto& pane : settings.panes)
            {
                pane.corner = OverlayCorner::TopLeft;
                pane.windowedEnabled = pane.fullScreenEnabled = true;
            }
            const OverlaySizes sizes{{{220, 40}, {180, 40}, {500, 250}, {210, 60}}};
            settings.panes[2].windowedEnabled = false;
            auto layout = CalculateOverlayLayout({1200, 900}, settings, false, sizes, 16, 10);
            ExpectMatchingWidths(layout, settings, sizes);
            Expect(layout[0].rect.right - layout[0].rect.left == 220,
                "Disabled pane widened the corner stack");
            layout = CalculateOverlayLayout({1200, 900}, settings, true, sizes, 16, 10);
            ExpectMatchingWidths(layout, settings, sizes);
            Expect(layout[0].rect.right - layout[0].rect.left == 500,
                "Full-screen enabled pane did not widen its stack");
            layout = CalculateOverlayLayout({1200, 200}, settings, true, sizes, 16, 10);
            ExpectMatchingWidths(layout, settings, sizes);
            Expect(layout[2].visibility == OverlayVisibility::HiddenToFit
                && layout[0].rect.right - layout[0].rect.left == 220,
                "Suppressed pane kept widening the remaining stack");
            settings.panes[2].corner = settings.panes[3].corner = OverlayCorner::BottomRight;
            layout = CalculateOverlayLayout({1200, 900}, settings, true, sizes, 16, 10);
            ExpectMatchingWidths(layout, settings, sizes);
            Expect(layout[0].rect.right - layout[0].rect.left == 220
                && layout[2].rect.right - layout[2].rect.left == 500,
                "Independent corners were forced to share a width");
        }

        void RunLayoutAndPersistence()
        {
            ViewerOverlaySettings settings;
            Expect(!settings.panes[3].windowedEnabled && !settings.panes[3].fullScreenEnabled,
                "Histogram must default off in both modes");
            OverlaySizes sizes{{{220, 72}, {180, 48}, {250, 230}, {210, 180}}};
            for (auto& pane : settings.panes) pane.windowedEnabled = pane.fullScreenEnabled = true;
            for (int assignment = 0; assignment < 256; ++assignment)
            {
                int bits = assignment;
                for (auto& pane : settings.panes)
                {
                    pane.corner = static_cast<OverlayCorner>(bits % 4);
                    bits /= 4;
                }
                for (const SIZE viewport : {SIZE{1200, 900}, SIZE{450, 340}, SIZE{180, 90}, SIZE{1, 1}})
                {
                    const auto layout = CalculateOverlayLayout(viewport, settings, false, sizes, 16, 10);
                    ExpectValidLayout(layout, viewport, 16);
                    ExpectMatchingWidths(layout, settings, sizes);
                    const auto repeat = CalculateOverlayLayout(viewport, settings, false, sizes, 16, 10);
                    for (std::size_t i = 0; i < kOverlayPaneCount; ++i)
                        Expect(layout[i].visibility == repeat[i].visibility && EqualRect(&layout[i].rect, &repeat[i].rect),
                            "Overlay layout is nondeterministic");
                }
            }
            for (auto& pane : settings.panes) { pane.corner = OverlayCorner::BottomRight; pane.importance = OverlayImportance::Normal; }
            settings = NormalizeOverlaySettings(settings);
            auto layout = CalculateOverlayLayout({1000, 1000}, settings, false, sizes, 16, 10);
            Expect(layout[0].rect.bottom == 984 && layout[1].rect.bottom < layout[0].rect.top
                && layout[0].rect.right == layout[1].rect.right, "Bottom stack anchoring/order failed");
            MoveOverlayPane(settings, OverlayPane::Histogram, true);
            Expect(settings.panes[3].order == 2 && settings.panes[2].order == 3, "Move toward corner did not swap stack order");
            MoveOverlayPane(settings, OverlayPane::Histogram, false);
            Expect(settings.panes[3].order == 3, "Move away from corner did not swap stack order");
            sizes = {{{100, 100}, {100, 100}, {100, 100}, {100, 100}}};
            layout = CalculateOverlayLayout({160, 250}, settings, false, sizes, 16, 10);
            Expect(layout[0].visibility == OverlayVisibility::Shown && layout[1].visibility == OverlayVisibility::Shown
                && layout[2].visibility == OverlayVisibility::HiddenToFit && layout[3].visibility == OverlayVisibility::HiddenToFit,
                "Equal-importance retention order changed");
            settings.panes[2].importance = OverlayImportance::High;
            layout = CalculateOverlayLayout({160, 140}, settings, false, sizes, 16, 10);
            Expect(layout[2].visibility == OverlayVisibility::Shown && layout[0].visibility == OverlayVisibility::HiddenToFit,
                "Importance incorrectly follows stack order");
            layout = CalculateOverlayLayout({1000, 1000}, settings, false, sizes, 16, 10);
            for (const auto& pane : layout) Expect(pane.visibility == OverlayVisibility::Shown, "Suppressed pane did not restore");
            settings.masterVisible = false;
            settings.panes[1].windowedEnabled = false;
            layout = CalculateOverlayLayout({1000, 1000}, settings, false, sizes, 16, 10);
            Expect(layout[0].visibility == OverlayVisibility::MasterHidden && layout[1].visibility == OverlayVisibility::Disabled,
                "Disabled and master-hidden states were conflated");
            layout = CalculateOverlayLayout({1000, 1000}, settings, true, sizes, 16, 10);
            Expect(layout[1].visibility == OverlayVisibility::MasterHidden, "Per-mode visibility was lost");

            std::map<std::wstring, DWORD> values{{L"ViewerInfoOverlaysVisible", 0},
                {L"ViewerInfoOverlayTextSize", 2}, {L"ViewerFullMetadataVisible", 1},
                {L"ViewerWindowedFullMetadataVisible", 0}};
            const auto read = [&](std::wstring_view key, DWORD* value)
            {
                const auto found = values.find(std::wstring(key));
                if (found == values.end()) return false;
                *value = found->second;
                return true;
            };
            auto loaded = ViewerOverlayPersistence::Load(read);
            Expect(!loaded.masterVisible && loaded.textSize == InfoOverlayTextSize::Large
                && !loaded.panes[2].windowedEnabled && loaded.panes[2].fullScreenEnabled,
                "Legacy per-mode migration overwrote user choices");
            values[L"ViewerOverlayFullMetadataWindowedEnabled"] = 1;
            values[L"ViewerOverlayHistogramCorner"] = 99;
            values[L"ViewerOverlayHistogramImportance"] = 99;
            values[L"ViewerOverlayHistogramOrder"] = 99;
            values[L"ViewerInfoOverlayTextSize"] = 99;
            loaded = ViewerOverlayPersistence::Load(read);
            Expect(loaded.panes[2].windowedEnabled && loaded.panes[3].corner == OverlayCorner::BottomLeft
                && loaded.panes[3].importance == OverlayImportance::Normal && loaded.panes[3].order == 0
                && loaded.textSize == InfoOverlayTextSize::Small, "Malformed settings failed normalization");
            ViewerOverlayPersistence::Save(settings, [&](std::wstring_view key, DWORD value) { values[std::wstring(key)] = value; });
            Expect(ViewerOverlayPersistence::Load(read) == NormalizeOverlaySettings(settings), "Overlay persistence round trip failed");
            for (const UINT dpi : {96U, 144U, 192U})
                for (const auto text : {InfoOverlayTextSize::Small, InfoOverlayTextSize::Medium, InfoOverlayTextSize::Large})
                {
                    const SIZE viewport{MulDiv(1280, dpi, 96), MulDiv(800, dpi, 96)};
                    settings.masterVisible = true;
                    ExpectValidLayout(CalculateOverlayLayout(viewport, settings, false,
                        ViewerWindow::MeasureOverlaySizes(viewport, dpi, text), MulDiv(16, dpi, 96), MulDiv(10, dpi, 96)),
                        viewport, MulDiv(16, dpi, 96));
                }
            const auto metadataIndex = static_cast<std::size_t>(OverlayPane::FullMetadata);
            const SIZE shorterViewport{1280, 600};
            const SIZE tallerViewport{1280, 900};
            const LONG shorterMetadataHeight =
                ViewerWindow::MeasureOverlaySizes(shorterViewport, 96, InfoOverlayTextSize::Small)[metadataIndex].cy;
            const LONG tallerMetadataHeight =
                ViewerWindow::MeasureOverlaySizes(tallerViewport, 96, InfoOverlayTextSize::Small)[metadataIndex].cy;
            Expect(tallerMetadataHeight > shorterMetadataHeight
                && tallerMetadataHeight <= tallerViewport.cy - 32,
                "Metadata pane did not grow with the available viewport height");
        }

        void RunTextBounds()
        {
            auto& renderer = render::D2DRenderer::Instance();
            Expect(renderer.IsAvailable(), "DirectWrite is unavailable for overlay text bounds coverage");
            for (const UINT dpi : {96U, 120U, 144U, 192U, 240U})
                for (const auto size : {InfoOverlayTextSize::Small, InfoOverlayTextSize::Medium, InfoOverlayTextSize::Large})
                {
                    const auto metrics = ViewerOverlayMetricsForDpi(dpi, size);
                    const auto name = renderer.CreateTextFormat(L"Segoe UI", metrics.nameFontSize, DWRITE_FONT_WEIGHT_SEMI_BOLD);
                    const auto info = renderer.CreateTextFormat(L"Segoe UI", metrics.infoFontSize);
                    const auto status = renderer.CreateTextFormat(L"Segoe UI", metrics.bottomInfoFontSize, DWRITE_FONT_WEIGHT_SEMI_BOLD);
                    const auto sizes = ViewerWindow::MeasureOverlaySizes({MulDiv(1600, dpi, 96), MulDiv(1000, dpi, 96)}, dpi, size);
                    const auto expectFits = [&](std::wstring_view text, IDWriteTextFormat* format,
                                                float width, float height)
                    {
                        const auto layout = renderer.CreateTextLayout(text, format, width, height);
                        DWRITE_TEXT_METRICS textMetrics{};
                        Expect(layout && SUCCEEDED(layout->GetMetrics(&textMetrics)),
                            "Unable to measure overlay text");
                        Expect(textMetrics.height <= height + 0.01f,
                            "Overlay content bounds clip a complete line of text: dpi=" + std::to_string(dpi)
                                + ", size=" + std::to_string(static_cast<int>(size))
                                + ", font=" + std::to_string(format->GetFontSize())
                                + ", required=" + std::to_string(textMetrics.height)
                                + ", available=" + std::to_string(height));
                    };
                    for (std::size_t i = 0; i < kOverlayPaneCount; ++i)
                    {
                        const auto pane = static_cast<OverlayPane>(i);
                        const RECT panel{0, 0, sizes[i].cx, sizes[i].cy};
                        const auto bounds = ViewerOverlayTextRect(panel, metrics, pane);
                        const float width = bounds.right - bounds.left;
                        const float height = bounds.bottom - bounds.top;
                        if (pane == OverlayPane::Histogram)
                            expectFits(L"Loading histogram...", info.Get(), width, height);
                        else if (pane == OverlayPane::ImageStatus)
                            expectFits(L"780 x 1200 | 64% | Fit", status.Get(), width, height);
                        else
                        {
                            expectFits(L"Image gjpqy.png", name.Get(), width, metrics.topNameHeight);
                            if (pane == OverlayPane::FileInformation)
                                expectFits(L"1 / 61 | JPG | 536.6 KB", info.Get(), width, height - metrics.topNameHeight);
                        }
                        LOGFONTW font{};
                        font.lfHeight = -static_cast<LONG>(std::lround(metrics.infoFontSize));
                        wcscpy_s(font.lfFaceName, L"Segoe UI");
                        HFONT gdiFont = CreateFontIndirectW(&font);
                        HDC dc = CreateCompatibleDC(nullptr);
                        Expect(gdiFont && dc, "Unable to create GDI overlay text metrics resources");
                        const auto oldFont = SelectObject(dc, gdiFont);
                        TEXTMETRICW textMetrics{};
                        const bool measured = GetTextMetricsW(dc, &textMetrics) != FALSE;
                        SelectObject(dc, oldFont);
                        DeleteDC(dc);
                        DeleteObject(gdiFont);
                        const float rowHeight = pane == OverlayPane::ImageStatus || pane == OverlayPane::Histogram ? height
                            : (std::min)(metrics.topNameHeight, height - metrics.topNameHeight);
                        Expect(measured && textMetrics.tmHeight <= std::floor(rowHeight),
                            "GDI overlay content bounds clip a complete line of text: dpi=" + std::to_string(dpi)
                                + ", size=" + std::to_string(static_cast<int>(size))
                                + ", pane=" + std::to_string(i));
                    }
                }
        }

        void RunHistogramComputation()
        {
            const unsigned char pixels[]{0, 0, 255, 255, 0, 255, 0, 255, 255, 0, 0, 255, 8, 8, 8, 255};
            ui::DetailsPanelHistogram::Result bins;
            Expect(ui::DetailsPanelHistogram::ComputePixels(pixels, 1, 1, 4, &bins)
                && bins.red[255] == 1 && bins.green[0] == 1 && bins.blue[0] == 1 && bins.peak == 1,
                "Shared RGB histogram computed incorrect solid-color bins");
            Expect(ui::DetailsPanelHistogram::ComputePixels(pixels, 2, 2, 8, &bins)
                && bins.red[255] == 1 && bins.green[255] == 1 && bins.blue[255] == 1
                && bins.red[0] == 2 && bins.green[0] == 2 && bins.blue[0] == 2 && bins.red[8] == 1 && bins.peak == 2,
                "Shared RGB histogram computed incorrect mixed-pixel bins");
            Expect(!ui::DetailsPanelHistogram::ComputePixels(nullptr, 2, 2, 8, &bins) && !bins.visible,
                "Histogram failure left stale bins visible");
            Expect(!ui::DetailsPanelHistogram::ComputePixels(pixels, 2, 2, 4, &bins),
                "Histogram accepted a truncated stride");
            int rows{};
            Expect(!ui::DetailsPanelHistogram::ComputePixels(pixels, 2, 2, 8, &bins, [&] { return ++rows == 2; })
                && !bins.visible && bins.red[255] == 0, "Cancelled histogram exposed partial bins");
        }

        struct DialogProbe
        {
            bool apply{};
            bool found{};
            bool nativeControls{};
            bool summary{};
            bool accessible{};
            bool editable{};
            bool dpiAdapted{};
            ULONGLONG deadline{};
            bool geometry{};
            bool previewPaint{};
            std::string geometryError;
            bool ok{};
            bool editAfterApply{};
            bool cleanClose{};
            bool dirtyState{};
        };

        bool CheckOverlayDialogGeometry(HWND dialog, std::string& error)
        {
            const HWND content = GetDlgItem(dialog, 120);
            if (GetWindowTextLengthW(content) != 0)
            {
                error = "Scroll host paints a caption behind its controls";
                return false;
            }
            std::vector<std::pair<int, RECT>> controls;
            for (const int id : {100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111,
                                 200, 201, 202, 203, 204, 205})
            {
                const HWND control = GetDlgItem(content, id);
                RECT rect{};
                GetWindowRect(control, &rect);
                MapWindowPoints(nullptr, content, reinterpret_cast<POINT*>(&rect), 2);
                for (const auto& [other, bounds] : controls)
                {
                    RECT overlap{};
                    if (IntersectRect(&overlap, &rect, &bounds))
                    {
                        error = "Overlapping overlay dialog controls " + std::to_string(other) + " and " + std::to_string(id);
                        return false;
                    }
                }
                controls.emplace_back(id, rect);
                if (id == 100 || id == 110) continue;
                wchar_t text[1200]{};
                GetWindowTextW(control, text, 1200);
                const HDC dc = GetDC(control);
                const auto previous = SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(control, WM_GETFONT, 0, 0)));
                RECT measured{0, 0, rect.right - rect.left, 0};
                if (id == 101 || id == 102 || id == 108)
                {
                    TEXTMETRICW metrics{};
                    GetTextMetricsW(dc, &metrics);
                    measured.right -= metrics.tmHeight + 8;
                }
                DrawTextW(dc, text, -1, &measured, DT_CALCRECT | DT_WORDBREAK);
                SelectObject(dc, previous);
                ReleaseDC(control, dc);
                if (measured.bottom > rect.bottom - rect.top)
                {
                    error = "Overlay dialog control clips text: " + std::to_string(id)
                        + ", required height=" + std::to_string(measured.bottom)
                        + ", available=" + std::to_string(rect.bottom - rect.top)
                        + ", width=" + std::to_string(rect.right - rect.left);
                    return false;
                }
            }
            RECT body{}, client{};
            GetWindowRect(content, &body);
            MapWindowPoints(nullptr, dialog, reinterpret_cast<POINT*>(&body), 2);
            GetClientRect(dialog, &client);
            std::vector<RECT> footerButtons;
            for (const int id : {112, IDOK, IDCANCEL, 113})
            {
                RECT rect{};
                GetWindowRect(GetDlgItem(dialog, id), &rect);
                MapWindowPoints(nullptr, dialog, reinterpret_cast<POINT*>(&rect), 2);
                if (rect.top < body.bottom || rect.bottom > client.bottom || rect.left < 0 || rect.right > client.right)
                {
                    error = "Overlay dialog footer button is obscured";
                    return false;
                }
                for (const auto& other : footerButtons)
                {
                    RECT overlap{};
                    if (IntersectRect(&overlap, &rect, &other))
                    {
                        error = "Overlay dialog footer buttons overlap";
                        return false;
                    }
                }
                footerButtons.push_back(rect);
            }
            return true;
        }

        bool CheckOverlayPreviewPainting(HWND dialog)
        {
            constexpr LONG width = 520, height = 300;
            const HDC dc = CreateCompatibleDC(nullptr);
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = width;
            info.bmiHeader.biHeight = -height;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            void* pixels{};
            const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
            if (!dc || !bitmap)
            {
                if (bitmap) DeleteObject(bitmap);
                if (dc) DeleteDC(dc);
                return false;
            }
            const auto previous = SelectObject(dc, bitmap);
            auto* buffer = static_cast<std::uint32_t*>(pixels);
            constexpr std::uint32_t sentinel = 0x00c020e0;
            std::fill_n(buffer, width * height, sentinel);
            DRAWITEMSTRUCT draw{};
            draw.CtlType = ODT_STATIC;
            draw.CtlID = 110;
            draw.hwndItem = GetDlgItem(GetDlgItem(dialog, 120), 110);
            draw.hDC = dc;
            draw.rcItem = {70, 50, 470, 230};
            SendMessageW(dialog, WM_DRAWITEM, 110, reinterpret_cast<LPARAM>(&draw));
            GdiFlush();
            bool insideChanged{}, outsideChanged{};
            for (LONG y = 0; y < height; ++y)
                for (LONG x = 0; x < width; ++x)
                {
                    if (buffer[y * width + x] == sentinel) continue;
                    if (x >= draw.rcItem.left && x < draw.rcItem.right && y >= draw.rcItem.top && y < draw.rcItem.bottom)
                        insideChanged = true;
                    else outsideChanged = true;
                }
            SelectObject(dc, previous);
            DeleteObject(bitmap);
            DeleteDC(dc);
            return insideChanged && !outsideChanged;
        }

        LRESULT CALLBACK ProbeDialog(HWND owner, UINT message, WPARAM wParam, LPARAM lParam,
                                     UINT_PTR id, DWORD_PTR reference)
        {
            auto& probe = *reinterpret_cast<DialogProbe*>(reference);
            if (message == WM_TIMER && wParam == id)
            {
                HWND dialog{};
                EnumThreadWindows(GetCurrentThreadId(), [](HWND candidate, LPARAM data)
                {
                    wchar_t title[80]{};
                    GetWindowTextW(candidate, title, 80);
                    if (std::wstring_view(title) == L"Configure overlays")
                    {
                        *reinterpret_cast<HWND*>(data) = candidate;
                        return FALSE;
                    }
                    return TRUE;
                }, reinterpret_cast<LPARAM>(&dialog));
                if (dialog)
                {
                    probe.found = true;
                    const HWND content = GetDlgItem(dialog, 120);
                    probe.nativeControls = GetDlgItem(content, 100) && GetDlgItem(content, 101)
                        && GetDlgItem(content, 103) && GetDlgItem(content, 104);
                    probe.geometry = CheckOverlayDialogGeometry(dialog, probe.geometryError);
                    probe.previewPaint = CheckOverlayPreviewPainting(dialog);
                    probe.dirtyState = GetDlgItem(dialog, IDOK) && !IsWindowEnabled(GetDlgItem(dialog, 113))
                        && LOWORD(SendMessageW(dialog, DM_GETDEFID, 0, 0)) == IDOK;
                    Microsoft::WRL::ComPtr<IAccessible> accessible;
                    if (SUCCEEDED(AccessibleObjectFromWindow(GetDlgItem(content, 101), static_cast<DWORD>(OBJID_CLIENT),
                        IID_IAccessible, reinterpret_cast<void**>(accessible.GetAddressOf()))))
                    {
                        VARIANT self{};
                        self.vt = VT_I4;
                        self.lVal = CHILDID_SELF;
                        VARIANT role{};
                        BSTR name{};
                        accessible->get_accRole(self, &role);
                        accessible->get_accName(self, &name);
                        probe.accessible = role.vt == VT_I4 && role.lVal == ROLE_SYSTEM_CHECKBUTTON && name && SysStringLen(name) > 0;
                        SysFreeString(name);
                        VariantClear(&role);
                    }
                    const auto command = [&](int id, int notification)
                    {
                        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(id, notification),
                            reinterpret_cast<LPARAM>(GetDlgItem(content, id)));
                    };
                    SendMessageW(GetDlgItem(content, 100), LB_SETCURSEL, 3, 0);
                    command(100, LBN_SELCHANGE);
                    SendMessageW(GetDlgItem(content, 101), BM_CLICK, 0, 0);
                    SendMessageW(GetDlgItem(content, 103), CB_SETCURSEL, 1, 0);
                    command(103, CBN_SELCHANGE);
                    SendMessageW(GetDlgItem(content, 104), CB_SETCURSEL, 2, 0);
                    command(104, CBN_SELCHANGE);
                    SendMessageW(GetDlgItem(content, 105), BM_CLICK, 0, 0);
                    wchar_t edited[1200]{};
                    GetWindowTextW(GetDlgItem(content, 111), edited, 1200);
                    probe.editable = SendMessageW(GetDlgItem(content, 101), BM_GETCHECK, 0, 0) == BST_CHECKED
                        && std::wstring_view(edited).find(L"Histogram: top right, order 1") != std::wstring_view::npos;
                    LOGFONTW before{}, after{};
                    GetObjectW(reinterpret_cast<HFONT>(SendMessageW(GetDlgItem(content, 101), WM_GETFONT, 0, 0)),
                        sizeof(before), &before);
                    RECT frame{};
                    GetWindowRect(dialog, &frame);
                    SendMessageW(dialog, WM_DPICHANGED, MAKEWPARAM(192, 192), reinterpret_cast<LPARAM>(&frame));
                    GetObjectW(reinterpret_cast<HFONT>(SendMessageW(GetDlgItem(content, 101), WM_GETFONT, 0, 0)),
                        sizeof(after), &after);
                    SCROLLINFO scroll{sizeof(scroll), SIF_ALL};
                    GetScrollInfo(content, SB_VERT, &scroll);
                    probe.dpiAdapted = std::abs(after.lfHeight) > std::abs(before.lfHeight)
                        && scroll.nMax > static_cast<int>(scroll.nPage);
                    probe.geometry = CheckOverlayDialogGeometry(dialog, probe.geometryError) && probe.geometry;
                    probe.previewPaint = CheckOverlayPreviewPainting(dialog) && probe.previewPaint;
                    SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(112, BN_CLICKED), 0);
                    wchar_t summary[1200]{};
                    GetWindowTextW(GetDlgItem(content, 111), summary, 1200);
                    probe.summary = std::wstring_view(summary).find(L"hidden to fit") != std::wstring_view::npos;
                    probe.dirtyState = probe.dirtyState && IsWindowEnabled(GetDlgItem(dialog, 113));
                    if (probe.cleanClose)
                    {
                        SendMessageW(GetDlgItem(content, 107), CB_SETCURSEL, 2, 0);
                        command(107, CBN_SELCHANGE);
                        probe.dirtyState = probe.dirtyState && !IsWindowEnabled(GetDlgItem(dialog, 113));
                    }
                    if (probe.apply)
                    {
                        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(113, BN_CLICKED), 0);
                        probe.dirtyState = probe.dirtyState && IsWindow(dialog) && !IsWindowEnabled(GetDlgItem(dialog, 113));
                        if (probe.editAfterApply)
                        {
                            SendMessageW(GetDlgItem(content, 108), BM_CLICK, 0, 0);
                            probe.dirtyState = probe.dirtyState && IsWindowEnabled(GetDlgItem(dialog, 113));
                        }
                    }
                    SendMessageW(dialog, WM_COMMAND, probe.ok ? IDOK : IDCANCEL, 0);
                }
                else if (GetTickCount64() > probe.deadline) PostMessageW(owner, WM_CANCELMODE, 0, 0);
            }
            return DefSubclassProc(owner, message, wParam, lParam);
        }

        void RunDialog(HINSTANCE instance, HWND owner)
        {
            ViewerOverlaySettings initial;
            initial.textSize = InfoOverlayTextSize::Large;
            for (const auto appSize : {util::AppTextSize::Small, util::AppTextSize::Medium, util::AppTextSize::Large})
            for (int action = 0; action < 6; ++action)
            {
                const bool apply = action == 1 || action == 3;
                DialogProbe probe{apply, false, false, false, false, false, false, GetTickCount64() + 5000};
                probe.ok = action == 2 || action == 4;
                probe.editAfterApply = action == 3;
                probe.cleanClose = action >= 4;
                constexpr UINT_PTR timer = 0x48424f56;
                Expect(SetWindowSubclass(owner, ProbeDialog, timer, reinterpret_cast<DWORD_PTR>(&probe)) != FALSE,
                    "Could not install overlay dialog probe");
                SetTimer(owner, timer, 30, nullptr);
                int calls{};
                ViewerOverlaySettings applied = initial;
                const bool result = ShowViewerOverlayDialog(owner, instance, true, appSize,
                    initial, {240, 100}, 96, [&](const auto& settings) { ++calls; applied = settings; return true; });
                KillTimer(owner, timer);
                RemoveWindowSubclass(owner, ProbeDialog, timer);
                Expect(probe.found && probe.nativeControls && probe.summary && probe.accessible && probe.editable && probe.dpiAdapted,
                    "Overlay dialog failed native controls or hidden-to-fit preview coverage");
                Expect(probe.geometry, probe.geometryError);
                Expect(probe.previewPaint, "Overlay preview painting escaped its owner-draw bounds");
                Expect(probe.dirtyState, "Overlay Apply state or default OK action did not track pending changes");
                const bool saved = apply || (probe.ok && !probe.cleanClose);
                Expect(result == saved && calls == (saved ? 1 : 0), "Overlay OK/Apply/Cancel saved or discarded the wrong draft");
                Expect(saved ? applied == ViewerOverlaySettings{} : applied == initial,
                    "Restore defaults did not remain a draft until Apply");
            }
        }

        struct MenuProbe
        {
            HWND viewer{};
            bool found{};
            bool valid{};
        };
        LRESULT CALLBACK ProbeMenu(HWND owner, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR reference)
        {
            auto& probe = *reinterpret_cast<MenuProbe*>(reference);
            if (message == WM_TIMER && wParam == id)
            {
                HMENU menu{};
                EnumThreadWindows(GetCurrentThreadId(), [](HWND candidate, LPARAM data)
                {
                    wchar_t name[32]{};
                    GetClassNameW(candidate, name, 32);
                    if (std::wstring_view(name) != L"#32768") return TRUE;
                    const auto handle = reinterpret_cast<HMENU>(SendMessageW(candidate, MN_GETHMENU, 0, 0));
                    if (!handle || GetMenuState(handle, ViewerWindow::kContextMenuTogglePaneBase, MF_BYCOMMAND) == static_cast<UINT>(-1))
                        return TRUE;
                    *reinterpret_cast<HMENU*>(data) = handle;
                    return FALSE;
                }, reinterpret_cast<LPARAM>(&menu));
                if (menu)
                {
                    probe.found = true;
                    probe.valid = GetMenuState(menu, ViewerWindow::kContextMenuConfigureOverlays, MF_BYCOMMAND) != static_cast<UINT>(-1);
                    for (UINT i = 0; i < kOverlayPaneCount; ++i)
                    {
                        const UINT state = GetMenuState(menu, ViewerWindow::kContextMenuTogglePaneBase + i, MF_BYCOMMAND);
                        const bool expected = i != static_cast<UINT>(OverlayPane::FullMetadata);
                        probe.valid = probe.valid && state != static_cast<UINT>(-1) && !(state & (MF_DISABLED | MF_GRAYED))
                            && ((state & MF_CHECKED) != 0) == expected;
                    }
                    PostMessageW(probe.viewer, WM_CANCELMODE, 0, 0);
                }
            }
            return DefSubclassProc(owner, message, wParam, lParam);
        }

        void RunContextMenu(HWND owner, ViewerWindow& window)
        {
            MenuProbe probe{window.Hwnd()};
            constexpr UINT_PTR timer = 0x48424f4d;
            Expect(SetWindowSubclass(owner, ProbeMenu, timer, reinterpret_cast<DWORD_PTR>(&probe)) != FALSE,
                "Could not install overlay context menu probe");
            SetTimer(owner, timer, 30, nullptr);
            ViewerOverlayTestAccess::Menu(window);
            KillTimer(owner, timer);
            RemoveWindowSubclass(owner, ProbeMenu, timer);
            Expect(probe.found && probe.valid, "Context pane checkmarks or enabled states depend on master visibility");
        }

        struct SettingsProbe
        {
            DialogProbe dialog;
            int phase{};
        };
        LRESULT CALLBACK ProbeSettings(HWND owner, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR reference)
        {
            auto& probe = *reinterpret_cast<SettingsProbe*>(reference);
            if (message == WM_TIMER && wParam == id)
            {
                if (probe.phase == 0)
                {
                    if (const HWND settings = FindWindowW(L"HyperBrowseExperimentalSettingsDialog", nullptr))
                    {
                        probe.phase = 1;
                        SendMessageW(settings, WM_SYSKEYDOWN, L'V', 0);
                        SendMessageW(settings, WM_SYSKEYDOWN, L'C', 0);
                        SendMessageW(settings, WM_KEYDOWN, VK_SPACE, 0);
                        PostMessageW(settings, WM_COMMAND, MAKEWPARAM(5602, BN_CLICKED), 0);
                        probe.phase = 3;
                    }
                }
                else if (probe.phase == 1)
                {
                    ProbeDialog(owner, message, wParam, lParam, id, reinterpret_cast<DWORD_PTR>(&probe.dialog));
                    if (probe.dialog.found) probe.phase = 2;
                }
            }
            return DefSubclassProc(owner, message, wParam, lParam);
        }

        void RunPropagation(HINSTANCE instance, const fs::path& imagePath)
        {
            ui::MainWindow mainWindow(instance);
            Expect(mainWindow.Create(), "Unable to create settings propagation host");
            mainWindow.OpenViewerAtPath(imagePath.wstring());
            Expect(PumpMessagesUntil([] { return FindOpenViewerWindowHandles().size() >= 1; }, 10000),
                "Settings propagation primary viewer did not open");
            SendMessageW(mainWindow.Hwnd(), WM_COMMAND,
                MAKEWPARAM(ui::command_ids::ID_FILE_OPEN_IN_NEW_VIEWER_WINDOW, 0), 0);
            Expect(PumpMessagesUntil([] { return FindOpenViewerWindowHandles().size() >= 2; }, 10000),
                "Settings propagation additional viewer did not open");
            const auto handles = FindOpenViewerWindowHandles();
            ViewerOverlaySettings initial;
            initial.masterVisible = false;
            initial.textSize = InfoOverlayTextSize::Large;
            initial.panes[3].windowedEnabled = initial.panes[3].fullScreenEnabled = true;
            for (const HWND handle : handles)
            {
                auto* viewer = reinterpret_cast<ViewerWindow*>(GetWindowLongPtrW(handle, GWLP_USERDATA));
                Expect(viewer != nullptr, "Settings propagation viewer has no owning instance");
                viewer->SetOverlaySettings(initial);
            }
            Expect(ViewerWindow::SetDefaultOverlaySettings(initial), "Could not persist initial overlay settings");
            auto* primary = reinterpret_cast<ViewerWindow*>(GetWindowLongPtrW(handles.front(), GWLP_USERDATA));
            if (primary->IsFullScreen()) ViewerWindow::SetDefaultWindowedFullMetadataVisible(true);
            else ViewerWindow::SetDefaultFullScreenFullMetadataVisible(true);
            primary->SetFullMetadataVisible(true);
            Expect(ViewerWindow::DefaultWindowedFullMetadataVisible() && ViewerWindow::DefaultFullScreenFullMetadataVisible(),
                "Legacy metadata setter overwrote the other mode's newer persisted preference");
            primary->SetInfoOverlaysVisible(true);
            auto* other = reinterpret_cast<ViewerWindow*>(GetWindowLongPtrW(handles.back(), GWLP_USERDATA));
            const bool wasFullScreen = other->IsFullScreen();
            SendMessageW(other->Hwnd(), WM_LBUTTONDBLCLK, 0, MAKELPARAM(100, 100));
            Expect(other->IsFullScreen() != wasFullScreen && !other->AreInfoOverlaysVisible()
                && primary->AreInfoOverlaysVisible(), "Viewer mode change adopted another viewer's master visibility");
            DialogProbe probe{true, false, false, false, false, false, false, GetTickCount64() + 5000};
            constexpr UINT_PTR timer = 0x48424f50;
            Expect(SetWindowSubclass(mainWindow.Hwnd(), ProbeDialog, timer, reinterpret_cast<DWORD_PTR>(&probe)) != FALSE,
                "Could not probe integrated configuration dialog");
            SetTimer(mainWindow.Hwnd(), timer, 30, nullptr);
            ViewerOverlayTestAccess::Command(*reinterpret_cast<ViewerWindow*>(
                GetWindowLongPtrW(handles.front(), GWLP_USERDATA)), ViewerWindow::kContextMenuConfigureOverlays);
            Expect(PumpMessagesUntil([&] { return probe.found; }, 5000),
                "Viewer context command did not open the integrated configuration dialog");
            KillTimer(mainWindow.Hwnd(), timer);
            RemoveWindowSubclass(mainWindow.Hwnd(), ProbeDialog, timer);
            Expect(probe.found && ViewerWindow::DefaultOverlaySettings() == ViewerOverlaySettings{},
                "Integrated configuration Apply did not persist its draft");
            SettingsProbe settingsProbe;
            settingsProbe.dialog.deadline = GetTickCount64() + 5000;
            Expect(SetWindowSubclass(mainWindow.Hwnd(), ProbeSettings, timer, reinterpret_cast<DWORD_PTR>(&settingsProbe)) != FALSE,
                "Could not probe Settings Viewer overlay entry");
            SetTimer(mainWindow.Hwnd(), timer, 30, nullptr);
            SendMessageW(mainWindow.Hwnd(), WM_COMMAND, MAKEWPARAM(ui::command_ids::ID_VIEW_SETTINGS, 0), 0);
            KillTimer(mainWindow.Hwnd(), timer);
            RemoveWindowSubclass(mainWindow.Hwnd(), ProbeSettings, timer);
            Expect(settingsProbe.dialog.found && ViewerWindow::DefaultOverlaySettings() == ViewerOverlaySettings{},
                "Settings Viewer Configure overlays entry failed or Cancel leaked draft changes");
            for (const HWND handle : handles)
            {
                const auto* viewer = reinterpret_cast<const ViewerWindow*>(GetWindowLongPtrW(handle, GWLP_USERDATA));
                Expect(viewer && viewer->OverlaySettings() == ViewerOverlaySettings{},
                    "Configuration Apply did not refresh every open viewer");
                SendMessageW(handle, WM_CLOSE, 0, 0);
            }
            DestroyWindow(mainWindow.Hwnd());
            PumpMessagesFor(50);
        }
    }

    void RunViewerHdrProbeScenario(HWND ownerWindow, bool hardware)
    {
        using namespace hyperbrowse::viewer;
        using Access = ViewerHdrProbeTestAccess;
        using Microsoft::WRL::ComPtr;
        struct Outputs
        {
            HMONITOR hdr{};
            HMONITOR sdr{};
        } outputs;
        if (hardware)
        {
            const auto report = [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL
            {
                auto& found = *reinterpret_cast<Outputs*>(data);
                MONITORINFOEXW info{};
                info.cbSize = sizeof(info);
                if (!GetMonitorInfoW(monitor, &info)) return FALSE;
                float whiteScale{}, peak{};
                const HRESULT hr = QueryViewerHdrOutput(monitor, whiteScale, &peak);
                std::wcout << info.szDevice << L" at " << info.rcMonitor.left << L"," << info.rcMonitor.top;
                if (hr == S_OK)
                {
                    if (!found.hdr) found.hdr = monitor;
                    std::wcout << L": HDR active, SDR white " << whiteScale * 80.0f
                               << L" nits, reported peak " << peak << L" nits\n";
                }
                else if (hr == S_FALSE)
                {
                    if (!found.sdr) found.sdr = monitor;
                    std::wcout << L": SDR\n";
                }
                else std::wcout << L": output query failed, HRESULT=" << hr << L"\n";
                return TRUE;
            };
            Expect(EnumDisplayMonitors(nullptr, nullptr, report, reinterpret_cast<LPARAM>(&outputs)) != FALSE,
                   "HDR probe could not enumerate monitors");
        }

        ViewerHdrProbeSurface surface;
        const auto check = [](HRESULT hr, const char* stage)
        {
            if (FAILED(hr)) std::cerr << stage << " HRESULT=" << std::hex << static_cast<unsigned long>(hr) << '\n';
            Expect(SUCCEEDED(hr), stage);
        };
        check(surface.Initialize(ownerWindow, {600, 350}, hardware ? D3D_DRIVER_TYPE_HARDWARE : D3D_DRIVER_TYPE_WARP),
              "HDR probe could not create the FP16 swap chain");
        const auto verify = [&](SIZE size, auto draw, auto inspect)
        {
            check(draw(), "HDR probe could not draw");
            ComPtr<ID3D11Texture2D> backBuffer;
            check(Access::SwapChain(surface)->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf())),
                  "HDR probe could not retrieve its swap-chain target for readback");
            D3D11_TEXTURE2D_DESC desc{};
            backBuffer->GetDesc(&desc);
            Expect(desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT
                       && desc.Width == static_cast<UINT>(size.cx) && desc.Height == static_cast<UINT>(size.cy),
                   "HDR probe target is not FP16 at the requested size");

            desc.Width = 1;
            desc.Height = 1;
            desc.BindFlags = 0;
            desc.MiscFlags = 0;
            desc.Usage = D3D11_USAGE_STAGING;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            ComPtr<ID3D11Texture2D> staging;
            check(Access::Device(surface)->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()),
                  "HDR probe could not allocate its staging pixel");
            const auto readPixel = [&](UINT x, UINT y)
            {
                const D3D11_BOX box{x, y, 0, x + 1, y + 1, 1};
                auto* context = Access::Context(surface);
                context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, backBuffer.Get(), 0, &box);
                D3D11_MAPPED_SUBRESOURCE mapped{};
                check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "HDR probe could not map the staging pixel");
                std::array<float, 4> rgba{};
                const auto* half = static_cast<const std::uint16_t*>(mapped.pData);
                for (std::size_t channel = 0; channel < rgba.size(); ++channel)
                    rgba[channel] = DirectX::PackedVector::XMConvertHalfToFloat(half[channel]);
                context->Unmap(staging.Get(), 0);
                std::cout << "FP16 pixel (" << x << "," << y << "): "
                          << rgba[0] << ", " << rgba[1] << ", " << rgba[2] << ", " << rgba[3] << '\n';
                return rgba;
            };
            inspect(readPixel);
        };
        const auto expectGray = [](const auto& rgba, float expected, float tolerance)
        {
            Expect(std::abs(rgba[0] - expected) <= tolerance && std::abs(rgba[1] - expected) <= tolerance
                       && std::abs(rgba[2] - expected) <= tolerance && rgba[3] == 1.0f,
                   "HDR probe targets must retain the expected opaque linear values");
        };
        const auto verifyChart = [&](SIZE size, UINT dpi, float whiteScale)
        {
            verify(size, [&] { return surface.Draw(size, dpi, whiteScale); }, [&](const auto& sample)
            {
                const UINT width = static_cast<UINT>(size.cx);
                const UINT height = static_cast<UINT>(size.cy);
                expectGray(sample(width / 6, height / 2), 1.0f, 0.0f);
                expectGray(sample(width / 2, height / 2), 5.0f, 0.0f);
                expectGray(sample(width * 5 / 6, height / 2), 12.5f, 0.0f);
                expectGray(sample(width * 2 / 5, height * 4 / 5), 0.21404114f * whiteScale, 0.001f);
                expectGray(sample(width * 3 / 5, height * 4 / 5), whiteScale, 0.0f);
            });
            check(surface.Present(), "HDR probe could not present the chart");
        };
        verifyChart({600, 350}, 96, 2.0f);
        verifyChart({360, 240}, 144, 1.25f);

        constexpr SIZE photoSize{600, 120};
        constexpr std::array<std::array<float, 3>, 6> patches{{
            {1, 1, 1}, {3, 3, 3}, {5, 5, 5}, {6.25f, 6.25f, 6.25f}, {7.5f, 7.5f, 7.5f}, {7, 4, 2}
        }};
        auto photo = std::make_shared<ViewerRawHdrFrame>();
        photo->memoryBudgetBytes = 1024ULL * 1024 * 1024;
        photo->width = photoSize.cx;
        photo->height = photoSize.cy;
        for (int y = 0; y < photo->height; ++y)
            for (int x = 0; x < photo->width; ++x)
            {
                for (const float channel : patches[x / 100])
                    photo->scRgbRgba16f.push_back(DirectX::PackedVector::XMConvertFloatToHalf(channel));
                photo->scRgbRgba16f.push_back(0x3c00);
            }
        ComPtr<ID2D1Bitmap1> retainedPhoto;
        const auto verifyPhoto = [&](float reportedPeak, float ceiling, float lower, float higher, float colorGain)
        {
            std::cout << "FP16 photo at reported peak " << reportedPeak << " nits:\n";
            verify(photoSize, [&]
            {
                return surface.DrawPhoto(photoSize, photo, 2.0f, reportedPeak, [](ID2D1DeviceContext* context, ID2D1Image* image, float)
                {
                    context->DrawImage(image);
                    return true;
                });
            }, [&](const auto& sample)
            {
                if (!retainedPhoto) retainedPhoto = Access::PhotoBitmap(surface);
                Expect(retainedPhoto.Get() == Access::PhotoBitmap(surface), "An output peak change reuploaded the prepared photo");
                expectGray(sample(50, 60), 1.0f, 0.0f);
                expectGray(sample(150, 60), 3.0f, 0.0f);
                expectGray(sample(250, 60), lower / 80.0f, 0.025f);
                expectGray(sample(350, 60), higher / 80.0f, 0.025f);
                expectGray(sample(450, 60), ceiling / 80.0f, 0.025f);
                const auto color = sample(550, 60);
                Expect(std::abs(color[0] / 7.0f - colorGain) < 0.004f && std::abs(color[1] / 4.0f - colorGain) < 0.004f
                           && std::abs(color[2] / 2.0f - colorGain) < 0.004f && color[3] == 1.0f,
                       "HDR highlight expansion did not preserve the colored patch's linear RGB ratios");
            });
        };
        verifyPhoto(600.0f, 600.0f, 400.0f, 500.0f, 1.0f);
        verifyPhoto(1400.0f, 1400.0f, 558.0f, 917.3f, 1.245f);
        verifyPhoto(1000.0f, 1000.0f, 479.0f, 708.6f, 1.123f);
        verifyPhoto(4900.0f, 1400.0f, 558.0f, 917.3f, 1.245f);
        verifyPhoto(600.0f, 600.0f, 400.0f, 500.0f, 1.0f);

        if (!hardware) return;
        if (!outputs.hdr || !outputs.sdr)
        {
            std::cout << "Viewer handoff check not run: active HDR and SDR desktop outputs are both required.\n";
            return;
        }

        Expect(SetEnvironmentVariableW(L"HYPERBROWSE_VIEWER_HDR_PROBE", L"1") != FALSE, "Could not enable the HDR probe for the handoff check");
        const auto raw = fs::path(HYPERBROWSE_TESTS_SOURCE_DIR) / L"fixtures" / L"raw";
        const auto nef = MakeMetadataItem(L"RAW_NIKON_D1.NEF", (raw / L"RAW_NIKON_D1.NEF").wstring(), 0);
        const auto nrw = MakeMetadataItem(L"RAW_NIKON_P7000.NRW", (raw / L"RAW_NIKON_P7000.NRW").wstring(), 0);
        ViewerWindow viewer(GetModuleHandleW(nullptr));
        Expect(SetEnvironmentVariableW(L"HYPERBROWSE_VIEWER_HDR_PROBE", nullptr) != FALSE, "Could not clear the HDR probe environment variable");
        Expect(viewer.Open(ownerWindow, {nef, nrw}, 0, true, outputs.hdr), "Could not open a viewer on the HDR output");
        const auto probeChild = [&]()
        {
            return FindWindowExW(viewer.Hwnd(), nullptr, L"HyperBrowseViewerHdrProbe", nullptr);
        };
        const auto hdrVisible = [&]() { return IsWindowVisible(probeChild()) != FALSE; };
        const auto sdrPainted = [&]() { return !probeChild() && ViewerOverlayTestAccess::PaintedImage(viewer, 0); };
        const auto moveViewer = [&](HMONITOR monitor)
        {
            MONITORINFO info{};
            info.cbSize = sizeof(info);
            Expect(GetMonitorInfoW(monitor, &info) && SetWindowPos(viewer.Hwnd(), nullptr, info.rcWork.left + 40,
                       info.rcWork.top + 40, 800, 600, SWP_NOZORDER | SWP_NOACTIVATE), "Could not move the HDR probe viewer");
        };
        Expect(PumpMessagesUntil(hdrVisible, 5000), "Expected HDR chart on an active HDR monitor");
        const UINT hdrDpi = GetDpiForWindow(viewer.Hwnd());
        moveViewer(outputs.sdr);
        Expect(PumpMessagesUntil(sdrPainted, 5000), "Expected the existing photo to paint in SDR after moving monitors");
        const UINT sdrDpi = GetDpiForWindow(viewer.Hwnd());
        moveViewer(outputs.hdr);
        Expect(PumpMessagesUntil(hdrVisible, 5000), "Expected HDR chart after returning to the HDR monitor");
        viewer.StartSlideshow(60000);
        Expect(PumpMessagesUntil(sdrPainted, 5000), "Expected the slideshow to stay in SDR");
        viewer.StopSlideshow();
        Expect(PumpMessagesUntil(hdrVisible, 5000), "Expected HDR chart after stopping slideshow");
        std::cout << "Viewer HDR/SDR monitor handoff passed (DPI " << hdrDpi << " -> " << sdrDpi
                  << " -> " << GetDpiForWindow(viewer.Hwnd()) << "); slideshow stayed SDR.\n";

        SendMessageW(viewer.Hwnd(), WM_KEYDOWN, VK_F11, 0);
        const auto ownerMonitor = MonitorFromWindow(ownerWindow, MONITOR_DEFAULTTONEAREST);
        const auto viewerMonitor = ownerMonitor == outputs.sdr ? outputs.hdr : outputs.sdr;
        moveViewer(viewerMonitor);
        RECT windowedBounds{};
        Expect(!viewer.IsFullScreen() && GetWindowRect(viewer.Hwnd(), &windowedBounds)
                   && MonitorFromWindow(viewer.Hwnd(), MONITOR_DEFAULTTONEAREST) == viewerMonitor,
               "Could not move the windowed viewer away from the owner's monitor");
        SendMessageW(viewer.Hwnd(), WM_KEYDOWN, VK_F11, 0);
        Expect(viewer.IsFullScreen() && MonitorFromWindow(viewer.Hwnd(), MONITOR_DEFAULTTONEAREST) == viewerMonitor,
               "F11 used the owner's monitor instead of the moved viewer's monitor");
        SendMessageW(viewer.Hwnd(), WM_KEYDOWN, VK_F11, 0);
        RECT restoredBounds{};
        Expect(!viewer.IsFullScreen() && GetWindowRect(viewer.Hwnd(), &restoredBounds)
                   && EqualRect(&restoredBounds, &windowedBounds),
               "Leaving full screen did not restore the moved viewer's windowed bounds");
        std::cout << "F11 kept the viewer on its current output and restored its windowed bounds.\n";
    }

    void RunViewerGenericRawHdrScenario(HINSTANCE instance, HWND ownerWindow)
    {
        using namespace hyperbrowse::viewer;
        using Access = ViewerOverlayTestAccess;
        HMONITOR hdr{};
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL
        {
            float scale{};
            if (QueryViewerHdrOutput(monitor, scale) == S_OK)
            {
                *reinterpret_cast<HMONITOR*>(data) = monitor;
                return FALSE;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&hdr));
        Expect(hdr != nullptr, "The generic RAW HDR viewer check needs an active HDR output");
        const auto root = RawHdrFixtureDirectory(L"HYPERBROWSE_GENERIC_RAW_HDR_FIXTURES");
        for (const auto* filename : {L"Nikon-D7000-12bit-compressed.NEF", L"Canon-7D-mraw.CR2", L"Canon-R6-craw.CR3",
                                     L"Sony-a7SIII-compressed.ARW", L"Canon-5D-converted.DNG", L"Canon-5D-oriented.DNG",
                                     L"Sony-a7RIV-61MP.ARW"})
        {
            auto item = hyperbrowse::browser::BuildBrowserItemFromPath(root / filename);
            ViewerWindow viewer(instance);
            viewer.SetRawHdrEnabled(true);
            Expect(viewer.Open(ownerWindow, {item}, 0, true, hdr),
                   "Could not open generic RAW HDR viewer for " + Utf8FromWide(filename));
            const bool ready = PumpMessagesUntil([&]
            {
                return Access::RawHdrFrame(viewer) || Access::RawHdrAttemptFinished(viewer);
            }, 60000);
            Expect(ready && Access::RawHdrFrame(viewer)
                       && IsWindowVisible(FindWindowExW(viewer.Hwnd(), nullptr, L"HyperBrowseViewerHdrProbe", nullptr)),
                   "Generic RAW HDR did not present " + Utf8FromWide(filename));
            SendMessageW(viewer.Hwnd(), WM_CLOSE, 0, 0);
            Expect(!viewer.IsOpen(), "Generic RAW HDR viewer did not close");
        }
    }

    void RunViewerRawHdrPilotScenario(HINSTANCE instance, HWND ownerWindow, RawHdrPilotFixture camera)
    {
        using namespace hyperbrowse::viewer;
        using Access = ViewerOverlayTestAccess;
        using Clock = std::chrono::steady_clock;
        struct Outputs
        {
            HMONITOR hdr{};
            HMONITOR sdr{};
            HMONITOR alternateHdr{};
            float peak{};
        } outputs;
        const auto findOutputs = [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL
        {
            auto& found = *reinterpret_cast<Outputs*>(data);
            float scale{}, peak{};
            const auto hr = QueryViewerHdrOutput(monitor, scale, &peak);
            if (hr == S_OK && std::isfinite(peak) && peak > 0.0f)
            {
                if (peak > found.peak)
                {
                    if (found.hdr) found.alternateHdr = found.hdr;
                    found.hdr = monitor;
                    found.peak = peak;
                }
                else if (!found.alternateHdr) found.alternateHdr = monitor;
            }
            if (hr == S_FALSE && !found.sdr) found.sdr = monitor;
            return TRUE;
        };
        Expect(EnumDisplayMonitors(nullptr, nullptr, findOutputs, reinterpret_cast<LPARAM>(&outputs))
                   && outputs.hdr, "The RAW HDR viewer check needs an active HDR output");
        std::cout << "RAW HDR viewer output reports a " << outputs.peak << "-nit peak.\n";
        const auto fixture = [](const wchar_t* name)
        {
            const DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
            Expect(needed > 1, "Set " + Utf8FromWide(name) + " to the local RAW HDR fixture path");
            std::wstring path(needed, L'\0');
            const DWORD copied = GetEnvironmentVariableW(name, path.data(), needed);
            Expect(copied > 0 && copied < needed, "Could not read " + Utf8FromWide(name));
            path.resize(copied);
            return hyperbrowse::browser::BuildBrowserItemFromPath(fs::path(path));
        };
        const bool d500 = camera == RawHdrPilotFixture::D500;
        const bool canon7d = camera == RawHdrPilotFixture::Canon7D;
        const bool sonyA7S3 = camera == RawHdrPilotFixture::SonyA7S3;
        const bool adobeD500 = camera == RawHdrPilotFixture::AdobeD500;
        const auto input = GetRawHdrFixtureInfo(camera);
        const auto root = d500 ? fs::path{} : RawHdrFixtureDirectory(input.directoryVariable);
        const auto bright = d500 ? fixture(L"HYPERBROWSE_D500_HDR_HIGHLIGHTS")
            : adobeD500 ? fixture(L"HYPERBROWSE_ADOBE_D500_HDR_HIGHLIGHTS")
            : hyperbrowse::browser::BuildBrowserItemFromPath(root / (sonyA7S3 ? L"Sony-a7SIII-highlights.ARW" : input.original));
        TempFolder fallbackFolder(L"HyperBrowseHdrFallback");
        const auto fallbackPath = fallbackFolder.Root() / L"fallback.jpg";
        WriteTestImage(fallbackPath, TestImageFormat::Jpeg, 64, 32, 6);
        const auto control = !d500 ? hyperbrowse::browser::BuildBrowserItemFromPath(fallbackPath)
                                   : fixture(L"HYPERBROWSE_D500_HDR_CONTROL");
        std::vector items{bright};
        if (canon7d) items.push_back(hyperbrowse::browser::BuildBrowserItemFromPath(root / L"Canon-7D-second.CR2"));
        items.push_back(control);
        hyperbrowse::decode::SetLibRawOutOfProcessEnabled(true);
        ViewerWindow viewer(instance);
        Expect(!viewer.IsRawHdrEnabled(), "A new viewer enabled RAW HDR without opting in");
        viewer.SetRawHdrEnabled(true);
        Expect(viewer.IsRawHdrEnabled(), "Could not enable the RAW HDR pilot");
        const auto started = Clock::now();
        Expect(viewer.Open(ownerWindow, std::move(items), 0, true, outputs.hdr), "Could not open the RAW HDR pilot viewer");
        const auto visibleHdr = [&]
        {
            return IsWindowVisible(FindWindowExW(viewer.Hwnd(), nullptr, L"HyperBrowseViewerHdrProbe", nullptr)) != FALSE;
        };
        Expect(PumpMessagesUntil([&] { return Access::PaintedImage(viewer, 0); }, 10000),
               "The first image did not paint via the existing SDR path");
        const auto firstSdr = Clock::now();
        Expect(PumpMessagesUntil(visibleHdr, 40000), "The RAW photo did not reach the HDR swap chain");
        const auto firstHdr = Clock::now();
        const auto firstFrame = std::weak_ptr(Access::RawHdrFrame(viewer));
        const auto hdrNits = [](const std::uint16_t* rgb)
        {
            return 80.0 * (0.2126 * DirectX::PackedVector::XMConvertHalfToFloat(rgb[0])
                         + 0.7152 * DirectX::PackedVector::XMConvertHalfToFloat(rgb[1])
                         + 0.0722 * DirectX::PackedVector::XMConvertHalfToFloat(rgb[2]));
        };
        const auto expectPreviewTones = [&](const ViewerRawHdrFrame& frame)
        {
            const auto preview = Access::DisplaySource(viewer);
            DIBSECTION dib{};
            Expect(preview && GetObjectW(preview->Bitmap(), sizeof(dib), &dib) == sizeof(dib)
                       && dib.dsBm.bmBits && dib.dsBm.bmBitsPixel == 32,
                   "Could not read the SDR image used by the RAW HDR pilot");
            const auto* bgra = static_cast<const std::uint8_t*>(dib.dsBm.bmBits);
            const auto linear = [](std::uint8_t sample)
            {
                const double channel = sample / 255.0;
                return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
            };
            std::vector<double> sdrSamples, hdrSamples;
            constexpr int grid = 101;
            for (int y = 0; y < grid; ++y)
            {
                const auto* row = bgra + static_cast<std::size_t>(y * preview->Height() / grid) * dib.dsBm.bmWidthBytes;
                const auto frameRow = static_cast<std::size_t>(y * frame.height / grid) * frame.width;
                for (int x = 0; x < grid; ++x)
                {
                    const auto* rgb = row + (x * preview->Width() / grid) * 4;
                    sdrSamples.push_back(240.0 * (0.2126 * linear(rgb[2]) + 0.7152 * linear(rgb[1]) + 0.0722 * linear(rgb[0])));
                    hdrSamples.push_back(hdrNits(frame.scRgbRgba16f.data() + (frameRow + x * frame.width / grid) * 4));
                }
            }
            std::sort(sdrSamples.begin(), sdrSamples.end());
            std::sort(hdrSamples.begin(), hdrSamples.end());
            for (const int percentile : {10, 50, 75})
            {
                const auto index = sdrSamples.size() * percentile / 100;
                const double sdr = sdrSamples[index];
                const double hdr = hdrSamples[index];
                std::cout << "Tones p" << percentile << ": " << sdr << " SDR -> " << hdr << " HDR nits\n";
                Expect(std::abs(sdr - hdr) < std::max(0.75, sdr * 0.08),
                       "The HDR transition shifted the SDR preview's shadows or midtones");
            }
        };
        const auto tileNits = [&](const ViewerRawHdrFrame& frame, std::size_t column, std::size_t row, std::size_t grid,
                                  std::size_t columns = 1, std::size_t rows = 1)
        {
            const auto width = static_cast<std::size_t>(frame.width);
            const auto height = static_cast<std::size_t>(frame.height);
            double sum = 0.0;
            std::size_t samples = 0;
            for (std::size_t y = (height * row) / grid; y < (height * (row + rows)) / grid; y += 4)
                for (std::size_t x = (width * column) / grid; x < (width * (column + columns)) / grid; x += 2)
                {
                    const auto* rgb = frame.scRgbRgba16f.data() + (y * width + x) * 4;
                    sum += hdrNits(rgb);
                    ++samples;
                }
            return sum / samples;
        };
        {
            const auto frame = firstFrame.lock();
            Expect(frame && frame->width == input.width && frame->height == input.height,
                   "Unexpected FP16 viewer source dimensions");
            const auto& histogram = frame->luminanceHistogram;
            const auto pixelCount = static_cast<std::uint64_t>(frame->width) * frame->height;
            Expect(std::accumulate(histogram.begin(), histogram.end(), std::uint64_t{}) == pixelCount,
                   "The HDR luminance histogram did not count each pixel of the prepared frame");
            expectPreviewTones(*frame);
            if (camera == RawHdrPilotFixture::CanonR6)
            {
                const double lower = tileNits(*frame, 87, 82, 100);
                const double higher = tileNits(*frame, 93, 84, 100);
                const double midtone = tileNits(*frame, 57, 55, 100, 3, 3);
                std::cout << "Canon R6 FP16 wet stone highlights and figurine midtone: " << lower << ", " << higher
                          << ", " << midtone << " nits\n";
                Expect(lower > 200.0 && higher > 350.0 && higher - lower > 120.0
                           && midtone > 18.0 && midtone < 27.0,
                       "The Canon R6 FP16 frame lost reflection detail or lifted the figurine midtone");
                const auto firstHdrBin = histogram.begin() + 103; // First full bin above 240 nits on the 0-600 nit axis.
                const auto brightPixels = std::accumulate(firstHdrBin, histogram.end(), std::uint64_t{});
                const double highlightFraction = static_cast<double>(brightPixels) / pixelCount;
                Expect(highlightFraction > 0.01 && highlightFraction < 0.10,
                       "The R6 histogram did not distinguish the scene's HDR highlight population from its SDR-range tones");

                for (std::size_t channel = 0; channel < frame->rgbHistograms.size(); ++channel)
                {
                    const auto& bins = frame->rgbHistograms[channel];
                    ViewerRawHdrFrame::HistogramBins packedBins{};
                    for (std::size_t i = channel; i < frame->scRgbRgba16f.size(); i += 4)
                    {
                        const double scRgb = DirectX::PackedVector::XMConvertHalfToFloat(frame->scRgbRgba16f[i]);
                        const auto bin = static_cast<std::size_t>(scRgb * 80.0 * packedBins.size() / 600.0);
                        ++packedBins[std::min(bin, packedBins.size() - 1)];
                    }
                    std::uint64_t actual = 0, packed = 0;
                    for (std::size_t bin = 0; bin < bins.size(); ++bin)
                    {
                        actual += bins[bin];
                        packed += packedBins[bin];
                        // FP16 rounding can move samples across a bin edge.
                        const auto next = std::min(bin + 1, bins.size() - 1);
                        Expect(actual >= packed - packedBins[bin] && actual <= packed + packedBins[next],
                               "An HDR RGB histogram did not match its prepared FP16 channel");
                    }
                    Expect(actual == pixelCount, "An HDR RGB histogram did not count every pixel");
                }
            }
            else if (canon7d)
            {
                const double lower = tileNits(*frame, 124, 28, 200);
                const double higher = tileNits(*frame, 125, 30, 200);
                const double midtone = tileNits(*frame, 75, 76, 100, 7, 6);
                std::cout << "Canon 7D FP16 bottle highlights and table midtone: " << lower << ", " << higher
                          << ", " << midtone << " nits\n";
                Expect(lower > 170.0 && higher > 320.0 && higher - lower > 85.0
                           && midtone > 60.0 && midtone < 85.0,
                       "The Canon 7D FP16 frame lost reflection detail or lifted table midtones");
            }
            else if (camera == RawHdrPilotFixture::PentaxK5)
            {
                const double lower = tileNits(*frame, 40, 55, 100, 4, 5);
                const double higher = tileNits(*frame, 42, 47, 100, 4, 2);
                const double midtone = tileNits(*frame, 49, 70, 100, 3, 3);
                std::cout << "Pentax K-5 FP16 fabric highlights and midtone: " << lower << ", " << higher
                          << ", " << midtone << " nits\n";
                Expect(lower > 130.0 && higher > 255.0 && higher - lower > 85.0 && midtone > 40.0 && midtone < 60.0,
                       "The Pentax K-5 FP16 frame lost fabric highlight separation or lifted the shadows");
            }
            else if (sonyA7S3)
            {
                const double sky = tileNits(*frame, 20, 13, 100, 2, 2);
                const double cloud = tileNits(*frame, 40, 30, 100, 2, 2);
                const double tree = tileNits(*frame, 39, 53, 100, 2, 2);
                std::cout << "Sony a7S III FP16 sky, cloud and tree midtone: " << sky << ", " << cloud
                          << ", " << tree << " nits\n";
                Expect(sky > 175.0 && sky < 235.0 && cloud > 265.0 && cloud - sky > 65.0
                           && tree > 7.0 && tree < 17.0,
                       "The Sony FP16 frame lost cloud highlight separation or shifted tree midtones");
            }
            else if (adobeD500)
            {
                const auto preview = Access::DisplaySource(viewer);
                Expect(preview && preview->Width() == frame->width && preview->Height() == frame->height,
                       "The Adobe DNG viewer did not retain the full-resolution SDR image");
                const auto aboveWhite = std::accumulate(histogram.begin() + 103, histogram.end(), std::uint64_t{});
                const auto brightHighlights = std::accumulate(histogram.begin() + 120, histogram.end(), std::uint64_t{});
                std::cout << "Adobe D500 HDR pixels above reference white and 281 nits: "
                          << aboveWhite << ", " << brightHighlights << " of " << pixelCount << '\n';
                Expect(aboveWhite > pixelCount / 1000 && brightHighlights > pixelCount / 10000
                           && aboveWhite - brightHighlights > pixelCount / 10000,
                       "The Adobe DNG FP16 frame did not retain distinct highlights above reference white");
            }
            else if (!d500)
            {
                const double lower = tileNits(*frame, 27, 36, 64);
                const double higher = tileNits(*frame, 25, 39, 64);
                const double midtone = tileNits(*frame, 30, 39, 64);
                std::cout << "D7000 FP16 wood highlight and midtone means: " << lower << ", " << higher
                          << ", " << midtone << " nits\n";
                Expect(higher > 275.0 && higher - lower > 70.0 && midtone > 25.0 && midtone < 40.0,
                       "The D7000 FP16 frame lost separation in the wood highlights or lifted the shaded wood");
            }
            else
            {
                const double lower = tileNits(*frame, 4, 1, 16);
                const double higher = tileNits(*frame, 3, 1, 16);
                std::cout << "D500 FP16 highlight means: " << lower << ", " << higher << " nits\n";
                Expect(lower > 175.0 && higher > 360.0 && higher - lower > 70.0,
                       "The prepared viewer FP16 source did not preserve the qualified highlight levels");
            }
        }

        SendMessageW(viewer.Hwnd(), WM_KEYDOWN, VK_F11, 0);
        const auto moveTo = [&](HMONITOR monitor)
        {
            MONITORINFO info{};
            info.cbSize = sizeof(info);
            Expect(GetMonitorInfoW(monitor, &info) && SetWindowPos(viewer.Hwnd(), nullptr,
                info.rcWork.left + 40, info.rcWork.top + 40, 1000, 700, SWP_NOZORDER | SWP_NOACTIVATE),
                "Could not move the RAW HDR pilot viewer");
        };
        moveTo(outputs.hdr);
        const auto histogramPane = static_cast<std::size_t>(OverlayPane::Histogram);
        const auto histogramReady = [&]
        {
            return Access::Layout(viewer)[histogramPane].visibility == OverlayVisibility::Shown
                && Access::Bins(viewer).visible && Access::Source(viewer) == Access::DisplaySource(viewer);
        };
        if (camera == RawHdrPilotFixture::CanonR6)
        {
            auto settings = viewer.OverlaySettings();
            settings.masterVisible = true;
            settings.panes[histogramPane].windowedEnabled = true;
            viewer.SetOverlaySettings(settings);
            Expect(PumpMessagesUntil([&] { return visibleHdr() && histogramReady(); }, 5000),
                   "The HDR viewer did not retain the enabled histogram pane and its SDR source");
        }
        SendMessageW(viewer.Hwnd(), WM_KEYDOWN, '1', 0);
        SendMessageW(viewer.Hwnd(), WM_KEYDOWN, 'R', 0);
        SendMessageW(viewer.Hwnd(), WM_KEYDOWN, VK_DOWN, 0);
        Expect(PumpMessagesUntil([&] { return viewer.CurrentZoomPercent() == 100; }, 5000),
               "The HDR viewer did not repaint at actual size");
        const auto geometry = Access::ViewGeometry(viewer);
        Expect(std::get<1>(geometry) != 0 && std::get<3>(geometry) != 0.0,
               "Could not set a non-default view for the HDR/SDR handoff");
        if (outputs.alternateHdr)
        {
            moveTo(outputs.alternateHdr);
            UpdateWindow(viewer.Hwnd());
            Expect(visibleHdr() && Access::RawHdrFrame(viewer) == firstFrame.lock(),
                   "Changing HDR outputs did not reuse the prepared frame");
            moveTo(outputs.hdr);
            UpdateWindow(viewer.Hwnd());
            Expect(visibleHdr() && Access::RawHdrFrame(viewer) == firstFrame.lock()
                       && Access::ViewGeometry(viewer) == geometry,
                   "Returning to the brighter HDR output lost the frame or view geometry");
        }
        if (outputs.sdr)
        {
            moveTo(outputs.sdr);
            Expect(PumpMessagesUntil([&] { return !visibleHdr() && Access::PaintedImage(viewer, 0); }, 5000),
                   "The RAW photo did not fall back on the SDR output");
            Expect(Access::RawHdrFrame(viewer) == firstFrame.lock() && Access::ViewGeometry(viewer) == geometry,
                   "Moving to SDR discarded the retained source or view geometry");
            if (camera == RawHdrPilotFixture::CanonR6)
                Expect(histogramReady(), "Moving to SDR did not restore the RGB histogram in the same pane");
            moveTo(outputs.hdr);
            Expect(PumpMessagesUntil(visibleHdr, 5000) && Access::RawHdrFrame(viewer) == firstFrame.lock()
                       && Access::ViewGeometry(viewer) == geometry,
                   "Returning to HDR did not preserve the retained source and view geometry");
        }
        else
        {
            std::cout << "RAW HDR monitor handoff not tested: no active SDR output.\n";
        }

        if (canon7d)
        {
            Access::Navigate(viewer, 1);
            Expect(PumpMessagesUntil([&] { return viewer.CurrentIndex() == 1 && visibleHdr()
                                                 && Access::RawHdrFrame(viewer) != firstFrame.lock(); }, 40000),
                   "The second Canon full RAW capture did not reach HDR");
            const auto chart = Access::RawHdrFrame(viewer);
            Expect(chart && chart->width == input.width && chart->height == input.height,
                   "The Canon chart crop differs from the first full RAW capture");
            expectPreviewTones(*chart);
            const double white = tileNits(*chart, 15, 69, 100, 7, 7);
            std::cout << "Canon 7D FP16 chart white: " << white << " nits\n";
            Expect(white > 190.0 && white < 220.0, "The Canon HDR curve lifted the control chart's diffuse white");
        }

        const int fallbackIndex = canon7d ? 2 : 1;
        Access::Navigate(viewer, fallbackIndex);
        if (!d500)
        {
            Expect(PumpMessagesUntil([&] { return Access::PaintedImage(viewer, fallbackIndex) && Access::RawHdrAttemptFinished(viewer); }, 40000)
                       && !visibleHdr() && !Access::RawHdrFrame(viewer),
                   "The unsupported JPEG did not remain in SDR on the HDR display");
        }
        else
        {
            Expect(PumpMessagesUntil([&] { return Access::RawHdrPending(viewer); }, 10000), "No RAW HDR navigation request was queued");
            hyperbrowse::decode::SetLibRawOutOfProcessEnabled(false);
            Access::Navigate(viewer, 0);
            Access::Navigate(viewer, 1);
            Expect(PumpMessagesUntil([&] { return viewer.CurrentIndex() == 1 && visibleHdr()
                                                 && Access::RawHdrFrame(viewer) != firstFrame.lock(); }, 40000),
                   "Rapid navigation or a helper preference change prevented the new image reaching HDR");
            {
                const auto current = Access::RawHdrFrame(viewer);
                Expect(current && tileNits(*current, 3, 1, 16) < 240.0,
                       "The viewer used the stale highlight frame instead of the selected control");
                expectPreviewTones(*current);
            }

            viewer.SetRawHdrEnabled(false);
            Expect(PumpMessagesUntil([&] { return !visibleHdr() && Access::PaintedImage(viewer, 1); }, 5000),
                   "Disabling the pilot did not return the same open image to SDR");
            if (outputs.sdr) moveTo(outputs.sdr);
            viewer.SetRawHdrEnabled(true);
            if (outputs.sdr)
            {
                Expect(PumpMessagesUntil([&] { return Access::PaintedImage(viewer, 1); }, 5000)
                           && !visibleHdr() && !Access::RawHdrPending(viewer) && !Access::RawHdrFrame(viewer),
                       "Enabling the pilot on SDR should not decode a high-precision frame");
                moveTo(outputs.hdr);
            }
            Expect(PumpMessagesUntil([&] { return Access::RawHdrPending(viewer); }, 10000), "No RAW HDR work remained for the close check");
        }
        SendMessageW(viewer.Hwnd(), WM_CLOSE, 0, 0);
        Expect(!viewer.IsOpen(), "Closing the viewer left the window open during RAW HDR work");
        PROCESS_MEMORY_COUNTERS_EX memory{};
        Expect(K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),
                                       sizeof(memory)) != FALSE, "RAW HDR pilot memory query failed");
        const auto milliseconds = [&](auto end) { return std::chrono::duration<double, std::milli>(end - started).count(); };
        std::cout << input.label
                  << " viewer first SDR paint " << milliseconds(firstSdr) << " ms; first HDR present "
                  << milliseconds(firstHdr) << " ms; peak viewer process working set "
                  << memory.PeakWorkingSetSize / (1024.0 * 1024.0) << " MiB\n";
    }

    void RunViewerRawSdrBaseline(HINSTANCE instance, HWND ownerWindow)
    {
        using Access = hyperbrowse::viewer::ViewerOverlayTestAccess;
        using Clock = std::chrono::steady_clock;
        const auto fixtureRoot = fs::path(HYPERBROWSE_TESTS_SOURCE_DIR) / L"fixtures" / L"raw";
        const auto item = [&](const wchar_t* name)
        {
            const auto path = fixtureRoot / name;
            auto result = MakeMetadataItem(name, path.wstring(), 0);
            result.fileType = path.extension().wstring().substr(1);
            return result;
        };
        auto measurePaint = [&](const hyperbrowse::viewer::ViewerWindow& viewer, int index, Clock::time_point start)
        {
            Expect(PumpMessagesUntil([&]() { return Access::PaintedImage(viewer, index); }, 10000),
                   "RAW SDR baseline did not paint the requested fixture");
            return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        };

        hyperbrowse::viewer::ViewerWindow viewer(instance);
        viewer.SetPrefetchDepthOverride(0);
        auto d1 = item(L"RAW_NIKON_D1.NEF");
        auto p7000 = item(L"RAW_NIKON_P7000.NRW");
        auto startedAt = Clock::now();
        Expect(viewer.Open(ownerWindow, {std::move(d1), std::move(p7000)}, 0, true), "RAW SDR baseline viewer did not open");
        const auto openMs = measurePaint(viewer, 0, startedAt);
        startedAt = Clock::now();
        Access::Navigate(viewer, 1);
        const auto nextMs = measurePaint(viewer, 1, startedAt);
        startedAt = Clock::now();
        Access::Navigate(viewer, 0);
        const auto backMs = measurePaint(viewer, 0, startedAt);

        PROCESS_MEMORY_COUNTERS_EX memory{};
        Expect(K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),
                                       sizeof(memory)) != FALSE, "RAW SDR baseline memory query failed");
        std::cout << "RAW SDR baseline: NEF open paint " << openMs << " ms; NRW next paint " << nextMs
                  << " ms; NEF back paint " << backMs << " ms; peak process working set "
                  << memory.PeakWorkingSetSize / (1024.0 * 1024.0) << " MiB\n";
    }

    void RunViewerOverlayScenario(HINSTANCE instance, HWND ownerWindow)
    {
        RunLayoutAndPersistence();
        RunMatchingWidths();
        RunTextBounds();
        RunHistogramComputation();
        RunDialog(instance, ownerWindow);

        TempFolder root(L"HyperBrowseViewerOverlays");
        const auto first = root.Root() / L"first.png";
        const auto second = root.Root() / L"second.png";
        WriteTestImage(first, TestImageFormat::Png, 64, 32);
        WriteTestImage(second, TestImageFormat::Png, 40, 20);
        std::vector<browser::BrowserItem> items{
            {L"first.png", first.wstring(), L"PNG", L"", 1, 1, 64, 32},
            {L"second.png", second.wstring(), L"PNG", L"", 2, 2, 40, 20},
            {L"missing.png", (root.Root() / L"missing.png").wstring(), L"PNG", L"", 3, 3, 64, 32}};
        using Access = viewer::ViewerOverlayTestAccess;
        ViewerWindow window(instance);
        Expect(window.Open(ownerWindow, items, 0, false), "Unable to open histogram test viewer");
        Expect(PumpMessagesUntil([&] { return window.CurrentZoomPercent() > 0; }, 5000), "Histogram viewer did not decode");
        ViewerOverlaySettings settings;
        settings.panes[3].windowedEnabled = settings.panes[3].fullScreenEnabled = true;
        auto metadataSettings = settings;
        metadataSettings.panes[2].windowedEnabled = metadataSettings.panes[2].fullScreenEnabled = true;
        window.SetOverlaySettings(metadataSettings);
        Expect(Access::HasEllipsisTrimming(window),
            "Overlay text must visibly ellipsize long single-line labels");
        Expect(PumpMessagesUntil([&] { return !Access::Loading(window) && Access::Bins(window).visible; }, 5000),
            "Worker histogram did not complete");
        auto bins = Access::Bins(window);
        Expect(Access::HistogramText(window).empty(), "Ready histogram retained an unnecessary caption");
        Expect(Access::PaintHdrHistogram(window), "The HDR overlay did not paint RGB, luminance, and reference white in the same pane");
        Expect(PumpMessagesUntil([&] { return Access::MetadataReady(window); }, 5000),
            "Viewer metadata did not finish loading");
        Expect(Access::MetadataText(window).starts_with(
            L"Image Metadata\nName: first.png\nPath: " + first.parent_path().wstring() + L"\r\nType:"),
            "Metadata must label the name separately and show only the containing directory in Path");
        Expect(services::FormatImageInfoContent(items[0]).starts_with(L"Path: " + first.wstring() + L"\r\nType:"),
            "Image Information must retain the complete file path");
        Expect(Access::MetadataText(window).find(L"Full details:") == std::wstring::npos,
            "Metadata pane retained the removed image information shortcut hint");
        Expect(std::accumulate(bins.red.begin(), bins.red.end(), std::uint64_t{}) == 64 * 32
            && Access::Source(window) == Access::DisplaySource(window), "Viewer histogram did not scan full decoded source");
        window.ToggleFitActualSize();
        SendMessageW(window.Hwnd(), WM_KEYDOWN, L'R', 0);
        Expect(Access::Bins(window).red == bins.red, "Viewport transform changed histogram counts");
        Expect(Access::RejectStale(window) && Access::RejectWrongIdentity(window),
            "Viewer accepted stale histogram generation or content identity");
        const auto validImage = Access::DisplaySource(window);
        {
            std::promise<void> releaseNavigation;
            Expect(Access::BlockWorkers(window, releaseNavigation.get_future().share()),
                "Could not hold the replacement decode for viewer feedback coverage");
            struct ActivityPaintProbe
            {
                ViewerWindow& window;
                std::wstring_view expected;
                bool painted{};
            } probe{window, L"Loading image..."};
            const SUBCLASSPROC observePaint = [](HWND host, UINT message, WPARAM wParam, LPARAM lParam,
                                                UINT_PTR, DWORD_PTR data) -> LRESULT
            {
                auto& probe = *reinterpret_cast<ActivityPaintProbe*>(data);
                if (message == WM_PAINT && Access::ActivityText(probe.window) == probe.expected)
                {
                    probe.painted = true;
                }
                return DefSubclassProc(host, message, wParam, lParam);
            };
            const auto started = std::chrono::steady_clock::now();
            Access::Navigate(window, 2);
            Expect(Access::ActivityText(window).empty() && Access::DisplaySource(window) == validImage,
                "Navigation did not preserve the old image or flashed busy feedback immediately");
            Expect(SetWindowSubclass(window.Hwnd(), observePaint, 1, reinterpret_cast<DWORD_PTR>(&probe)) != FALSE,
                "Could not observe the viewer feedback paint");
            const bool painted = PumpMessagesUntil([&] { return probe.painted; }, 1500);
            RemoveWindowSubclass(window.Hwnd(), observePaint, 1);
            Expect(painted && std::chrono::steady_clock::now() - started >= std::chrono::milliseconds(250)
                       && Access::DisplaySource(window) == validImage,
                "A pending decode did not repaint with delayed feedback over the existing image");

            probe.expected = L"Moving 1 item(s)...";
            probe.painted = false;
            window.SetFileOperationActivity(std::wstring(probe.expected));
            Expect(Access::ActivityText(window) == L"Loading image...",
                "A new file operation hid the decode feedback before its delay elapsed");
            Expect(SetWindowSubclass(window.Hwnd(), observePaint, 1, reinterpret_cast<DWORD_PTR>(&probe)) != FALSE,
                "Could not observe the viewer file-operation feedback paint");
            const bool paintedOperation = PumpMessagesUntil([&] { return probe.painted; }, 1500);
            RemoveWindowSubclass(window.Hwnd(), observePaint, 1);
            Expect(paintedOperation, "A waiting file operation did not repaint the originating viewer");
            window.SetFileOperationActivity(L"Moving 1 item(s) - 25%");
            Expect(Access::ActivityText(window) == L"Moving 1 item(s) - 25%",
                "Known progress restarted the viewer feedback delay");
            window.SetFileOperationActivity({});
            Expect(Access::ActivityText(window) == L"Loading image...",
                "Finishing a file operation left a stale overlay or suppressed pending decode feedback");
            releaseNavigation.set_value();
        }
        Expect(PumpMessagesUntil([&] { return window.CurrentIndex() == 2 && !Access::ImageLoading(window); }, 5000)
            && Access::DisplaySource(window) == validImage && Access::ActivityText(window).empty(),
            "Failed replacement discarded the last valid displayed image or left a busy indicator");
        Access::Navigate(window, 0);
        Expect(PumpMessagesUntil([&] { return window.CurrentIndex() == 0 && !Access::ImageLoading(window); }, 5000),
            "Histogram viewer did not recover after a failed replacement");
        settings.masterVisible = false;
        window.SetOverlaySettings(settings);
        Expect(Access::Layout(window)[3].visibility == OverlayVisibility::MasterHidden, "Master switch changed pane configuration");
        RunContextMenu(ownerWindow, window);
        const bool statusEnabled = window.OverlaySettings().panes[1].fullScreenEnabled;
        Access::Command(window, ViewerWindow::kContextMenuTogglePaneBase + 1);
        Expect(!window.AreInfoOverlaysVisible() && window.OverlaySettings().panes[1].fullScreenEnabled != statusEnabled,
            "Individual pane toggle was blocked by master visibility");
        settings.masterVisible = true;
        settings.panes[0].corner = OverlayCorner::BottomLeft;
        window.SetOverlaySettings(settings);
        const auto moved = Access::Layout(window)[0];
        const auto repaintBounds = Access::PartialBounds(window);
        Expect(moved.visibility != OverlayVisibility::Shown || EqualRect(&moved.rect, &repaintBounds),
            "Moved file pane retained stale partial repaint bounds");
        Expect(PumpMessagesUntil([&] { return !Access::Loading(window); }, 5000), "Histogram did not resume after master switch");
        Expect(window.BeginCompareSession({0, 1}), "Overlay comparison did not start");
        Expect(PumpMessagesUntil([&] { Access::Focus(window, 1); return Access::DisplaySource(window) != nullptr; }, 5000),
            "Focused comparison image did not decode");
        Expect(PumpMessagesUntil([&] { return !Access::Loading(window) && Access::Bins(window).visible; }, 5000),
            "Focused comparison histogram did not complete");
        bins = Access::Bins(window);
        metadataSettings = window.OverlaySettings();
        metadataSettings.panes[2].windowedEnabled = metadataSettings.panes[2].fullScreenEnabled = true;
        window.SetOverlaySettings(metadataSettings);
        Expect(PumpMessagesUntil([&]
        {
            return Access::MetadataReady(window) && !Access::Loading(window) && Access::Bins(window).visible;
        }, 5000), "Focused comparison metadata did not finish loading");
        Expect(Access::MetadataText(window).starts_with(
            L"Image Metadata\nName: second.png\nPath: " + second.parent_path().wstring() + L"\r\nType:"),
            "Comparison metadata Name and folder-only Path did not follow the focused image");
        Expect(Access::MetadataText(window).find(L"Full details:") == std::wstring::npos,
            "Comparison metadata retained the removed image information shortcut hint");
        Expect(std::accumulate(bins.red.begin(), bins.red.end(), std::uint64_t{}) == 40 * 20,
            "Comparison histogram did not follow focused tile");
        Expect(Access::RejectStale(window), "Compare focus accepted stale histogram result");
        window.SetDarkTheme(true);
        ui::HighContrastOverrideForTesting() = true;
        Expect(Access::PaintGdi(window), "GDI overlay painter failed with high contrast enabled");
        InvalidateRect(window.Hwnd(), nullptr, FALSE);
        UpdateWindow(window.Hwnd());
        ui::HighContrastOverrideForTesting().reset();

        std::promise<void> release;
        Expect(Access::BlockWorkers(window, release.get_future().share()), "Could not queue shutdown ownership coverage");
        window.SetOverlaySettings(settings);
        Expect(Access::Loading(window), "Histogram did not expose explicit loading state");
        Expect(Access::HistogramText(window) == L"Loading histogram...",
            "Caption removal also removed the histogram loading state");
        SendMessageW(window.Hwnd(), WM_CLOSE, 0, 0);
        release.set_value();
        PumpMessagesFor(50);
        Expect(!window.IsOpen(), "Viewer did not close with histogram work pending");
        RunPropagation(instance, first);
    }
}
