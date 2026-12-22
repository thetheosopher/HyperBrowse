#include "ui/DetailsPanelHistogramPainter.h"

#include <d2d1_1.h>

#include <algorithm>
#include <cwchar>

#include "render/D2DRenderer.h"
#include "render/GdiText.h"
#include "util/Log.h"

namespace hyperbrowse::ui
{
    namespace
    {
        constexpr COLORREF kRedChannelColor = RGB(224, 98, 92);
        constexpr COLORREF kGreenChannelColor = RGB(112, 188, 102);
        constexpr COLORREF kBlueChannelColor = RGB(92, 150, 232);
        constexpr BYTE kGridMixAmount = 48;
        constexpr float kChannelStrokeWidth = 1.5f;

        COLORREF BlendColor(COLORREF baseColor, COLORREF mixColor, BYTE mixAmount)
        {
            const BYTE baseAmount = static_cast<BYTE>(255 - mixAmount);
            return RGB(
                (GetRValue(baseColor) * baseAmount + GetRValue(mixColor) * mixAmount) / 255,
                (GetGValue(baseColor) * baseAmount + GetGValue(mixColor) * mixAmount) / 255,
                (GetBValue(baseColor) * baseAmount + GetBValue(mixColor) * mixAmount) / 255);
        }

        void DrawTrace(ID2D1RenderTarget& target, std::span<const std::uint32_t> bins,
                       std::uint32_t peak, const D2D1_RECT_F& plot, ID2D1Brush& brush)
        {
            const float xScale = (std::max)(0.0f, plot.right - plot.left - 1.0f) / static_cast<float>(bins.size() - 1);
            const float heightScale = (std::max)(0.0f, plot.bottom - plot.top - 1.0f) / static_cast<float>(peak);
            for (std::size_t index = 1; index < bins.size(); ++index)
            {
                target.DrawLine(
                    D2D1::Point2F(plot.left + static_cast<float>(index - 1) * xScale, plot.bottom - bins[index - 1] * heightScale),
                    D2D1::Point2F(plot.left + static_cast<float>(index) * xScale, plot.bottom - bins[index] * heightScale),
                    &brush, kChannelStrokeWidth);
            }
        }
    }

    void DetailsPanelHistogramPainter::PaintD2D(ID2D1RenderTarget* renderTarget,
                                                 const State& state,
                                                 const Palette& palette,
                                                 ID2D1Brush* borderBrush,
                                                 ID2D1Brush* mutedBrush,
                                                 IDWriteTextFormat* textFormat)
    {
        if (!renderTarget || !borderBrush || !mutedBrush || !textFormat || IsRectEmpty(&state.rect))
        {
            return;
        }

        const auto createBrush = [renderTarget](COLORREF color)
        {
            render::ComPtr<ID2D1SolidColorBrush> brush;
            renderTarget->CreateSolidColorBrush(render::ToD2DColor(color), brush.GetAddressOf());
            return brush;
        };
        const auto histogramBrush = createBrush(palette.background);
        if (histogramBrush)
        {
            renderTarget->FillRectangle(render::ToD2DRect(state.rect), histogramBrush.Get());
        }
        renderTarget->DrawRectangle(render::ToD2DRect(state.rect), borderBrush, 1.0f);

        RECT textRect = state.rect;
        InflateRect(&textRect, -8, -8);
        const auto drawText = [renderTarget, textFormat, mutedBrush](const wchar_t* text, const RECT& rect)
        {
            if (text && *text && rect.right > rect.left && rect.bottom > rect.top)
            {
                renderTarget->DrawText(text,
                                       static_cast<UINT32>(std::wcslen(text)),
                                       textFormat,
                                       render::ToD2DRect(rect),
                                       mutedBrush);
            }
        };
        if (state.loading)
        {
            drawText(L"Loading histogram...", textRect);
            return;
        }
        if (!state.visible || state.peak == 0)
        {
            drawText(L"Histogram unavailable", textRect);
            return;
        }

        const int chartLeft = state.rect.left + 6;
        const int chartTop = state.rect.top + 6;
        const int chartRight = state.rect.right - 6;
        const int chartBottom = state.rect.bottom - 6;
        const int chartHeight = (std::max)(1, chartBottom - chartTop);
        const auto plot = D2D1::RectF(static_cast<float>(chartLeft), static_cast<float>(chartTop),
                                      static_cast<float>(chartRight), static_cast<float>(chartBottom));
        const auto gridBrush = createBrush(BlendColor(palette.background, palette.border, kGridMixAmount));
        if (gridBrush)
        {
            for (int level = 1; level < 4; ++level)
            {
                const float y = static_cast<float>(chartTop)
                    + (static_cast<float>(chartHeight - 1) * static_cast<float>(level) / 4.0f);
                renderTarget->DrawLine(
                    render::ToD2DPoint(static_cast<float>(chartLeft), y),
                    render::ToD2DPoint(static_cast<float>(chartRight), y),
                    gridBrush.Get(),
                    1.0f);
            }
        }
        const auto drawChannel = [&](const auto& values, COLORREF color)
        {
            const auto channelBrush = createBrush(color);
            if (channelBrush) DrawTrace(*renderTarget, values, state.peak, plot, *channelBrush.Get());
        };
        drawChannel(state.red, kRedChannelColor);
        drawChannel(state.green, kGreenChannelColor);
        drawChannel(state.blue, kBlueChannelColor);
    }

    void DetailsPanelHistogramPainter::PaintHdrD2D(ID2D1RenderTarget& renderTarget,
                                                   std::span<const std::uint32_t> luminance,
                                                   const std::array<std::span<const std::uint32_t>, 3>& rgb,
                                                   const D2D1_RECT_F& plot,
                                                   float referenceWhitePosition,
                                                   float sdrWhiteScale,
                                                   ID2D1Brush& luminanceBrush,
                                                   ID2D1Brush& guideBrush)
    {
        if (plot.right <= plot.left + 1.0f || plot.bottom <= plot.top + 1.0f) return;
        if (luminance.size() < 2 || std::any_of(rgb.begin(), rgb.end(),
            [&](const auto& channel) { return channel.size() != luminance.size(); }))
        {
            util::LogError(L"Viewer HDR histogram has mismatched bin counts.");
            return;
        }
        auto peak = *std::max_element(luminance.begin(), luminance.end());
        for (const auto channel : rgb)
            peak = (std::max)(peak, *std::max_element(channel.begin(), channel.end()));
        if (peak == 0) return;
        const float guideX = plot.left + (plot.right - plot.left - 1.0f) * referenceWhitePosition;
        renderTarget.DrawLine(D2D1::Point2F(guideX, plot.top), D2D1::Point2F(guideX, plot.bottom), &guideBrush);
        renderTarget.DrawLine(D2D1::Point2F(plot.left, plot.bottom), D2D1::Point2F(plot.right, plot.bottom), &guideBrush);

        render::ComPtr<ID2D1SolidColorBrush> channelBrush;
        const auto hr = renderTarget.CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), channelBrush.GetAddressOf());
        if (SUCCEEDED(hr))
        {
            constexpr std::array colors{kRedChannelColor, kGreenChannelColor, kBlueChannelColor};
            for (std::size_t channel = 0; channel < colors.size(); ++channel)
            {
                const auto srgb = render::ToD2DColor(colors[channel]);
                const auto color = D2D1ConvertColorSpace(D2D1_COLOR_SPACE_SRGB, D2D1_COLOR_SPACE_SCRGB, &srgb);
                channelBrush->SetColor(D2D1::ColorF(color.r * sdrWhiteScale, color.g * sdrWhiteScale, color.b * sdrWhiteScale));
                DrawTrace(renderTarget, rgb[channel], peak, plot, *channelBrush.Get());
            }
        }
        else
        {
            util::LogError(L"Could not create the viewer HDR histogram RGB brush. HRESULT=" + std::to_wstring(hr));
        }
        DrawTrace(renderTarget, luminance, peak, plot, luminanceBrush);
    }

    void DetailsPanelHistogramPainter::PaintGdi(HDC hdc,
                                                 const State& state,
                                                 const Palette& palette,
                                                 HFONT textFont)
    {
        if (!hdc || IsRectEmpty(&state.rect))
        {
            return;
        }

        const HBRUSH histogramBrush = CreateSolidBrush(palette.background);
        FillRect(hdc, &state.rect, histogramBrush);
        DeleteObject(histogramBrush);

        const HPEN histogramBorderPen = CreatePen(PS_SOLID, 1, palette.border);
        const HGDIOBJ oldPen = SelectObject(hdc, histogramBorderPen);
        MoveToEx(hdc, state.rect.left, state.rect.top, nullptr);
        LineTo(hdc, state.rect.right, state.rect.top);
        LineTo(hdc, state.rect.right, state.rect.bottom);
        LineTo(hdc, state.rect.left, state.rect.bottom);
        LineTo(hdc, state.rect.left, state.rect.top);
        SelectObject(hdc, oldPen);
        DeleteObject(histogramBorderPen);

        const HFONT resolvedFont = textFont
            ? textFont
            : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        RECT textRect = state.rect;
        InflateRect(&textRect, -8, -8);
        if (state.loading)
        {
            render::DrawGdiText(hdc,
                                resolvedFont,
                                L"Loading histogram...",
                                -1,
                                textRect,
                                DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                palette.mutedText,
                                palette.background);
            return;
        }
        if (!state.visible || state.peak == 0)
        {
            render::DrawGdiText(hdc,
                                resolvedFont,
                                L"Histogram unavailable",
                                -1,
                                textRect,
                                DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                palette.mutedText,
                                palette.background);
            return;
        }

        const int chartLeft = state.rect.left + 6;
        const int chartTop = state.rect.top + 6;
        const int chartRight = state.rect.right - 6;
        const int chartBottom = state.rect.bottom - 6;
        const int chartWidth = (std::max)(1, chartRight - chartLeft);
        const int chartHeight = (std::max)(1, chartBottom - chartTop);
        const HPEN gridPen = CreatePen(
            PS_SOLID,
            1,
            BlendColor(palette.background, palette.border, kGridMixAmount));
        const HGDIOBJ oldGridPen = SelectObject(hdc, gridPen);
        for (int level = 1; level < 4; ++level)
        {
            const int y = chartTop + MulDiv(chartHeight - 1, level, 4);
            MoveToEx(hdc, chartLeft, y, nullptr);
            LineTo(hdc, chartRight, y);
        }
        SelectObject(hdc, oldGridPen);
        DeleteObject(gridPen);

        const auto drawChannel = [&](const auto& values, COLORREF color)
        {
            const HPEN channelPen = CreatePen(PS_SOLID, 2, color);
            const HGDIOBJ oldChannelPen = SelectObject(hdc, channelPen);
            for (std::size_t index = 0; index < DetailsPanelHistogram::kBinCount; ++index)
            {
                const int x = chartLeft + MulDiv(static_cast<int>(index),
                                                 chartWidth - 1,
                                                 static_cast<int>(DetailsPanelHistogram::kBinCount - 1));
                const int valueHeight = MulDiv(static_cast<int>(values[index]),
                                               chartHeight - 1,
                                               static_cast<int>(state.peak));
                const int y = chartBottom - valueHeight;
                if (index == 0)
                {
                    MoveToEx(hdc, x, y, nullptr);
                }
                else
                {
                    LineTo(hdc, x, y);
                }
            }
            SelectObject(hdc, oldChannelPen);
            DeleteObject(channelPen);
        };
        drawChannel(state.red, kRedChannelColor);
        drawChannel(state.green, kGreenChannelColor);
        drawChannel(state.blue, kBlueChannelColor);
    }
}
