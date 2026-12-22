#pragma once

#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

#include "browser/BrowserModel.h"
#include "cache/ThumbnailCache.h"
#include "decode/LinearRawImage.h"

namespace hyperbrowse::decode
{
    struct SupportedFileType
    {
        const wchar_t* extension{};
        const wchar_t* description{};
        bool raw{};
    };

    enum class ThumbnailDecodeFailureKind : int
    {
        None = 0,
        DecodeFailed = 1,
        TimedOut = 2,
    };

#if defined(HYPERBROWSE_ENABLE_LIBRAW)
    enum class LibRawHelperMode
    {
        Thumbnail = 0,
        FullImage = 1,
        LinearRgb16 = 2,
    };

    struct LibRawHelperInvocation
    {
        LibRawHelperMode mode{LibRawHelperMode::Thumbnail};
        std::wstring filePath;
        std::wstring outputFilePath;
        int targetWidth{};
        int targetHeight{};
    };

    bool RunLibRawHelperInvocation(const LibRawHelperInvocation& invocation,
                                   std::wstring* errorMessage = nullptr);
#endif

    bool IsLibRawBuildEnabled();
    void SetLibRawOutOfProcessEnabled(bool enabled);
    bool IsLibRawOutOfProcessEnabled();
    std::uint64_t LibRawHelperPreferenceGeneration();
    std::wstring DescribeRawDecodingState();

    void SetNvJpegAccelerationEnabled(bool enabled);
    bool IsNvJpegAccelerationEnabled();
    bool IsNvJpegBuildEnabled();
    bool IsNvJpegRuntimeAvailable();
    std::wstring DescribeJpegAccelerationState();

    std::span<const SupportedFileType> SupportedFileTypes();
    bool IsWicFileType(std::wstring_view fileType);
    bool IsRawFileType(std::wstring_view fileType);
    bool CanDecodeThumbnail(const browser::BrowserItem& item);
    bool CanDecodeFullImage(const browser::BrowserItem& item);
    ThumbnailDecodeFailureKind ClassifyThumbnailDecodeFailure(std::wstring_view errorMessage);

    std::shared_ptr<const cache::CachedThumbnail> DecodeThumbnailCpuOnly(const cache::ThumbnailCacheKey& key,
                                                                         std::wstring* errorMessage = nullptr,
                                                                         ThumbnailDecodeFailureKind* failureKind = nullptr);
    std::shared_ptr<const cache::CachedThumbnail> DecodeThumbnail(const cache::ThumbnailCacheKey& key,
                                                                  std::wstring* errorMessage = nullptr,
                                                                  ThumbnailDecodeFailureKind* failureKind = nullptr);
    std::vector<std::shared_ptr<const cache::CachedThumbnail>> DecodeThumbnailBatch(
        const std::vector<cache::ThumbnailCacheKey>& keys,
        std::vector<std::wstring>* errorMessages = nullptr,
        std::vector<ThumbnailDecodeFailureKind>* failureKinds = nullptr);
    std::shared_ptr<const cache::CachedThumbnail> DecodeFullImage(const browser::BrowserItem& item,
                                                                  std::wstring* errorMessage);
    std::shared_ptr<const cache::CachedThumbnail> DecodeViewerFullImage(const browser::BrowserItem& item,
                                                                        std::wstring* errorMessage);

    bool IsLinearRawCandidate(std::wstring_view fileType);
    std::optional<LinearRawImage> DecodeLinearRaw(const browser::BrowserItem& item, std::wstring& errorMessage,
                                                std::stop_token stop = {});
}