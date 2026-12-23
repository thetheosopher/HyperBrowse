#include "viewer/ViewerHdrProbe.h"

#include <d2d1_1helper.h>
#include <d2d1effects_2.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "render/D2DRenderer.h"
#include "util/Log.h"
#include "viewer/ViewerRawHdr.h"

namespace
{
    using Microsoft::WRL::ComPtr;

    constexpr wchar_t kProbeWindowClass[] = L"HyperBrowseViewerHdrProbe";
    constexpr auto kFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
    constexpr auto kColorSpace = DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709;
    constexpr float kScRgbWhiteNits = 80.0f;
    constexpr float kQualifiedHdrPeakNits = 1400.0f;
    constexpr std::array kPatchNits{80.0f, 400.0f, 1000.0f};
    constexpr std::array<std::wstring_view, 3> kPatchLabels{L"80 nits", L"400 nits", L"1000 nits"};

    HRESULT LastErrorResult()
    {
        const DWORD error = GetLastError();
        return error == ERROR_SUCCESS ? E_FAIL : HRESULT_FROM_WIN32(error);
    }

    LRESULT CALLBACK ProbeWindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            ValidateRect(hwnd, nullptr);
            return 0;
        default:
            return DefWindowProcW(hwnd, message, wParam, lParam);
        }
    }

    HRESULT ReadSdrWhiteScale(const wchar_t* deviceName, float& scale)
    {
        std::vector<DISPLAYCONFIG_PATH_INFO> paths;
        std::vector<DISPLAYCONFIG_MODE_INFO> modes;
        UINT32 pathCount{};
        LONG result = ERROR_INSUFFICIENT_BUFFER;
        for (int attempt = 0; attempt < 3 && result == ERROR_INSUFFICIENT_BUFFER; ++attempt)
        {
            UINT32 modeCount{};
            result = GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount);
            if (result != ERROR_SUCCESS) return HRESULT_FROM_WIN32(result);
            paths.resize(pathCount);
            modes.resize(modeCount);
            result = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr);
        }
        if (result != ERROR_SUCCESS) return HRESULT_FROM_WIN32(result);
        paths.resize(pathCount);

        const DISPLAYCONFIG_PATH_TARGET_INFO* target = nullptr;
        for (const auto& path : paths)
        {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
            source.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(source), path.sourceInfo.adapterId, path.sourceInfo.id};
            result = DisplayConfigGetDeviceInfo(&source.header);
            if (result != ERROR_SUCCESS) continue;
            if (std::wstring_view(source.viewGdiDeviceName) != deviceName) continue;
            // A cloned desktop source does not identify a unique SDR white level.
            if (target) return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            target = &path.targetInfo;
        }
        if (!target) return DXGI_ERROR_NOT_FOUND;

        DISPLAYCONFIG_SDR_WHITE_LEVEL white{};
        white.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL, sizeof(white), target->adapterId, target->id};
        result = DisplayConfigGetDeviceInfo(&white.header);
        if (result != ERROR_SUCCESS) return HRESULT_FROM_WIN32(result);
        if (white.SDRWhiteLevel == 0) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        scale = static_cast<float>(white.SDRWhiteLevel) / 1000.0f;
        return S_OK;
    }

    float LinearSrgb(float channel)
    {
        return channel <= 0.04045f ? channel / 12.92f : std::pow((channel + 0.055f) / 1.055f, 2.4f);
    }

    D2D1_COLOR_F SdrGray(float srgb, float scale)
    {
        const float linear = LinearSrgb(srgb) * scale;
        return D2D1::ColorF(linear, linear, linear, 1.0f);
    }
}

namespace hyperbrowse::viewer
{
    HRESULT QueryViewerHdrOutput(HMONITOR monitor, float& sdrWhiteScale, float* peakNits)
    {
        sdrWhiteScale = 0.0f;
        if (!monitor) return E_INVALIDARG;

        ComPtr<IDXGIFactory1> factory;
        HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()));
        if (FAILED(hr)) return hr;
        for (UINT adapterIndex = 0;; ++adapterIndex)
        {
            ComPtr<IDXGIAdapter1> adapter;
            hr = factory->EnumAdapters1(adapterIndex, adapter.GetAddressOf());
            if (FAILED(hr)) return hr;
            for (UINT outputIndex = 0;; ++outputIndex)
            {
                ComPtr<IDXGIOutput> output;
                hr = adapter->EnumOutputs(outputIndex, output.GetAddressOf());
                if (hr == DXGI_ERROR_NOT_FOUND) break;
                if (FAILED(hr)) return hr;
                DXGI_OUTPUT_DESC desc{};
                hr = output->GetDesc(&desc);
                if (FAILED(hr)) return hr;
                if (!desc.AttachedToDesktop || desc.Monitor != monitor) continue;

                ComPtr<IDXGIOutput6> advancedOutput;
                hr = output.As(&advancedOutput);
                if (FAILED(hr)) return hr;
                DXGI_OUTPUT_DESC1 advancedDesc{};
                hr = advancedOutput->GetDesc1(&advancedDesc);
                if (FAILED(hr)) return hr;
                if (advancedDesc.ColorSpace != DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020) return S_FALSE;
                if (peakNits) *peakNits = advancedDesc.MaxLuminance;
                return ReadSdrWhiteScale(desc.DeviceName, sdrWhiteScale);
            }
        }
    }

    D2D1_COLOR_F ToHdrSdrColor(COLORREF color, float sdrWhiteScale)
    {
        const auto srgb = render::ToD2DColor(color);
        return D2D1::ColorF(LinearSrgb(srgb.r) * sdrWhiteScale, LinearSrgb(srgb.g) * sdrWhiteScale,
                            LinearSrgb(srgb.b) * sdrWhiteScale, 1.0f);
    }

    ViewerHdrProbeSurface::~ViewerHdrProbeSurface()
    {
        if (drawingContext_) drawingContext_->SetTarget(nullptr);
        target_.Reset();
        swapChain_.Reset();
        if (immediateContext_) immediateContext_->Flush();
        if (child_ && !DestroyWindow(child_))
        {
            util::LogLastError(L"DestroyWindow(ViewerHdrProbe)");
        }
    }

    HRESULT ViewerHdrProbeSurface::Initialize(HWND parent, SIZE size, D3D_DRIVER_TYPE driver)
    {
        if (size.cx <= 0 || size.cy <= 0) return E_INVALIDARG;
        const auto instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(parent, GWLP_HINSTANCE));
        WNDCLASSW windowClass{};
        windowClass.hInstance = instance;
        windowClass.lpfnWndProc = ProbeWindowProc;
        windowClass.lpszClassName = kProbeWindowClass;
        if (!RegisterClassW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return LastErrorResult();

        // A separate HWND keeps DXGI flip presentation and the legacy SDR painters off each other's surfaces.
        child_ = CreateWindowExW(0, kProbeWindowClass, nullptr, WS_CHILD, 0, 0, size.cx, size.cy,
                                 parent, nullptr, instance, nullptr);
        if (!child_) return LastErrorResult();

        HRESULT hr = D3D11CreateDevice(nullptr, driver, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                       D3D11_SDK_VERSION, device_.GetAddressOf(), nullptr, immediateContext_.GetAddressOf());
        if (FAILED(hr)) return hr;

        ComPtr<IDXGIDevice> dxgiDevice;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory;
        if (FAILED(hr = device_.As(&dxgiDevice))) return hr;
        if (FAILED(hr = dxgiDevice->GetAdapter(adapter.GetAddressOf()))) return hr;
        if (FAILED(hr = adapter->GetParent(IID_PPV_ARGS(factory.GetAddressOf())))) return hr;

        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = static_cast<UINT>(size.cx);
        desc.Height = static_cast<UINT>(size.cy);
        desc.Format = kFormat;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        if (FAILED(hr = factory->CreateSwapChainForHwnd(device_.Get(), child_, &desc, nullptr, nullptr,
                                                        swapChain_.GetAddressOf()))) return hr;
        if (FAILED(hr = factory->MakeWindowAssociation(child_, DXGI_MWA_NO_ALT_ENTER))) return hr;

        ComPtr<IDXGISwapChain3> swapChain3;
        UINT support{};
        if (FAILED(hr = swapChain_.As(&swapChain3))) return hr;
        if (FAILED(hr = swapChain3->CheckColorSpaceSupport(kColorSpace, &support))) return hr;
        if (!(support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT)) return DXGI_ERROR_UNSUPPORTED;
        if (FAILED(hr = swapChain3->SetColorSpace1(kColorSpace))) return hr;

        auto& renderer = render::D2DRenderer::Instance();
        if (!renderer.IsAvailable()) return E_FAIL;
        ComPtr<ID2D1Factory1> d2dFactory;
        ComPtr<ID2D1Device> drawingDevice;
        if (FAILED(hr = renderer.D2DFactory()->QueryInterface(IID_PPV_ARGS(d2dFactory.GetAddressOf())))) return hr;
        if (FAILED(hr = d2dFactory->CreateDevice(dxgiDevice.Get(), drawingDevice.GetAddressOf()))) return hr;
        if (FAILED(hr = drawingDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, drawingContext_.GetAddressOf()))) return hr;
        if (FAILED(hr = drawingContext_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), brush_.GetAddressOf()))) return hr;

        textFormat_ = renderer.CreateTextFormat(L"Segoe UI", 16.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (!textFormat_) return E_FAIL;
        if (FAILED(hr = textFormat_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER))) return hr;
        if (FAILED(hr = textFormat_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER))) return hr;
        if (FAILED(hr = textFormat_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP))) return hr;

        drawingContext_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        drawingContext_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        size_ = size;
        return BindBackBuffer();
    }

    HRESULT ViewerHdrProbeSurface::BindBackBuffer()
    {
        ComPtr<IDXGISurface> buffer;
        HRESULT hr = swapChain_->GetBuffer(0, IID_PPV_ARGS(buffer.GetAddressOf()));
        if (FAILED(hr)) return hr;
        const auto properties = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(kFormat, D2D1_ALPHA_MODE_IGNORE));
        hr = drawingContext_->CreateBitmapFromDxgiSurface(buffer.Get(), &properties, target_.GetAddressOf());
        if (SUCCEEDED(hr)) drawingContext_->SetTarget(target_.Get());
        return hr;
    }

    HRESULT ViewerHdrProbeSurface::PrepareFrame(SIZE size, UINT dpi)
    {
        if (size.cx <= 0 || size.cy <= 0 || dpi == 0) return E_INVALIDARG;
        if (size.cx != size_.cx || size.cy != size_.cy)
        {
            drawingContext_->SetTarget(nullptr);
            target_.Reset();
            HRESULT hr = swapChain_->ResizeBuffers(0, static_cast<UINT>(size.cx), static_cast<UINT>(size.cy), DXGI_FORMAT_UNKNOWN, 0);
            if (FAILED(hr)) return hr;
            if (FAILED(hr = BindBackBuffer())) return hr;
            if (!SetWindowPos(child_, nullptr, 0, 0, size.cx, size.cy, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE))
                return LastErrorResult();
            size_ = size;
        }

        drawingContext_->SetDpi(static_cast<float>(dpi), static_cast<float>(dpi));
        return S_OK;
    }

    HRESULT ViewerHdrProbeSurface::Draw(SIZE size, UINT dpi, float sdrWhiteScale)
    {
        if (!(sdrWhiteScale > 0.0f)) return E_INVALIDARG;
        const HRESULT hr = PrepareFrame(size, dpi);
        if (FAILED(hr)) return hr;
        const auto extent = drawingContext_->GetSize();
        const float column = extent.width / static_cast<float>(kPatchNits.size());
        drawingContext_->BeginDraw();
        const auto background = SdrGray(0.125f, sdrWhiteScale);
        drawingContext_->Clear(background);
        for (std::size_t i = 0; i < kPatchNits.size(); ++i)
        {
            const float left = static_cast<float>(i) * column;
            const float value = kPatchNits[i] / kScRgbWhiteNits;
            brush_->SetColor(D2D1::ColorF(value, value, value, 1.0f));
            drawingContext_->FillRectangle({left + 0.15f * column, 0.25f * extent.height,
                                            left + 0.85f * column, 0.60f * extent.height}, brush_.Get());
            brush_->SetColor(SdrGray(1.0f, sdrWhiteScale));
            drawingContext_->DrawText(kPatchLabels[i].data(), static_cast<UINT32>(kPatchLabels[i].size()), textFormat_.Get(),
                                      {left, 0.60f * extent.height, left + column, 0.72f * extent.height}, brush_.Get());
        }
        brush_->SetColor(SdrGray(0.5f, sdrWhiteScale));
        drawingContext_->FillRectangle({0.32f * extent.width, 0.76f * extent.height,
                                        0.48f * extent.width, 0.84f * extent.height}, brush_.Get());
        brush_->SetColor(SdrGray(1.0f, sdrWhiteScale));
        drawingContext_->FillRectangle({0.52f * extent.width, 0.76f * extent.height,
                                        0.68f * extent.width, 0.84f * extent.height}, brush_.Get());
        constexpr std::wstring_view footer = L"HDR presentation probe - SDR gray and reference white";
        drawingContext_->DrawText(footer.data(), static_cast<UINT32>(footer.size()), textFormat_.Get(),
                                  {0.0f, 0.84f * extent.height, extent.width, extent.height}, brush_.Get());
        return drawingContext_->EndDraw();
    }

    HRESULT ViewerHdrProbeSurface::UpdateHighlightExpansion(float peakNits)
    {
        HRESULT hr = S_OK;
        if (!photoHighlightExpand_)
        {
            ComPtr<ID2D1Effect> luminance, gainTable, expand;
            if (FAILED(hr = drawingContext_->CreateEffect(CLSID_D2D1ColorMatrix, luminance.GetAddressOf()))) return hr;
            if (FAILED(hr = drawingContext_->CreateEffect(CLSID_D2D1TableTransfer, gainTable.GetAddressOf()))) return hr;
            if (FAILED(hr = drawingContext_->CreateEffect(CLSID_D2D1ArithmeticComposite, expand.GetAddressOf()))) return hr;
            for (auto* effect : {luminance.Get(), gainTable.Get(), expand.Get()})
            {
                if (FAILED(hr = effect->SetValue(D2D1_PROPERTY_PRECISION, D2D1_BUFFER_PRECISION_16BPC_FLOAT))) return hr;
            }

            constexpr float normalize = kScRgbWhiteNits / kRawHdrReferencePeakNits;
            constexpr float r = 0.2126f * normalize;
            constexpr float g = 0.7152f * normalize;
            constexpr float b = 0.0722f * normalize;
            const auto matrix = D2D1::Matrix5x4F(r, r, r, 0, g, g, g, 0, b, b, b, 0, 0, 0, 0, 1, 0, 0, 0, 0);
            if (FAILED(hr = luminance->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX, matrix))) return hr;
            luminance->SetInput(0, photoBitmap_.Get());

            static constexpr auto table = []
            {
                std::array<float, 256> values{};
                constexpr float white = kRawHdrReferenceWhiteNits / kRawHdrReferencePeakNits;
                for (std::size_t index = 0; index < values.size(); ++index)
                {
                    const float nitsFraction = static_cast<float>(index) / static_cast<float>(values.size() - 1);
                    const float t = (nitsFraction - white) / (1.0f - white);
                    values[index] = nitsFraction <= white ? 1.0f : 1.0f - t * t / nitsFraction;
                }
                return values;
            }();
            for (const auto property : {D2D1_TABLETRANSFER_PROP_RED_TABLE, D2D1_TABLETRANSFER_PROP_GREEN_TABLE,
                                        D2D1_TABLETRANSFER_PROP_BLUE_TABLE})
            {
                if (FAILED(hr = gainTable->SetValue(property, D2D1_PROPERTY_TYPE_BLOB,
                        reinterpret_cast<const BYTE*>(table.data()), static_cast<UINT32>(sizeof(table))))) return hr;
            }
            gainTable->SetInputEffect(0, luminance.Get());
            expand->SetInput(0, photoBitmap_.Get());
            expand->SetInputEffect(1, gainTable.Get());
            photoHighlightExpand_ = std::move(expand);
        }

        if (peakNits == photoHighlightPeakNits_) return S_OK;
        const float extra = peakNits / kRawHdrReferencePeakNits - 1.0f;
        // Add a squared luminance shoulder with one gain for all three channels; opaque alpha stays one.
        hr = photoHighlightExpand_->SetValue(D2D1_ARITHMETICCOMPOSITE_PROP_COEFFICIENTS,
                                             D2D1::Vector4F(-extra, 1.0f + extra, 0.0f, 0.0f));
        if (SUCCEEDED(hr)) photoHighlightPeakNits_ = peakNits;
        return hr;
    }

    HRESULT ViewerHdrProbeSurface::DrawPhoto(SIZE size, const std::shared_ptr<const ViewerRawHdrFrame>& frame,
                                           float sdrWhiteScale, float peakNits, const DrawRawHdrPhoto& draw)
    {
        if (!draw || !std::isfinite(peakNits) || !(peakNits > 0.0f)) return DXGI_ERROR_UNSUPPORTED;
        HRESULT hr = PrepareFrame(size, 96);
        if (FAILED(hr)) return hr;
        if (photoFrame_ != frame)
        {
            photoToneMap_.Reset();
            photoHighlightExpand_.Reset();
            photoHighlightPeakNits_ = 0.0f;
            photoBitmap_.Reset();
            photoFrame_.reset();
            const auto bitmapProperties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                                                                   D2D1::PixelFormat(kFormat, D2D1_ALPHA_MODE_IGNORE), 96, 96);
            hr = drawingContext_->CreateBitmap(D2D1::SizeU(static_cast<UINT>(frame->width), static_cast<UINT>(frame->height)),
                frame->scRgbRgba16f.data(), static_cast<UINT>(frame->width) * 8, &bitmapProperties, photoBitmap_.GetAddressOf());
            if (FAILED(hr)) return hr;
            photoFrame_ = frame;
        }
        ID2D1Image* photo = photoBitmap_.Get();
        ComPtr<ID2D1Image> mapped;
        const bool expandHighlights = peakNits > kRawHdrReferencePeakNits;
        const bool expansionOverBudget = expandHighlights && !ViewerRawHdrFitsBudget(
            static_cast<std::uint64_t>(frame->width) * frame->height, static_cast<std::uint64_t>(size.cx) * size.cy,
            frame->memoryBudgetBytes, true);
        if (expansionOverBudget && !highlightExpansionOverBudget_)
            util::LogInfo(L"Viewer RAW HDR highlight expansion exceeds the memory budget; using the 600-nit reference.");
        highlightExpansionOverBudget_ = expansionOverBudget;
        if (!expandHighlights || expansionOverBudget)
        {
            photoHighlightExpand_.Reset();
            photoHighlightPeakNits_ = 0.0f;
        }
        if (peakNits < kRawHdrReferencePeakNits)
        {
            if (!photoToneMap_)
            {
                hr = drawingContext_->CreateEffect(CLSID_D2D1HdrToneMap, photoToneMap_.GetAddressOf());
                if (FAILED(hr)) return hr;
                photoToneMap_->SetInput(0, photo);
                if (FAILED(hr = photoToneMap_->SetValue(D2D1_HDRTONEMAP_PROP_INPUT_MAX_LUMINANCE, kRawHdrReferencePeakNits))) return hr;
                if (FAILED(hr = photoToneMap_->SetValue(D2D1_HDRTONEMAP_PROP_DISPLAY_MODE, D2D1_HDRTONEMAP_DISPLAY_MODE_HDR))) return hr;
            }
            if (FAILED(hr = photoToneMap_->SetValue(D2D1_HDRTONEMAP_PROP_OUTPUT_MAX_LUMINANCE, peakNits))) return hr;
            photoToneMap_->GetOutput(mapped.GetAddressOf());
            photo = mapped.Get();
        }
        else
        {
            photoToneMap_.Reset();
            if (expandHighlights && !expansionOverBudget)
            {
                if (FAILED(hr = UpdateHighlightExpansion(std::min(peakNits, kQualifiedHdrPeakNits)))) return hr;
                photoHighlightExpand_->GetOutput(mapped.GetAddressOf());
                photo = mapped.Get();
            }
        }
        drawingContext_->BeginDraw();
        const bool drawn = draw(drawingContext_.Get(), photo, sdrWhiteScale);
        hr = drawingContext_->EndDraw();
        return FAILED(hr) || drawn ? hr : E_FAIL;
    }

    HRESULT ViewerHdrProbeSurface::Present()
    {
        const HRESULT hr = swapChain_->Present(0, DXGI_PRESENT_DO_NOT_WAIT);
        if (SUCCEEDED(hr)) ShowWindow(child_, SW_SHOWNOACTIVATE);
        return hr;
    }

    bool ViewerHdrProbe::IsRequested()
    {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"HYPERBROWSE_VIEWER_HDR_PROBE", value, ARRAYSIZE(value)) == 1 && value[0] == L'1';
    }

    bool ViewerHdrProbe::RefreshOutput(HWND viewer, bool force)
    {
        const HMONITOR currentMonitor = MonitorFromWindow(viewer, MONITOR_DEFAULTTONEAREST);
        if (!force && currentMonitor == monitor_) return false;
        float scale{};
        float peak{};
        const HRESULT status = QueryViewerHdrOutput(currentMonitor, scale, &peak);
        if (monitor_ == currentMonitor && status == outputStatus_ && scale == sdrWhiteScale_ && peak == peakNits_) return false;

        monitor_ = currentMonitor;
        outputStatus_ = status;
        sdrWhiteScale_ = scale;
        peakNits_ = peak;
        presentationFailed_ = false;
        if (status != S_OK) Suspend();
        if (FAILED(status))
            util::LogError(L"Viewer HDR probe output query failed; using SDR. HRESULT=" + std::to_wstring(status));
        else if (status == S_FALSE)
            util::LogInfo(L"Viewer HDR probe inactive on this output; using SDR.");
        else
            util::LogInfo(L"Viewer HDR probe active output SDR white (nits)=" + std::to_wstring(scale * kScRgbWhiteNits)
                          + L", peak (nits)=" + std::to_wstring(peak));
        return true;
    }

    bool ViewerHdrProbe::Paint(HWND viewer, const std::shared_ptr<const ViewerRawHdrFrame>& frame, const DrawRawHdrPhoto& draw)
    {
        RefreshOutput(viewer);
        if (outputStatus_ != S_OK || presentationFailed_) return false;

        RECT client{};
        if (!GetClientRect(viewer, &client))
        {
            util::LogLastError(L"GetClientRect(ViewerHdrProbe)");
            Suspend();
            return false;
        }
        const SIZE size{client.right - client.left, client.bottom - client.top};
        if (size.cx <= 0 || size.cy <= 0 || IsIconic(viewer)) return false;

        HRESULT hr = S_OK;
        if (!surface_)
        {
            surface_ = std::make_unique<ViewerHdrProbeSurface>();
            hr = surface_->Initialize(viewer, size);
        }
        if (SUCCEEDED(hr))
            hr = frame ? surface_->DrawPhoto(size, frame, sdrWhiteScale_, peakNits_, draw)
                       : surface_->Draw(size, GetDpiForWindow(viewer), sdrWhiteScale_);
        if (SUCCEEDED(hr)) hr = surface_->Present();
        needsPresent_ = hr == DXGI_ERROR_WAS_STILL_DRAWING;
        if (needsPresent_) return hasPresented_;
        if (SUCCEEDED(hr))
        {
            if (!hasPresented_)
                util::LogInfo(frame ? L"Viewer RAW HDR submitted its first FP16 photo frame."
                                    : L"Viewer HDR probe submitted its first FP16 frame.");
            hasPresented_ = true;
            return true;
        }

        util::LogError(L"Viewer HDR probe presentation failed; using SDR. HRESULT=" + std::to_wstring(hr));
        Suspend();
        presentationFailed_ = true;
        return false;
    }

    void ViewerHdrProbe::Suspend()
    {
        needsPresent_ = false;
        hasPresented_ = false;
        surface_.reset();
    }

    void ViewerHdrProbe::Reset()
    {
        Suspend();
        monitor_ = nullptr;
        outputStatus_ = S_FALSE;
        sdrWhiteScale_ = 0.0f;
        peakNits_ = 0.0f;
        presentationFailed_ = false;
    }
}
