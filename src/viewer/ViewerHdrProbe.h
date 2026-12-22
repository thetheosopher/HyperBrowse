#pragma once

#include <windows.h>
#include <d2d1_1.h>
#include <d3d11.h>
#include <dwrite.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <functional>
#include <memory>

namespace hyperbrowse::viewer
{
    struct ViewerRawHdrFrame;
    using DrawRawHdrPhoto = std::function<bool(ID2D1DeviceContext*, ID2D1Image*, float)>;

    // S_OK: active HDR with a measured SDR white scale. S_FALSE: output is in SDR.
    HRESULT QueryViewerHdrOutput(HMONITOR monitor, float& sdrWhiteScale, float* peakNits = nullptr);
    D2D1_COLOR_F ToHdrSdrColor(COLORREF color, float sdrWhiteScale);

    class ViewerHdrProbeSurface
    {
    public:
        ViewerHdrProbeSurface() = default;
        ~ViewerHdrProbeSurface();
        ViewerHdrProbeSurface(const ViewerHdrProbeSurface&) = delete;
        ViewerHdrProbeSurface& operator=(const ViewerHdrProbeSurface&) = delete;

        HRESULT Initialize(HWND parent, SIZE size, D3D_DRIVER_TYPE driver = D3D_DRIVER_TYPE_HARDWARE);
        HRESULT Draw(SIZE size, UINT dpi, float sdrWhiteScale);
        HRESULT DrawPhoto(SIZE size, const std::shared_ptr<const ViewerRawHdrFrame>& frame,
                          float sdrWhiteScale, float peakNits, const DrawRawHdrPhoto& draw);
        HRESULT Present();

    private:
        friend struct ViewerHdrProbeTestAccess;

        HRESULT BindBackBuffer();
        HRESULT PrepareFrame(SIZE size, UINT dpi);
        HRESULT UpdateHighlightExpansion(float peakNits);

        HWND child_{};
        SIZE size_{};
        Microsoft::WRL::ComPtr<ID3D11Device> device_;
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> immediateContext_;
        Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain_;
        Microsoft::WRL::ComPtr<ID2D1DeviceContext> drawingContext_;
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> target_;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;
        Microsoft::WRL::ComPtr<IDWriteTextFormat> textFormat_;
        std::shared_ptr<const ViewerRawHdrFrame> photoFrame_;
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> photoBitmap_;
        Microsoft::WRL::ComPtr<ID2D1Effect> photoToneMap_;
        Microsoft::WRL::ComPtr<ID2D1Effect> photoHighlightExpand_;
        float photoHighlightPeakNits_{};
        bool highlightExpansionOverBudget_{};
    };

    class ViewerHdrProbe
    {
    public:
        static bool IsRequested();
        bool RefreshOutput(HWND viewer, bool force = false);
        bool NeedsPresent() const noexcept { return needsPresent_; }
        bool CanPresent() const noexcept { return outputStatus_ == S_OK && !presentationFailed_; }
        bool Paint(HWND viewer, const std::shared_ptr<const ViewerRawHdrFrame>& frame = {}, const DrawRawHdrPhoto& draw = {});
        void Suspend();
        void Reset();

    private:
        HMONITOR monitor_{};
        HRESULT outputStatus_{S_FALSE};
        float sdrWhiteScale_{};
        float peakNits_{};
        bool presentationFailed_{};
        bool needsPresent_{};
        bool hasPresented_{};
        std::unique_ptr<ViewerHdrProbeSurface> surface_;
    };
}
