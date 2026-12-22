#include "decode/ImageDecoder.h"

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <limits>
#include <mutex>
#include <new>
#include <span>
#include <unordered_map>
#include <vector>

#if defined(HYPERBROWSE_ENABLE_LIBRAW)
#include <libraw/libraw.h>
#endif

#include "decode/NvJpegDecoder.h"
#include "decode/RawHelperProtocol.h"
#include "decode/WicColorTransform.h"
#include "decode/WicDecodeHelpers.h"
#include "decode/WicThumbnailDecoder.h"
#include "util/Diagnostics.h"

namespace fs = std::filesystem;

namespace
{
    using Microsoft::WRL::ComPtr;

    namespace wic = hyperbrowse::decode::wic_support;

    std::atomic_bool g_nvJpegEnabled{false};
    std::atomic_bool g_libRawOutOfProcessEnabled{true};
    std::atomic_uint64_t g_libRawHelperPreferenceGeneration{};
    constexpr DWORD kRawHelperThumbnailTimeoutMs = 8000;
    constexpr DWORD kRawHelperFullImageTimeoutMs = 30000;
    constexpr std::array<hyperbrowse::decode::SupportedFileType, 17> kSupportedFileTypes = {{
        {L"jpg", L"JPEG image", false},
        {L"jpeg", L"JPEG image", false},
        {L"png", L"PNG image", false},
        {L"gif", L"GIF image", false},
        {L"webp", L"WebP image", false},
        {L"heic", L"HEIC image", false},
        {L"jxl", L"JPEG XL image", false},
        {L"tif", L"TIFF image", false},
        {L"tiff", L"TIFF image", false},
        {L"arw", L"Sony RAW image", true},
        {L"cr2", L"Canon RAW image", true},
        {L"cr3", L"Canon RAW image", true},
        {L"dng", L"Digital Negative image", true},
        {L"nef", L"Nikon RAW image", true},
        {L"nrw", L"Nikon RAW image", true},
        {L"raf", L"Fujifilm RAW image", true},
        {L"rw2", L"Panasonic RAW image", true},
    }};

    class ScratchByteBufferPool
    {
    public:
        class Lease
        {
        public:
            Lease() = default;

            Lease(ScratchByteBufferPool* owner,
                  std::size_t classBytes,
                  std::vector<unsigned char>&& buffer) noexcept
                : owner_(owner)
                , classBytes_(classBytes)
                , buffer_(std::move(buffer))
            {
            }

            Lease(const Lease&) = delete;
            Lease& operator=(const Lease&) = delete;

            Lease(Lease&& other) noexcept
                : owner_(other.owner_)
                , classBytes_(other.classBytes_)
                , buffer_(std::move(other.buffer_))
            {
                other.owner_ = nullptr;
                other.classBytes_ = 0;
            }

            Lease& operator=(Lease&& other) noexcept
            {
                if (this == &other)
                {
                    return *this;
                }

                Release();
                owner_ = other.owner_;
                classBytes_ = other.classBytes_;
                buffer_ = std::move(other.buffer_);
                other.owner_ = nullptr;
                other.classBytes_ = 0;
                return *this;
            }

            ~Lease()
            {
                Release();
            }

            std::span<unsigned char> span() noexcept
            {
                return std::span<unsigned char>(buffer_.data(), buffer_.size());
            }

            std::span<const unsigned char> view() const noexcept
            {
                return std::span<const unsigned char>(buffer_.data(), buffer_.size());
            }

        private:
            friend class ScratchByteBufferPool;

            void Release() noexcept
            {
                if (!owner_)
                {
                    return;
                }

                owner_->Release(classBytes_, std::move(buffer_));
                owner_ = nullptr;
                classBytes_ = 0;
            }

            ScratchByteBufferPool* owner_{};
            std::size_t classBytes_{};
            std::vector<unsigned char> buffer_;
        };

        Lease Acquire(std::size_t byteCount)
        {
            const std::size_t classBytes = ClassBytesFor(byteCount);
            std::vector<unsigned char> buffer;

            {
                std::scoped_lock lock(mutex_);
                auto iterator = freeBuffers_.find(classBytes);
                if (iterator != freeBuffers_.end() && !iterator->second.empty())
                {
                    buffer = std::move(iterator->second.back());
                    iterator->second.pop_back();
                    hyperbrowse::util::IncrementCounter(L"thumbnail.decode.raw.scratch_pool.hit");
                }
            }

            if (buffer.capacity() < classBytes)
            {
                buffer.reserve(classBytes);
                hyperbrowse::util::IncrementCounter(L"thumbnail.decode.raw.scratch_pool.miss");
            }
            else if (buffer.empty())
            {
                hyperbrowse::util::IncrementCounter(L"thumbnail.decode.raw.scratch_pool.reused");
            }

            buffer.resize(byteCount);
            return Lease(this, classBytes, std::move(buffer));
        }

    private:
        static constexpr std::size_t kMinimumClassBytes = 256 * 1024;
        static constexpr std::size_t kMaximumBuffersPerClass = 4;

        static std::size_t ClassBytesFor(std::size_t byteCount) noexcept
        {
            std::size_t classBytes = kMinimumClassBytes;
            while (classBytes < byteCount && classBytes <= (std::numeric_limits<std::size_t>::max() / 2))
            {
                classBytes *= 2;
            }

            return std::max(classBytes, byteCount);
        }

        void Release(std::size_t classBytes, std::vector<unsigned char>&& buffer) noexcept
        {
            if (classBytes == 0)
            {
                return;
            }

            buffer.clear();

            std::scoped_lock lock(mutex_);
            std::vector<std::vector<unsigned char>>& bucket = freeBuffers_[classBytes];
            if (bucket.size() >= kMaximumBuffersPerClass)
            {
                hyperbrowse::util::IncrementCounter(L"thumbnail.decode.raw.scratch_pool.discarded");
                return;
            }

            bucket.push_back(std::move(buffer));
        }

        std::mutex mutex_;
        std::unordered_map<std::size_t, std::vector<std::vector<unsigned char>>> freeBuffers_;
    };

    ScratchByteBufferPool& RawScratchByteBufferPool()
    {
        static ScratchByteBufferPool pool;
        return pool;
    }

    bool ComputeBgraByteCount(int width, int height, std::size_t* byteCount)
    {
        if (!byteCount || width <= 0 || height <= 0)
        {
            return false;
        }

        const unsigned long long pixelCount = static_cast<unsigned long long>(width)
            * static_cast<unsigned long long>(height);
        const unsigned long long candidate = pixelCount * 4ULL;
        if (candidate > static_cast<unsigned long long>(std::numeric_limits<std::size_t>::max()))
        {
            return false;
        }

        *byteCount = static_cast<std::size_t>(candidate);
        return true;
    }

    hyperbrowse::decode::ThumbnailDecodeFailureKind ClassifyThumbnailFailureKindFromMessage(std::wstring_view errorMessage)
    {
        if (errorMessage.empty())
        {
            return hyperbrowse::decode::ThumbnailDecodeFailureKind::DecodeFailed;
        }

        std::wstring normalized(errorMessage);
        std::transform(normalized.begin(), normalized.end(), normalized.begin(), [](wchar_t value)
        {
            return static_cast<wchar_t>(towlower(value));
        });

        return normalized.find(L"timed out") != std::wstring::npos
            ? hyperbrowse::decode::ThumbnailDecodeFailureKind::TimedOut
            : hyperbrowse::decode::ThumbnailDecodeFailureKind::DecodeFailed;
    }
    constexpr const wchar_t* kRawHelperExecutableName = L"HyperBrowseRawHelper.exe";

    std::wstring NormalizeFileType(std::wstring_view fileType)
    {
        std::wstring normalized(fileType);
        if (!normalized.empty() && normalized.front() == L'.')
        {
            normalized.erase(normalized.begin());
        }

        std::transform(normalized.begin(), normalized.end(), normalized.begin(), [](wchar_t character)
        {
            return static_cast<wchar_t>(towlower(character));
        });
        return normalized;
    }

    std::wstring FileTypeFromPath(const std::wstring& filePath)
    {
        return NormalizeFileType(fs::path(filePath).extension().wstring());
    }

    std::wstring WideErrorString(const char* message)
    {
        if (!message)
        {
            return L"Unknown LibRaw error.";
        }

        return std::wstring(message, message + std::strlen(message));
    }

    std::wstring CurrentModuleDirectory()
    {
        std::wstring path(MAX_PATH, L'\0');
        while (true)
        {
            const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
            if (length == 0)
            {
                return {};
            }

            if (length < path.size() - 1)
            {
                path.resize(length);
                return fs::path(path).parent_path().wstring();
            }

            path.resize(path.size() * 2);
        }
    }

    std::wstring RawHelperExecutablePath()
    {
        const std::wstring moduleDirectory = CurrentModuleDirectory();
        if (moduleDirectory.empty())
        {
            return {};
        }

        return (fs::path(moduleDirectory) / kRawHelperExecutableName).wstring();
    }

    bool IsLibRawHelperExecutableAvailable()
    {
#if defined(HYPERBROWSE_ENABLE_LIBRAW)
        const std::wstring helperPath = RawHelperExecutablePath();
        return !helperPath.empty() && fs::exists(fs::path(helperPath));
#else
        return false;
#endif
    }

    std::wstring QuoteCommandLineArgument(std::wstring_view value)
    {
        std::wstring quoted;
        quoted.reserve(value.size() + 2);
        quoted.push_back(L'"');
        for (wchar_t character : value)
        {
            if (character == L'"')
            {
                quoted.push_back(L'\\');
            }
            quoted.push_back(character);
        }
        quoted.push_back(L'"');
        return quoted;
    }

    std::wstring CreateTemporaryOutputPath(std::wstring* errorMessage)
    {
        wchar_t tempDirectory[MAX_PATH]{};
        const DWORD tempDirectoryLength = GetTempPathW(static_cast<DWORD>(std::size(tempDirectory)), tempDirectory);
        if (tempDirectoryLength == 0 || tempDirectoryLength >= std::size(tempDirectory))
        {
            if (errorMessage)
            {
                *errorMessage = L"Failed to resolve the temporary directory for the RAW helper.";
            }
            return {};
        }

        wchar_t tempFile[MAX_PATH]{};
        if (GetTempFileNameW(tempDirectory, L"HBR", 0, tempFile) == 0)
        {
            if (errorMessage)
            {
                *errorMessage = L"Failed to create a temporary output file for the RAW helper.";
            }
            return {};
        }

        return tempFile;
    }

    bool ExtractBgraPixelsFromBitmap(HBITMAP bitmap,
                                     int width,
                                     int height,
                                     std::vector<unsigned char>* bgraPixels,
                                     std::wstring* errorMessage)
    {
        if (!bitmap || !bgraPixels || width <= 0 || height <= 0)
        {
            if (errorMessage)
            {
                *errorMessage = L"The RAW helper received an invalid bitmap surface.";
            }
            return false;
        }

        DIBSECTION dibSection{};
        if (GetObjectW(bitmap, sizeof(dibSection), &dibSection) != sizeof(dibSection) || !dibSection.dsBm.bmBits)
        {
            if (errorMessage)
            {
                *errorMessage = L"The RAW helper could not access the decoded bitmap pixels.";
            }
            return false;
        }

        const std::size_t pixelBytes = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U;
        bgraPixels->resize(pixelBytes);
        std::memcpy(bgraPixels->data(), dibSection.dsBm.bmBits, pixelBytes);
        return true;
    }

    bool ProbeNvJpegRuntime()
    {
#if defined(HYPERBROWSE_ENABLE_NVJPEG)
        return hyperbrowse::decode::NvJpegDecoder::IsRuntimeAvailable();
#else
        return false;
#endif
    }

    std::shared_ptr<const hyperbrowse::cache::CachedThumbnail> DecodeWicSource(IWICImagingFactory* factory,
                                                                                IWICBitmapDecoder* decoder,
                                                                                int targetWidth,
                                                                                int targetHeight,
                                                                                int sourceWidthOverride,
                                                                                int sourceHeightOverride,
                                                                                std::wstring* errorMessage)
    {
        ComPtr<IWICBitmapFrameDecode> frame;
        HRESULT result = decoder->GetFrame(0, &frame);
        if (FAILED(result))
        {
            wic::SetError(errorMessage, L"Failed to read the first image frame.", result);
            return {};
        }

        UINT sourceWidth = 0;
        UINT sourceHeight = 0;
        result = frame->GetSize(&sourceWidth, &sourceHeight);
        const bool invalidDimensions = sourceWidth == 0 || sourceHeight == 0;
        if (FAILED(result) || invalidDimensions)
        {
            wic::SetError(errorMessage,
                          SUCCEEDED(result) && invalidDimensions
                              ? L"The selected image does not report valid dimensions."
                              : L"Failed to read the image dimensions.",
                          SUCCEEDED(result) && invalidDimensions
                              ? HRESULT_FROM_WIN32(ERROR_INVALID_DATA)
                              : result);
            return {};
        }

        const WICBitmapTransformOptions transform = wic::OrientationToTransform(wic::ReadOrientation(frame.Get()));
        UINT orientedWidth = sourceWidth;
        UINT orientedHeight = sourceHeight;
        if (wic::TransformSwapsDimensions(transform))
        {
            std::swap(orientedWidth, orientedHeight);
        }

        UINT scaledWidth = orientedWidth;
        UINT scaledHeight = orientedHeight;
        if (targetWidth > 0 && targetHeight > 0)
        {
            wic::ComputeScaledSize(orientedWidth, orientedHeight, targetWidth, targetHeight, &scaledWidth, &scaledHeight);
        }
        const bool scalingRequired = scaledWidth != orientedWidth || scaledHeight != orientedHeight;

        ComPtr<IWICBitmapSource> source = frame;
        const bool swapsDimensions = wic::TransformSwapsDimensions(transform);
        if (transform != WICBitmapTransformRotate0)
        {
            if (swapsDimensions && (scaledWidth != orientedWidth || scaledHeight != orientedHeight))
            {
                ComPtr<IWICBitmapScaler> preRotationScaler;
                result = factory->CreateBitmapScaler(&preRotationScaler);
                if (FAILED(result))
                {
                    wic::SetError(errorMessage, L"Failed to scale the decoded image.", result);
                    return {};
                }

                result = preRotationScaler->Initialize(
                    frame.Get(),
                    scaledHeight,
                    scaledWidth,
                    WICBitmapInterpolationModeFant);
                if (FAILED(result))
            {
                    wic::SetError(errorMessage, L"Failed to scale the decoded image.", result);
                    return {};
                }

                source = preRotationScaler;
            }
            else if (swapsDimensions)
            {
                ComPtr<IWICBitmap> cachedFrame;
                result = factory->CreateBitmapFromSource(frame.Get(), WICBitmapCacheOnLoad, &cachedFrame);
                if (FAILED(result))
                {
                    wic::SetError(errorMessage, L"Failed to apply image orientation.", result);
                    return {};
                }

                source = cachedFrame;
            }

            ComPtr<IWICBitmapFlipRotator> rotator;
            result = factory->CreateBitmapFlipRotator(&rotator);
            if (FAILED(result))
            {
                wic::SetError(errorMessage, L"Failed to apply image orientation.", result);
                return {};
            }

            result = rotator->Initialize(source.Get(), transform);
            if (FAILED(result))
            {
                wic::SetError(errorMessage, L"Failed to apply image orientation.", result);
                return {};
            }

            source = rotator;
        }

        if (!swapsDimensions && (scaledWidth != orientedWidth || scaledHeight != orientedHeight))
        {
            ComPtr<IWICBitmapScaler> scaler;
            result = factory->CreateBitmapScaler(&scaler);
            if (FAILED(result))
            {
                wic::SetError(errorMessage, L"Failed to scale the decoded image.", result);
                return {};
            }

            result = scaler->Initialize(source.Get(), scaledWidth, scaledHeight, WICBitmapInterpolationModeFant);
            if (FAILED(result))
            {
                wic::SetError(errorMessage, L"Failed to scale the decoded image.", result);
                return {};
            }

            source = scaler;
        }

        ComPtr<IWICFormatConverter> converter;
        result = factory->CreateFormatConverter(&converter);
        if (FAILED(result))
        {
            wic::SetError(errorMessage, L"Failed to convert the decoded image into the viewer pixel format.", result);
            return {};
        }

        result = converter->Initialize(
            source.Get(),
            GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone,
            nullptr,
            0.0,
            WICBitmapPaletteTypeCustom);
        if (FAILED(result))
        {
            wic::SetError(errorMessage, L"Failed to convert the decoded image into the viewer pixel format.", result);
            return {};
        }

        void* bits = nullptr;
        HRESULT bitmapResult = E_FAIL;
        HBITMAP bitmap = wic::CreateBitmapBuffer(scaledWidth, scaledHeight, &bits, &bitmapResult);
        if (!bitmap || !bits)
        {
            if (bitmap)
            {
                DeleteObject(bitmap);
            }

            wic::SetError(errorMessage, L"Failed to allocate the destination bitmap.", bitmapResult);
            return {};
        }

        const UINT stride = scaledWidth * 4;
        const UINT bufferSize = stride * scaledHeight;
        hyperbrowse::util::Stopwatch scaleStopwatch;
        result = converter->CopyPixels(nullptr, stride, bufferSize, static_cast<BYTE*>(bits));
        if (FAILED(result))
        {
            DeleteObject(bitmap);
            wic::SetError(errorMessage, L"Failed to copy decoded pixels into the destination bitmap.", result);
            return {};
        }

        if (scalingRequired)
        {
            hyperbrowse::util::RecordTiming(L"thumbnail.scale", scaleStopwatch.ElapsedMilliseconds());
        }

        return std::make_shared<hyperbrowse::cache::CachedThumbnail>(bitmap,
                                                                      static_cast<int>(scaledWidth),
                                                                      static_cast<int>(scaledHeight),
                                                                      bufferSize,
                                                                      sourceWidthOverride > 0 ? sourceWidthOverride : static_cast<int>(orientedWidth),
                                                                      sourceHeightOverride > 0 ? sourceHeightOverride : static_cast<int>(orientedHeight),
                                                                      hyperbrowse::decode::color::ReadSourceColorInfo(frame.Get()));
    }

    std::shared_ptr<const hyperbrowse::cache::CachedThumbnail> DecodeWicMemoryJpeg(const unsigned char* data,
                                                                                     std::size_t dataSize,
                                                                                     int targetWidth,
                                                                                     int targetHeight,
                                                                                     int sourceWidthOverride,
                                                                                     int sourceHeightOverride,
                                                                                     std::wstring* errorMessage)
    {
        if (!data || dataSize == 0)
        {
            if (errorMessage)
            {
                *errorMessage = L"The RAW preview payload is empty.";
            }
            return {};
        }

        wic::ComInitializationScope comInitialization(
            COINIT_MULTITHREADED,
            errorMessage,
            L"Failed to initialize COM for image decode.");
        if (!comInitialization.Succeeded())
        {
            return {};
        }

        ComPtr<IWICImagingFactory> factory;
        if (!wic::InitializeWicFactory(&factory, errorMessage))
        {
            return {};
        }

        std::vector<BYTE> mutableBytes(data, data + dataSize);
        ComPtr<IWICStream> stream;
        HRESULT result = factory->CreateStream(&stream);
        if (FAILED(result))
        {
            wic::SetError(errorMessage, L"Failed to create the WIC memory stream for the RAW preview.", result);
            return {};
        }

        result = stream->InitializeFromMemory(mutableBytes.data(), static_cast<DWORD>(mutableBytes.size()));
        if (FAILED(result))
        {
            wic::SetError(errorMessage, L"Failed to initialize the WIC memory stream for the RAW preview.", result);
            return {};
        }

        ComPtr<IWICBitmapDecoder> decoder;
        result = factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
        if (FAILED(result))
        {
            wic::SetError(errorMessage, L"Failed to create a WIC decoder for the embedded RAW preview.", result);
            return {};
        }

        return DecodeWicSource(factory.Get(),
                               decoder.Get(),
                               targetWidth,
                               targetHeight,
                               sourceWidthOverride,
                               sourceHeightOverride,
                               errorMessage);
    }

    std::shared_ptr<const hyperbrowse::cache::CachedThumbnail> DecodeWicFile(const hyperbrowse::browser::BrowserItem& item,
                                                                              std::wstring* errorMessage)
    {
        wic::OptionalCodecDecodeObserver observation(item.fileType, hyperbrowse::services::WicCodecDecodeKind::FullImage);
        wic::ComInitializationScope comInitialization(
            COINIT_MULTITHREADED,
            errorMessage,
            L"Failed to initialize COM for image decode.");
        if (!comInitialization.Succeeded())
        {
            return {};
        }

        ComPtr<IWICImagingFactory> factory;
        if (!wic::InitializeWicFactory(&factory, errorMessage))
        {
            return {};
        }

        ComPtr<IWICBitmapDecoder> decoder;
        const HRESULT result = factory->CreateDecoderFromFilename(item.filePath.c_str(),
                                                                  nullptr,
                                                                  GENERIC_READ,
                                                                  WICDecodeMetadataCacheOnDemand,
                                                                  &decoder);
        if (FAILED(result))
        {
            wic::SetError(errorMessage, L"Failed to open the selected image for decode.", result);
            return {};
        }

        auto image = DecodeWicSource(factory.Get(), decoder.Get(), 0, 0, 0, 0, errorMessage);
        observation.Complete(decoder.Get(), image != nullptr);
        return image;
    }

    std::shared_ptr<const hyperbrowse::cache::CachedThumbnail> TryDecodeRawThumbnailWithWic(const hyperbrowse::cache::ThumbnailCacheKey& key,
                                                                                              std::wstring* errorMessage)
    {
        return hyperbrowse::decode::WicThumbnailDecoder{}.Decode(key, errorMessage);
    }

    std::shared_ptr<const hyperbrowse::cache::CachedThumbnail> TryDecodeRawFullImageWithWic(const hyperbrowse::browser::BrowserItem& item)
    {
        std::wstring ignoredError;
        return DecodeWicFile(item, &ignoredError);
    }

    bool ScaleBgra(std::span<const unsigned char> sourcePixels,
                   int sourceWidth,
                   int sourceHeight,
                   int destinationWidth,
                   int destinationHeight,
                   std::span<unsigned char> destinationPixels)
    {
        std::size_t sourceByteCount = 0;
        std::size_t destinationByteCount = 0;
        if (!ComputeBgraByteCount(sourceWidth, sourceHeight, &sourceByteCount)
            || !ComputeBgraByteCount(destinationWidth, destinationHeight, &destinationByteCount)
            || sourcePixels.size() < sourceByteCount
            || destinationPixels.size() < destinationByteCount)
        {
            return false;
        }

        for (int y = 0; y < destinationHeight; ++y)
        {
            const int sourceY = std::clamp((y * sourceHeight) / std::max(1, destinationHeight), 0, sourceHeight - 1);
            for (int x = 0; x < destinationWidth; ++x)
            {
                const int sourceX = std::clamp((x * sourceWidth) / std::max(1, destinationWidth), 0, sourceWidth - 1);
                const std::size_t sourceOffset = (static_cast<std::size_t>(sourceY) * static_cast<std::size_t>(sourceWidth) + static_cast<std::size_t>(sourceX)) * 4U;
                const std::size_t destinationOffset = (static_cast<std::size_t>(y) * static_cast<std::size_t>(destinationWidth) + static_cast<std::size_t>(x)) * 4U;
                destinationPixels[destinationOffset + 0] = sourcePixels[sourceOffset + 0];
                destinationPixels[destinationOffset + 1] = sourcePixels[sourceOffset + 1];
                destinationPixels[destinationOffset + 2] = sourcePixels[sourceOffset + 2];
                destinationPixels[destinationOffset + 3] = sourcePixels[sourceOffset + 3];
            }
        }

        return true;
    }

    std::shared_ptr<const hyperbrowse::cache::CachedThumbnail> BuildCachedThumbnailFromBgra(std::span<const unsigned char> bgraPixels,
                                                                                              int sourceBitmapWidth,
                                                                                              int sourceBitmapHeight,
                                                                                              int targetWidth,
                                                                                              int targetHeight,
                                                                                              int sourceWidthMetadata,
                                                                                              int sourceHeightMetadata,
                                                                                              std::wstring* errorMessage,
                                                                                              hyperbrowse::cache::SourceColorInfo sourceColor = {hyperbrowse::cache::SourceColorKind::Srgb, {}})
    {
        std::size_t sourceByteCount = 0;
        if (!ComputeBgraByteCount(sourceBitmapWidth, sourceBitmapHeight, &sourceByteCount)
            || bgraPixels.size() < sourceByteCount)
        {
            if (errorMessage)
            {
                *errorMessage = L"The decoded BGRA buffer was invalid or truncated.";
            }
            return {};
        }

        int destinationWidth = sourceBitmapWidth;
        int destinationHeight = sourceBitmapHeight;
        ScratchByteBufferPool::Lease scaledPixelsLease;
        std::span<const unsigned char> outputPixels = bgraPixels;
        if (targetWidth > 0 && targetHeight > 0)
        {
            UINT scaledWidth = 0;
            UINT scaledHeight = 0;
            wic::ComputeScaledSize(static_cast<UINT>(sourceBitmapWidth),
                                   static_cast<UINT>(sourceBitmapHeight),
                                   targetWidth,
                                   targetHeight,
                                   &scaledWidth,
                                   &scaledHeight);
            destinationWidth = static_cast<int>(scaledWidth);
            destinationHeight = static_cast<int>(scaledHeight);
            if (destinationWidth != sourceBitmapWidth || destinationHeight != sourceBitmapHeight)
            {
                std::size_t scaledByteCount = 0;
                if (!ComputeBgraByteCount(destinationWidth, destinationHeight, &scaledByteCount))
                {
                    if (errorMessage)
                    {
                        *errorMessage = L"The requested thumbnail size overflowed the BGRA scratch buffer.";
                    }
                    return {};
                }

                scaledPixelsLease = RawScratchByteBufferPool().Acquire(scaledByteCount);
                if (!ScaleBgra(bgraPixels,
                               sourceBitmapWidth,
                               sourceBitmapHeight,
                               destinationWidth,
                               destinationHeight,
                               scaledPixelsLease.span()))
                {
                    if (errorMessage)
                    {
                        *errorMessage = L"Failed to scale the BGRA thumbnail buffer.";
                    }
                    return {};
                }

                outputPixels = scaledPixelsLease.view();
            }
        }

        void* bits = nullptr;
        HRESULT bitmapResult = E_FAIL;
        HBITMAP bitmap = wic::CreateBitmapBuffer(static_cast<UINT>(destinationWidth),
                              static_cast<UINT>(destinationHeight),
                              &bits,
                              &bitmapResult);
        if (!bitmap || !bits)
        {
            if (bitmap)
            {
                DeleteObject(bitmap);
            }
            if (errorMessage)
            {
                wic::SetError(errorMessage,
                              L"Failed to allocate the destination bitmap for the RAW decode result.",
                              bitmapResult);
            }
            return {};
        }

        const std::size_t byteCount = outputPixels.size();
        std::memcpy(bits, outputPixels.data(), byteCount);
        return std::make_shared<hyperbrowse::cache::CachedThumbnail>(bitmap,
                                                                      destinationWidth,
                                                                      destinationHeight,
                                                                      byteCount,
                                                                      sourceWidthMetadata > 0 ? sourceWidthMetadata : sourceBitmapWidth,
                                                                      sourceHeightMetadata > 0 ? sourceHeightMetadata : sourceBitmapHeight,
                                                                      std::move(sourceColor));
    }

#if defined(HYPERBROWSE_ENABLE_LIBRAW)
    bool RunLibRawHelperProcess(const hyperbrowse::decode::LibRawHelperInvocation& invocation,
                                DWORD timeoutMs,
                                std::wstring* errorMessage,
                                std::stop_token stop = {})
    {
        const std::wstring helperPath = RawHelperExecutablePath();
        if (helperPath.empty() || !fs::exists(fs::path(helperPath)))
        {
            if (errorMessage)
            {
                *errorMessage = L"The RAW helper executable is not available beside the current application binary.";
            }
            return false;
        }

        std::wstring commandLine = QuoteCommandLineArgument(helperPath);
        commandLine.append(L" --mode ");
        using Mode = hyperbrowse::decode::LibRawHelperMode;
        switch (invocation.mode)
        {
        case Mode::Thumbnail: commandLine.append(L"thumbnail"); break;
        case Mode::FullImage: commandLine.append(L"full"); break;
        case Mode::LinearRgb16: commandLine.append(L"linear-rgb16"); break;
        }
        commandLine.append(L" --input ");
        commandLine.append(QuoteCommandLineArgument(invocation.filePath));
        commandLine.append(L" --output ");
        commandLine.append(QuoteCommandLineArgument(invocation.outputFilePath));
        if (invocation.mode == hyperbrowse::decode::LibRawHelperMode::Thumbnail)
        {
            commandLine.append(L" --width ");
            commandLine.append(std::to_wstring(invocation.targetWidth));
            commandLine.append(L" --height ");
            commandLine.append(std::to_wstring(invocation.targetHeight));
        }

        std::vector<wchar_t> mutableCommandLine(commandLine.begin(), commandLine.end());
        mutableCommandLine.push_back(L'\0');

        STARTUPINFOW startupInfo{};
        startupInfo.cb = sizeof(startupInfo);
        PROCESS_INFORMATION processInfo{};
        const std::wstring workingDirectory = fs::path(helperPath).parent_path().wstring();
        const BOOL created = CreateProcessW(helperPath.c_str(),
                                            mutableCommandLine.data(),
                                            nullptr,
                                            nullptr,
                                            FALSE,
                                            CREATE_NO_WINDOW,
                                            nullptr,
                                            workingDirectory.c_str(),
                                            &startupInfo,
                                            &processInfo);
        if (!created)
        {
            if (errorMessage)
            {
                *errorMessage = L"Failed to launch the RAW helper process.";
            }
            return false;
        }

        const auto started = GetTickCount64();
        DWORD waitResult{};
        do
        {
            waitResult = WaitForSingleObject(processInfo.hProcess,
                                             stop.stop_possible() ? (std::min)(timeoutMs, 50UL) : timeoutMs);
        } while (waitResult == WAIT_TIMEOUT && !stop.stop_requested() && GetTickCount64() - started < timeoutMs);
        if (waitResult == WAIT_TIMEOUT)
        {
            TerminateProcess(processInfo.hProcess, WAIT_TIMEOUT);
            WaitForSingleObject(processInfo.hProcess, 1000);
            CloseHandle(processInfo.hThread);
            CloseHandle(processInfo.hProcess);

            if (errorMessage)
            {
                *errorMessage = stop.stop_requested() ? L"The RAW helper request was cancelled."
                                                       : L"The RAW helper timed out and was terminated.";
            }
            return false;
        }

        DWORD exitCode = 0;
        GetExitCodeProcess(processInfo.hProcess, &exitCode);
        CloseHandle(processInfo.hThread);
        CloseHandle(processInfo.hProcess);

        if (waitResult != WAIT_OBJECT_0)
        {
            if (errorMessage)
            {
                *errorMessage = L"The RAW helper did not finish normally.";
            }
            return false;
        }

        if (exitCode != 0)
        {
            if (errorMessage)
            {
                *errorMessage = L"The RAW helper failed with exit code " + std::to_wstring(exitCode) + L".";
            }
            return false;
        }

        return true;
    }

    bool InvokeLibRawHelper(const hyperbrowse::decode::LibRawHelperInvocation& invocation,
                            DWORD timeoutMs,
                            hyperbrowse::decode::RawHelperDecodedPixels* payload,
                            std::wstring* errorMessage)
    {
        return RunLibRawHelperProcess(invocation, timeoutMs, errorMessage)
            && hyperbrowse::decode::ReadRawHelperPayload(invocation.outputFilePath, payload, errorMessage);
    }

    void ConfigureRawPostprocess(LibRaw& processor, bool halfSize)
    {
        processor.imgdata.params.output_bps = 8;
        processor.imgdata.params.output_color = 1;
        processor.imgdata.params.use_camera_wb = 1;
        processor.imgdata.params.half_size = halfSize ? 1 : 0;
    }

    int RawImageWidth(LibRaw& processor)
    {
        const auto& sizes = processor.imgdata.sizes;
        if (sizes.iwidth > 0)
        {
            return sizes.iwidth;
        }
        if (sizes.width > 0)
        {
            return sizes.width;
        }
        return sizes.raw_width;
    }

    int RawImageHeight(LibRaw& processor)
    {
        const auto& sizes = processor.imgdata.sizes;
        if (sizes.iheight > 0)
        {
            return sizes.iheight;
        }
        if (sizes.height > 0)
        {
            return sizes.height;
        }
        return sizes.raw_height;
    }

    int OpenRawFile(LibRaw& processor, const std::wstring& filePath)
    {
#if defined(_WIN32) && defined(LIBRAW_WIN32_UNICODEPATHS)
        return processor.open_file(filePath.c_str());
#else
        return processor.open_file(std::string(filePath.begin(), filePath.end()).c_str());
#endif
    }

    bool IsQualifiedAdobeD500Dng(LibRaw& processor)
    {
        const auto& data = processor.imgdata;
        const auto& sizes = data.sizes;
        const auto& crop = sizes.raw_inset_crops[0];
        const auto& levels = data.color.dng_levels;
        constexpr unsigned kDngVersion17 = 0x01070000;
        constexpr unsigned kD500BayerPattern = 0xb4b4b4b4;
        constexpr unsigned kNikonLosslessCompression = 3;
        if (data.idata.maker_index != LIBRAW_CAMERAMAKER_Nikon || std::string_view(data.idata.normalized_model) != "D500"
            || std::string_view(data.idata.software) != "Adobe DNG Converter 17.1 (Windows)"
            || data.idata.dng_version != kDngVersion17 || data.idata.raw_count != 1
            || data.idata.filters != kD500BayerPattern || data.idata.colors != 3 || data.color.raw_bps != 16
            || data.makernotes.nikon.NEFCompression != kNikonLosslessCompression || levels.dng_whitelevel[0] != 15520
            || sizes.raw_width != 5600 || sizes.raw_height != 3728
            || sizes.left_margin != 0 || sizes.top_margin != 0 || sizes.width != 5600 || sizes.height != 3728
            || crop.cleft != 16 || crop.ctop != 8 || crop.cwidth != 5568 || crop.cheight != 3712)
        {
            return false;
        }
        if (std::ranges::any_of(levels.rawopcodes, [](const auto& opcode) { return opcode.len != 0; }))
        {
            return false;
        }
        libraw_decoder_info_t decoder{};
        return processor.get_decoder_info(&decoder) == LIBRAW_SUCCESS && decoder.decoder_name
            && std::string_view(decoder.decoder_name) == "lossless_dng_load_raw()";
    }

    std::shared_ptr<const hyperbrowse::cache::CachedThumbnail> BuildCachedThumbnailFromProcessedImage(const libraw_processed_image_t* image,
                                                                                                        int targetWidth,
                                                                                                        int targetHeight,
                                                                                                        int sourceWidthMetadata,
                                                                                                        int sourceHeightMetadata,
                                                                                                        std::wstring* errorMessage)
    {
        if (!image)
        {
            if (errorMessage)
            {
                *errorMessage = L"LibRaw did not return an image buffer.";
            }
            return {};
        }

        if (image->type != LIBRAW_IMAGE_BITMAP)
        {
            if (errorMessage)
            {
                *errorMessage = L"LibRaw returned an unsupported bitmap layout.";
            }
            return {};
        }

        const int width = static_cast<int>(image->width);
        const int height = static_cast<int>(image->height);
        const int colors = static_cast<int>(image->colors);
        const int bits = static_cast<int>(image->bits);
        if (width <= 0 || height <= 0 || colors <= 0)
        {
            if (errorMessage)
            {
                *errorMessage = L"LibRaw returned invalid image dimensions.";
            }
            return {};
        }

        const std::size_t bytesPerSample = bits > 8 ? 2U : 1U;
        const std::size_t expectedSize = static_cast<std::size_t>(width) * static_cast<std::size_t>(height)
            * static_cast<std::size_t>(colors) * bytesPerSample;
        if (image->data_size < expectedSize)
        {
            if (errorMessage)
            {
                *errorMessage = L"LibRaw returned a truncated image buffer.";
            }
            return {};
        }

        std::size_t bgraByteCount = 0;
        if (!ComputeBgraByteCount(width, height, &bgraByteCount))
        {
            if (errorMessage)
            {
                *errorMessage = L"LibRaw returned image dimensions that overflow the BGRA scratch buffer.";
            }
            return {};
        }

        ScratchByteBufferPool::Lease bgraPixels = RawScratchByteBufferPool().Acquire(bgraByteCount);
        std::span<unsigned char> bgraSpan = bgraPixels.span();
        if (bits > 8)
        {
            const auto* samples = reinterpret_cast<const std::uint16_t*>(image->data);
            for (int pixelIndex = 0; pixelIndex < width * height; ++pixelIndex)
            {
                const std::size_t sampleOffset = static_cast<std::size_t>(pixelIndex) * static_cast<std::size_t>(colors);
                const std::size_t pixelOffset = static_cast<std::size_t>(pixelIndex) * 4U;
                const unsigned char red = static_cast<unsigned char>(samples[sampleOffset + 0] >> 8);
                const unsigned char green = static_cast<unsigned char>((colors > 1 ? samples[sampleOffset + 1] : samples[sampleOffset + 0]) >> 8);
                const unsigned char blue = static_cast<unsigned char>((colors > 2 ? samples[sampleOffset + 2] : samples[sampleOffset + 0]) >> 8);
                bgraSpan[pixelOffset + 0] = blue;
                bgraSpan[pixelOffset + 1] = green;
                bgraSpan[pixelOffset + 2] = red;
                bgraSpan[pixelOffset + 3] = 255U;
            }
        }
        else
        {
            const auto* samples = image->data;
            for (int pixelIndex = 0; pixelIndex < width * height; ++pixelIndex)
            {
                const std::size_t sampleOffset = static_cast<std::size_t>(pixelIndex) * static_cast<std::size_t>(colors);
                const std::size_t pixelOffset = static_cast<std::size_t>(pixelIndex) * 4U;
                const unsigned char red = samples[sampleOffset + 0];
                const unsigned char green = colors > 1 ? samples[sampleOffset + 1] : samples[sampleOffset + 0];
                const unsigned char blue = colors > 2 ? samples[sampleOffset + 2] : samples[sampleOffset + 0];
                bgraSpan[pixelOffset + 0] = blue;
                bgraSpan[pixelOffset + 1] = green;
                bgraSpan[pixelOffset + 2] = red;
                bgraSpan[pixelOffset + 3] = 255U;
            }
        }

        return BuildCachedThumbnailFromBgra(bgraPixels.view(),
                                            width,
                                            height,
                                            targetWidth,
                                            targetHeight,
                                            sourceWidthMetadata,
                                            sourceHeightMetadata,
                                            errorMessage);
    }

    std::shared_ptr<const hyperbrowse::cache::CachedThumbnail> DecodeRawThumbnail(const hyperbrowse::cache::ThumbnailCacheKey& key,
                                                                                   std::wstring* errorMessage,
                                                                                   hyperbrowse::decode::ThumbnailDecodeFailureKind* failureKind)
    {
        hyperbrowse::util::Stopwatch decodeStopwatch;
        if (failureKind)
        {
            *failureKind = hyperbrowse::decode::ThumbnailDecodeFailureKind::None;
        }

        LibRaw processor;
        int result = OpenRawFile(processor, key.filePath);
        if (result != LIBRAW_SUCCESS)
        {
            if (errorMessage)
            {
                *errorMessage = L"Failed to open the RAW image: " + WideErrorString(libraw_strerror(result));
            }
            if (failureKind)
            {
                *failureKind = hyperbrowse::decode::ThumbnailDecodeFailureKind::DecodeFailed;
            }
            return {};
        }

        result = processor.adjust_sizes_info_only();
        if (result != LIBRAW_SUCCESS)
        {
            if (errorMessage)
            {
                *errorMessage = L"Failed to inspect the RAW metadata: " + WideErrorString(libraw_strerror(result));
            }
            if (failureKind)
            {
                *failureKind = hyperbrowse::decode::ThumbnailDecodeFailureKind::DecodeFailed;
            }
            return {};
        }

        const int sourceWidth = RawImageWidth(processor);
        const int sourceHeight = RawImageHeight(processor);

        result = processor.unpack_thumb();
        if (result == LIBRAW_SUCCESS)
        {
            int thumbnailResult = LIBRAW_SUCCESS;
            libraw_processed_image_t* thumbnail = processor.dcraw_make_mem_thumb(&thumbnailResult);
            if (thumbnail)
            {
                std::shared_ptr<const hyperbrowse::cache::CachedThumbnail> decodedThumbnail;
                if (thumbnail->type == LIBRAW_IMAGE_JPEG)
                {
                    decodedThumbnail = DecodeWicMemoryJpeg(thumbnail->data,
                                                           thumbnail->data_size,
                                                           key.targetWidth,
                                                           key.targetHeight,
                                                           sourceWidth,
                                                           sourceHeight,
                                                           errorMessage);
                }
                else if (thumbnail->type == LIBRAW_IMAGE_BITMAP)
                {
                    decodedThumbnail = BuildCachedThumbnailFromProcessedImage(thumbnail,
                                                                             key.targetWidth,
                                                                             key.targetHeight,
                                                                             sourceWidth,
                                                                             sourceHeight,
                                                                             errorMessage);
                }
                LibRaw::dcraw_clear_mem(thumbnail);
                if (decodedThumbnail)
                {
                    hyperbrowse::util::RecordTiming(L"thumbnail.decode.raw.embedded_preview", decodeStopwatch.ElapsedMilliseconds());
                    return decodedThumbnail;
                }
            }
        }

        processor.recycle();
        result = OpenRawFile(processor, key.filePath);
        if (result != LIBRAW_SUCCESS)
        {
            if (errorMessage)
            {
                *errorMessage = L"Failed to reopen the RAW image for thumbnail fallback: " + WideErrorString(libraw_strerror(result));
            }
            if (failureKind)
            {
                *failureKind = hyperbrowse::decode::ThumbnailDecodeFailureKind::DecodeFailed;
            }
            return {};
        }

        ConfigureRawPostprocess(processor, true);
        result = processor.unpack();
        if (result != LIBRAW_SUCCESS)
        {
            if (errorMessage)
            {
                *errorMessage = L"Failed to unpack the RAW thumbnail fallback: " + WideErrorString(libraw_strerror(result));
            }
            if (failureKind)
            {
                *failureKind = hyperbrowse::decode::ThumbnailDecodeFailureKind::DecodeFailed;
            }
            return {};
        }

        result = processor.dcraw_process();
        if (result != LIBRAW_SUCCESS)
        {
            if (errorMessage)
            {
                *errorMessage = L"Failed to process the RAW thumbnail fallback: " + WideErrorString(libraw_strerror(result));
            }
            if (failureKind)
            {
                *failureKind = hyperbrowse::decode::ThumbnailDecodeFailureKind::DecodeFailed;
            }
            return {};
        }

        int imageResult = LIBRAW_SUCCESS;
        libraw_processed_image_t* image = processor.dcraw_make_mem_image(&imageResult);
        auto decodedImage = BuildCachedThumbnailFromProcessedImage(image,
                                                                   key.targetWidth,
                                                                   key.targetHeight,
                                                                   sourceWidth,
                                                                   sourceHeight,
                                                                   errorMessage);
        if (image)
        {
            LibRaw::dcraw_clear_mem(image);
        }
        if (!decodedImage && failureKind)
        {
            *failureKind = hyperbrowse::decode::ThumbnailDecodeFailureKind::DecodeFailed;
        }
        hyperbrowse::util::RecordTiming(L"thumbnail.decode.raw.fallback_full", decodeStopwatch.ElapsedMilliseconds());
        return decodedImage;
    }

    std::shared_ptr<const hyperbrowse::cache::CachedThumbnail> DecodeRawFullImage(const hyperbrowse::browser::BrowserItem& item,
                                                                                   std::wstring* errorMessage)
    {
        LibRaw processor;
        int result = OpenRawFile(processor, item.filePath);
        if (result != LIBRAW_SUCCESS)
        {
            if (errorMessage)
            {
                *errorMessage = L"RAW decode failed while opening the file: " + WideErrorString(libraw_strerror(result));
            }
            return {};
        }

        result = processor.adjust_sizes_info_only();
        if (result != LIBRAW_SUCCESS)
        {
            if (errorMessage)
            {
                *errorMessage = L"RAW metadata extraction failed: " + WideErrorString(libraw_strerror(result));
            }
            return {};
        }

        const int sourceWidth = RawImageWidth(processor);
        const int sourceHeight = RawImageHeight(processor);
        processor.recycle();

        result = OpenRawFile(processor, item.filePath);
        if (result != LIBRAW_SUCCESS)
        {
            if (errorMessage)
            {
                *errorMessage = L"RAW decode failed while reopening the file: " + WideErrorString(libraw_strerror(result));
            }
            return {};
        }

        ConfigureRawPostprocess(processor, false);

        result = processor.unpack();
        if (result != LIBRAW_SUCCESS)
        {
            if (errorMessage)
            {
                *errorMessage = L"RAW decode failed while unpacking the file: " + WideErrorString(libraw_strerror(result));
            }
            return {};
        }

        result = processor.dcraw_process();
        if (result != LIBRAW_SUCCESS)
        {
            if (errorMessage)
            {
                *errorMessage = L"RAW decode failed during image processing: " + WideErrorString(libraw_strerror(result));
            }
            return {};
        }

        int imageResult = LIBRAW_SUCCESS;
        libraw_processed_image_t* image = processor.dcraw_make_mem_image(&imageResult);
        auto decodedImage = BuildCachedThumbnailFromProcessedImage(image,
                                                                   0,
                                                                   0,
                                                                   sourceWidth,
                                                                   sourceHeight,
                                                                   errorMessage);
        if (image)
        {
            LibRaw::dcraw_clear_mem(image);
        }
        return decodedImage;
    }

    std::shared_ptr<const hyperbrowse::cache::CachedThumbnail> DecodeRawThumbnailWithHelper(const hyperbrowse::cache::ThumbnailCacheKey& key,
                                                                                             std::wstring* errorMessage,
                                                                                             hyperbrowse::decode::ThumbnailDecodeFailureKind* failureKind)
    {
        if (failureKind)
        {
            *failureKind = hyperbrowse::decode::ThumbnailDecodeFailureKind::None;
        }

        std::wstring outputPath = CreateTemporaryOutputPath(errorMessage);
        if (outputPath.empty())
        {
            if (failureKind)
            {
                *failureKind = hyperbrowse::decode::ClassifyThumbnailDecodeFailure(errorMessage ? *errorMessage : std::wstring_view{});
            }
            return {};
        }

        hyperbrowse::decode::RawHelperDecodedPixels payload;
        const hyperbrowse::decode::LibRawHelperInvocation invocation{
            hyperbrowse::decode::LibRawHelperMode::Thumbnail,
            key.filePath,
            outputPath,
            key.targetWidth,
            key.targetHeight,
        };

        const bool success = InvokeLibRawHelper(invocation, kRawHelperThumbnailTimeoutMs, &payload, errorMessage);
        DeleteFileW(outputPath.c_str());
        if (!success)
        {
            if (failureKind)
            {
                *failureKind = hyperbrowse::decode::ClassifyThumbnailDecodeFailure(errorMessage ? *errorMessage : std::wstring_view{});
            }
            hyperbrowse::util::IncrementCounter(L"thumbnail.decode.raw.helper.failures");
            return {};
        }

        hyperbrowse::util::IncrementCounter(L"thumbnail.decode.raw.helper.successes");
        return BuildCachedThumbnailFromBgra(std::span<const unsigned char>(payload.bgraPixels.data(), payload.bgraPixels.size()),
                                            payload.bitmapWidth,
                                            payload.bitmapHeight,
                                            0,
                                            0,
                                            payload.sourceWidth,
                                            payload.sourceHeight,
                                            errorMessage,
                                            std::move(payload.sourceColor));
    }

    std::shared_ptr<const hyperbrowse::cache::CachedThumbnail> DecodeRawFullImageWithHelper(const hyperbrowse::browser::BrowserItem& item,
                                                                                             std::wstring* errorMessage)
    {
        std::wstring outputPath = CreateTemporaryOutputPath(errorMessage);
        if (outputPath.empty())
        {
            return {};
        }

        hyperbrowse::decode::RawHelperDecodedPixels payload;
        const hyperbrowse::decode::LibRawHelperInvocation invocation{
            hyperbrowse::decode::LibRawHelperMode::FullImage,
            item.filePath,
            outputPath,
            0,
            0,
        };

        const bool success = InvokeLibRawHelper(invocation, kRawHelperFullImageTimeoutMs, &payload, errorMessage);
        DeleteFileW(outputPath.c_str());
        if (!success)
        {
            hyperbrowse::util::IncrementCounter(L"viewer.decode.raw.helper.failures");
            return {};
        }

        hyperbrowse::util::IncrementCounter(L"viewer.decode.raw.helper.successes");
        return BuildCachedThumbnailFromBgra(std::span<const unsigned char>(payload.bgraPixels.data(), payload.bgraPixels.size()),
                                            payload.bitmapWidth,
                                            payload.bitmapHeight,
                                            0,
                                            0,
                                            payload.sourceWidth,
                                            payload.sourceHeight,
                                            errorMessage,
                                            std::move(payload.sourceColor));
    }
#endif
}

namespace hyperbrowse::decode
{
#if defined(HYPERBROWSE_ENABLE_LIBRAW)
    static std::optional<LinearRawImage> DecodeLinearRawInProcess(const browser::BrowserItem& item, std::wstring& errorMessage,
                                                                std::stop_token stop);
#endif

    void SetNvJpegAccelerationEnabled(bool enabled)
    {
        g_nvJpegEnabled.store(enabled && IsNvJpegBuildEnabled(), std::memory_order_release);
    }

    bool IsLibRawBuildEnabled()
    {
#if defined(HYPERBROWSE_ENABLE_LIBRAW)
        return true;
#else
        return false;
#endif
    }

    void SetLibRawOutOfProcessEnabled(bool enabled)
    {
        enabled = enabled && IsLibRawBuildEnabled();
        if (g_libRawOutOfProcessEnabled.exchange(enabled, std::memory_order_acq_rel) != enabled)
            g_libRawHelperPreferenceGeneration.fetch_add(1, std::memory_order_acq_rel);
    }

    bool IsLibRawOutOfProcessEnabled()
    {
        return IsLibRawBuildEnabled() && g_libRawOutOfProcessEnabled.load(std::memory_order_acquire);
    }

    std::uint64_t LibRawHelperPreferenceGeneration()
    {
        return g_libRawHelperPreferenceGeneration.load(std::memory_order_acquire);
    }

    std::wstring DescribeRawDecodingState()
    {
        if (!IsLibRawBuildEnabled())
        {
            return L"WIC only (LibRaw build disabled)";
        }

        if (!IsLibRawOutOfProcessEnabled())
        {
            return L"WIC first, in-process LibRaw fallback";
        }

        if (!IsLibRawHelperExecutableAvailable())
        {
            return L"WIC first, in-process LibRaw fallback (helper unavailable)";
        }

        return L"WIC first, out-of-process LibRaw fallback";
    }

    bool IsNvJpegAccelerationEnabled()
    {
        return g_nvJpegEnabled.load(std::memory_order_acquire);
    }

    bool IsNvJpegBuildEnabled()
    {
#if defined(HYPERBROWSE_ENABLE_NVJPEG)
        return true;
#else
        return false;
#endif
    }

    bool IsNvJpegRuntimeAvailable()
    {
        return IsNvJpegBuildEnabled() && ProbeNvJpegRuntime();
    }

#if defined(HYPERBROWSE_ENABLE_LIBRAW)
    bool RunLibRawHelperInvocation(const LibRawHelperInvocation& invocation,
                                   std::wstring* errorMessage)
    {
        if (invocation.filePath.empty() || invocation.outputFilePath.empty())
        {
            if (errorMessage)
            {
                *errorMessage = L"The RAW helper invocation is missing the input or output path.";
            }

            return false;
        }

        if (invocation.mode == LibRawHelperMode::LinearRgb16)
        {
            browser::BrowserItem item;
            item.filePath = invocation.filePath;
            item.fileType = FileTypeFromPath(item.filePath);
            std::wstring error;
            auto image = DecodeLinearRawInProcess(item, error, {});
            if (image) return WriteLinearRawHelperPayload(invocation.outputFilePath, *image, errorMessage);
            if (errorMessage) *errorMessage = std::move(error);
            return false;
        }

        std::shared_ptr<const cache::CachedThumbnail> decodedImage;
        if (invocation.mode == LibRawHelperMode::Thumbnail)
        {
            cache::ThumbnailCacheKey cacheKey;
            cacheKey.filePath = invocation.filePath;
            cacheKey.targetWidth = invocation.targetWidth;
            cacheKey.targetHeight = invocation.targetHeight;
            decodedImage = DecodeRawThumbnail(cacheKey, errorMessage, nullptr);
        }
        else
        {
            browser::BrowserItem item;
            item.filePath = invocation.filePath;
            item.fileType = fs::path(invocation.filePath).extension().wstring();
            decodedImage = DecodeRawFullImage(item, errorMessage);
        }

        if (!decodedImage)
        {
            return false;
        }

        RawHelperDecodedPixels payload;
        payload.bitmapWidth = decodedImage->Width();
        payload.bitmapHeight = decodedImage->Height();
        payload.sourceWidth = decodedImage->SourceWidth();
        payload.sourceHeight = decodedImage->SourceHeight();
        payload.sourceColor = decodedImage->SourceColor();
        if (!ExtractBgraPixelsFromBitmap(decodedImage->Bitmap(),
                                         decodedImage->Width(),
                                         decodedImage->Height(),
                                         &payload.bgraPixels,
                                         errorMessage))
        {
            return false;
        }

        return WriteRawHelperPayload(invocation.outputFilePath, payload, errorMessage);
    }
#endif

    std::wstring DescribeJpegAccelerationState()
    {
        if (!IsNvJpegBuildEnabled())
        {
            return L"WIC (nvJPEG build disabled)";
        }

        if (!IsNvJpegAccelerationEnabled())
        {
            return L"WIC (nvJPEG disabled)";
        }

        if (!IsNvJpegRuntimeAvailable())
        {
            return L"WIC (nvJPEG runtime unavailable)";
        }

        return L"nvJPEG active for JPEG thumbnails";
    }

    std::span<const SupportedFileType> SupportedFileTypes()
    {
        return kSupportedFileTypes;
    }

    bool IsWicFileType(std::wstring_view fileType)
    {
        const std::wstring normalized = NormalizeFileType(fileType);
        for (const SupportedFileType& supportedFileType : kSupportedFileTypes)
        {
            if (!supportedFileType.raw && normalized == supportedFileType.extension)
            {
                return true;
            }
        }
        return false;
    }

    bool IsRawFileType(std::wstring_view fileType)
    {
        const std::wstring normalized = NormalizeFileType(fileType);
        for (const SupportedFileType& supportedFileType : kSupportedFileTypes)
        {
            if (supportedFileType.raw && normalized == supportedFileType.extension)
            {
                return true;
            }
        }
        return false;
    }

    bool CanDecodeThumbnail(const browser::BrowserItem& item)
    {
        return IsWicFileType(item.fileType) || IsRawFileType(item.fileType);
    }

    bool CanDecodeFullImage(const browser::BrowserItem& item)
    {
        return IsWicFileType(item.fileType) || IsRawFileType(item.fileType);
    }

    ThumbnailDecodeFailureKind ClassifyThumbnailDecodeFailure(std::wstring_view errorMessage)
    {
        return ClassifyThumbnailFailureKindFromMessage(errorMessage);
    }

    std::shared_ptr<const cache::CachedThumbnail> DecodeThumbnailCpuOnly(const cache::ThumbnailCacheKey& key,
                                                                         std::wstring* errorMessage,
                                                                         ThumbnailDecodeFailureKind* failureKind)
    {
        hyperbrowse::util::Stopwatch stopwatch;
        if (failureKind)
        {
            *failureKind = ThumbnailDecodeFailureKind::None;
        }

        const std::wstring fileType = FileTypeFromPath(key.filePath);
        if (IsWicFileType(fileType))
        {
            auto thumbnail = WicThumbnailDecoder{}.Decode(key, errorMessage);
            const double elapsedMs = stopwatch.ElapsedMilliseconds();
            hyperbrowse::util::RecordTiming(L"thumbnail.decode.wic", elapsedMs);
            if (fileType == L"jpg" || fileType == L"jpeg")
            {
                hyperbrowse::util::RecordTiming(L"thumbnail.decode.jpeg.cpu", elapsedMs);
            }
            if (!thumbnail && failureKind)
            {
                *failureKind = ThumbnailDecodeFailureKind::DecodeFailed;
            }
            return thumbnail;
        }

        if (IsRawFileType(fileType))
        {
            std::error_code fileError;
            if (!fs::is_regular_file(fs::path(key.filePath), fileError) || fileError)
            {
                if (errorMessage)
                {
                    *errorMessage = L"The RAW image file is not available.";
                }
                if (failureKind)
                {
                    *failureKind = ThumbnailDecodeFailureKind::DecodeFailed;
                }
                return {};
            }

            std::wstring wicError;
            if (auto thumbnail = TryDecodeRawThumbnailWithWic(key, &wicError))
            {
                hyperbrowse::util::RecordTiming(L"thumbnail.decode.raw.wic", stopwatch.ElapsedMilliseconds());
                return thumbnail;
            }

#if defined(HYPERBROWSE_ENABLE_LIBRAW)
            ThumbnailDecodeFailureKind rawFailureKind = ThumbnailDecodeFailureKind::None;
            auto thumbnail = IsLibRawOutOfProcessEnabled() && IsLibRawHelperExecutableAvailable()
                ? DecodeRawThumbnailWithHelper(key, errorMessage, &rawFailureKind)
                : DecodeRawThumbnail(key, errorMessage, &rawFailureKind);
            if (!thumbnail && errorMessage && errorMessage->empty())
            {
                *errorMessage = std::move(wicError);
            }
            hyperbrowse::util::RecordTiming(L"thumbnail.decode.raw", stopwatch.ElapsedMilliseconds());
            if (!thumbnail && failureKind)
            {
                *failureKind = rawFailureKind == ThumbnailDecodeFailureKind::None
                    ? ThumbnailDecodeFailureKind::DecodeFailed
                    : rawFailureKind;
            }
            return thumbnail;
#else
            if (errorMessage)
            {
                *errorMessage = L"This build does not include LibRaw support for the configured RAW thumbnail formats.";
            }
            if (failureKind)
            {
                *failureKind = ThumbnailDecodeFailureKind::DecodeFailed;
            }
            return {};
#endif
        }

        if (errorMessage)
        {
            *errorMessage = L"The selected file type is not supported for thumbnail decode.";
        }
        if (failureKind)
        {
            *failureKind = ThumbnailDecodeFailureKind::DecodeFailed;
        }
        return {};
    }

    std::shared_ptr<const cache::CachedThumbnail> DecodeThumbnail(const cache::ThumbnailCacheKey& key,
                                                                  std::wstring* errorMessage,
                                                                  ThumbnailDecodeFailureKind* failureKind)
    {
        hyperbrowse::util::Stopwatch stopwatch;
        if (failureKind)
        {
            *failureKind = ThumbnailDecodeFailureKind::None;
        }

        const std::wstring fileType = FileTypeFromPath(key.filePath);
        const bool isJpeg = fileType == L"jpg" || fileType == L"jpeg";
        if (isJpeg && IsNvJpegAccelerationEnabled() && IsNvJpegRuntimeAvailable())
        {
            std::wstring nvJpegError;
            auto thumbnail = NvJpegDecoder{}.Decode(key, &nvJpegError);
            if (thumbnail)
            {
                hyperbrowse::util::RecordTiming(L"thumbnail.decode.nvjpeg", stopwatch.ElapsedMilliseconds());
                return thumbnail;
            }

            if (errorMessage)
            {
                *errorMessage = std::move(nvJpegError);
            }
        }

        return DecodeThumbnailCpuOnly(key, errorMessage, failureKind);
    }

    std::vector<std::shared_ptr<const cache::CachedThumbnail>> DecodeThumbnailBatch(
        const std::vector<cache::ThumbnailCacheKey>& keys,
        std::vector<std::wstring>* errorMessages,
        std::vector<ThumbnailDecodeFailureKind>* failureKinds)
    {
        std::vector<std::shared_ptr<const cache::CachedThumbnail>> thumbnails(keys.size());
        if (errorMessages)
        {
            errorMessages->assign(keys.size(), std::wstring{});
        }
        if (failureKinds)
        {
            failureKinds->assign(keys.size(), ThumbnailDecodeFailureKind::None);
        }

        if (keys.empty())
        {
            return thumbnails;
        }

        bool canUseNvJpegBatch = keys.size() > 1
            && IsNvJpegAccelerationEnabled()
            && IsNvJpegRuntimeAvailable();
        if (canUseNvJpegBatch)
        {
            for (const cache::ThumbnailCacheKey& key : keys)
            {
                const std::wstring fileType = FileTypeFromPath(key.filePath);
                if (fileType != L"jpg" && fileType != L"jpeg")
                {
                    canUseNvJpegBatch = false;
                    break;
                }
            }
        }

        if (canUseNvJpegBatch)
        {
            hyperbrowse::util::Stopwatch stopwatch;
            std::vector<std::wstring> nvJpegErrors;
            thumbnails = NvJpegDecoder{}.DecodeBatch(keys, &nvJpegErrors);

            std::uint64_t successCount = 0;
            for (const auto& thumbnail : thumbnails)
            {
                if (thumbnail)
                {
                    ++successCount;
                }
            }

            const std::uint64_t batchImageCount = static_cast<std::uint64_t>(keys.size());
            const std::uint64_t fallbackCount = batchImageCount - successCount;
            hyperbrowse::util::RecordTiming(L"thumbnail.decode.nvjpeg.batch", stopwatch.ElapsedMilliseconds());
            hyperbrowse::util::IncrementCounter(L"thumbnail.decode.nvjpeg.batch.submissions");
            hyperbrowse::util::IncrementCounter(L"thumbnail.decode.nvjpeg.batch.images", batchImageCount);
            std::wstring batchSizeCounter = L"thumbnail.decode.nvjpeg.batch.size.";
            batchSizeCounter.append(std::to_wstring(static_cast<unsigned long long>(keys.size())));
            hyperbrowse::util::IncrementCounter(batchSizeCounter);
            hyperbrowse::util::IncrementCounter(L"thumbnail.decode.nvjpeg.batch.success_images", successCount);
            hyperbrowse::util::IncrementCounter(L"thumbnail.decode.nvjpeg.batch.fallback_images", fallbackCount);
            if (fallbackCount == 0)
            {
                hyperbrowse::util::IncrementCounter(L"thumbnail.decode.nvjpeg.batch.full_success_submissions");
            }
            else
            {
                hyperbrowse::util::IncrementCounter(L"thumbnail.decode.nvjpeg.batch.fallback_submissions");
            }

            for (std::size_t index = 0; index < keys.size(); ++index)
            {
                if (thumbnails[index])
                {
                    continue;
                }

                std::wstring fallbackError;
                ThumbnailDecodeFailureKind fallbackFailureKind = ThumbnailDecodeFailureKind::None;
                thumbnails[index] = DecodeThumbnail(keys[index], &fallbackError, &fallbackFailureKind);
                if (errorMessages)
                {
                    (*errorMessages)[index] = fallbackError.empty() ? nvJpegErrors[index] : std::move(fallbackError);
                }
                if (failureKinds)
                {
                    (*failureKinds)[index] = fallbackFailureKind;
                }
            }

            return thumbnails;
        }

        for (std::size_t index = 0; index < keys.size(); ++index)
        {
            std::wstring error;
            ThumbnailDecodeFailureKind batchFailureKind = ThumbnailDecodeFailureKind::None;
            thumbnails[index] = DecodeThumbnail(keys[index], &error, &batchFailureKind);
            if (errorMessages)
            {
                (*errorMessages)[index] = std::move(error);
            }
            if (failureKinds)
            {
                (*failureKinds)[index] = batchFailureKind;
            }
        }

        return thumbnails;
    }

    static std::shared_ptr<const cache::CachedThumbnail> DecodeFullImageImpl(const browser::BrowserItem& item,
        std::wstring* errorMessage, bool viewer)
    {
        hyperbrowse::util::Stopwatch stopwatch;
        if (IsWicFileType(item.fileType))
        {
            auto image = DecodeWicFile(item, errorMessage);
            hyperbrowse::util::RecordTiming(L"viewer.decode.wic", stopwatch.ElapsedMilliseconds());
            return image;
        }

        if (IsRawFileType(item.fileType))
        {
#if defined(HYPERBROWSE_ENABLE_LIBRAW)
            bool useDngMosaic = false;
            if (viewer && NormalizeFileType(item.fileType) == L"dng")
            {
                auto processor = std::make_unique<LibRaw>();
                const int result = OpenRawFile(*processor, item.filePath);
                if (result == LIBRAW_SUCCESS)
                    useDngMosaic = IsQualifiedAdobeD500Dng(*processor);
                else
                    util::IncrementCounter(L"viewer.decode.dng.qualification_metadata_failures");
            }
#else
            (void)viewer;
            constexpr bool useDngMosaic = false;
#endif
            const auto decodeWic = [&]()
            {
                auto image = TryDecodeRawFullImageWithWic(item);
                if (image) util::RecordTiming(L"viewer.decode.raw.wic", stopwatch.ElapsedMilliseconds());
                return image;
            };
            if (!useDngMosaic)
            {
                if (auto image = decodeWic()) return image;
            }

#if defined(HYPERBROWSE_ENABLE_LIBRAW)
            std::wstring dngError;
            auto* rawError = useDngMosaic ? &dngError : errorMessage;
            auto image = IsLibRawOutOfProcessEnabled() && IsLibRawHelperExecutableAvailable()
                ? DecodeRawFullImageWithHelper(item, rawError)
                : DecodeRawFullImage(item, rawError);
            hyperbrowse::util::RecordTiming(L"viewer.decode.raw", stopwatch.ElapsedMilliseconds());
            if (!image && useDngMosaic)
            {
                util::IncrementCounter(L"viewer.decode.dng.full_resolution_failures");
                if (auto preview = decodeWic())
                {
                    util::IncrementCounter(L"viewer.decode.dng.preview_fallbacks");
                    if (errorMessage) errorMessage->clear();
                    return preview;
                }
                if (errorMessage) *errorMessage = std::move(dngError);
            }
            return image;
#else
            if (errorMessage)
            {
                *errorMessage = L"This build does not include LibRaw support for the configured RAW viewer formats.";
            }
            return {};
#endif
        }

        if (errorMessage)
        {
            *errorMessage = L"The current viewer build supports JPEG, PNG, GIF, TIFF, and RAW formats ARW, CR2, CR3, DNG, NEF, NRW, RAF, and RW2.";
        }
        return {};
    }

    std::shared_ptr<const cache::CachedThumbnail> DecodeFullImage(const browser::BrowserItem& item,
        std::wstring* errorMessage)
    {
        return DecodeFullImageImpl(item, errorMessage, false);
    }

    std::shared_ptr<const cache::CachedThumbnail> DecodeViewerFullImage(const browser::BrowserItem& item,
        std::wstring* errorMessage)
    {
        return DecodeFullImageImpl(item, errorMessage, true);
    }

    bool IsLinearRawCandidate(std::wstring_view fileType)
    {
        const auto type = NormalizeFileType(fileType);
        return type == L"nef" || type == L"dng" || type == L"cr2" || type == L"cr3" || type == L"arw";
    }

#if defined(HYPERBROWSE_ENABLE_LIBRAW)
    static std::optional<LinearRawImage> DecodeLinearRawInProcess(const browser::BrowserItem& item, std::wstring& errorMessage,
                                                                std::stop_token stop)
    {
        const auto type = NormalizeFileType(item.fileType);
        if (type != L"nef" && type != L"dng" && type != L"cr2" && type != L"cr3" && type != L"arw")
        {
            errorMessage = L"Linear RAW decode requires a supported NEF, DNG, CR2, CR3, or ARW.";
            return std::nullopt;
        }
        LibRaw processor;
        processor.set_progress_handler([](void* context, LibRaw_progress, int, int)
        {
            return static_cast<const std::stop_token*>(context)->stop_requested() ? 1 : 0;
        }, &stop);
        const auto failed = [&](std::wstring_view stage, int code)
        {
            errorMessage = L"Linear RAW " + std::wstring(stage) + L" failed: " + WideErrorString(libraw_strerror(code));
            return std::nullopt;
        };
        int status = OpenRawFile(processor, item.filePath);
        if (status != LIBRAW_SUCCESS) return failed(L"open", status);

        const auto& data = processor.imgdata;
        const std::string_view model(data.idata.normalized_model);
        constexpr unsigned kNikonLosslessCompression = 3;
        constexpr unsigned kDngVersion11 = 0x01010000;
        constexpr unsigned kPentaxK5BayerPattern = 0x1e1e1e1e;
        constexpr unsigned kCanon7DBayerPattern = 0x4b4b4b4b;
        constexpr unsigned kCanonR6BayerPattern = 0xb4b4b4b4;
        constexpr unsigned kSonyA7S3BayerPattern = 0xb4b4b4b4;
        constexpr short kCanonFullRawQuality = 4;
        constexpr unsigned kSonyUncompressed14Bit = 0;
        const bool dng = type == L"dng";
        const bool cr2 = type == L"cr2";
        const bool cr3 = type == L"cr3";
        const bool arw = type == L"arw";
        const bool adobeD500 = dng && IsQualifiedAdobeD500Dng(processor);
        bool qualified;
        if (dng)
        {
            qualified = adobeD500 || (data.idata.maker_index == LIBRAW_CAMERAMAKER_Pentax && model == "K-5"
                && data.idata.dng_version == kDngVersion11 && data.idata.raw_count == 1
                && data.idata.filters == kPentaxK5BayerPattern && data.idata.colors == 3
                && std::string_view(data.idata.software).starts_with("K-5 Ver "));
        }
        else if (cr2)
        {
            qualified = data.idata.maker_index == LIBRAW_CAMERAMAKER_Canon && model == "EOS 7D"
                && data.idata.dng_version == 0 && data.idata.raw_count == 1
                && data.idata.filters == kCanon7DBayerPattern && data.idata.colors == 3
                && !processor.is_sraw();
        }
        else if (cr3)
        {
            qualified = data.idata.maker_index == LIBRAW_CAMERAMAKER_Canon && model == "EOS R6"
                && data.idata.dng_version == 0 && data.idata.raw_count == 1
                && data.idata.filters == kCanonR6BayerPattern && data.idata.colors == 3
                && data.makernotes.canon.Quality == kCanonFullRawQuality
                && data.sizes.raw_width == 5568 && data.sizes.raw_height == 3708;
        }
        else if (arw)
        {
            qualified = data.idata.maker_index == LIBRAW_CAMERAMAKER_Sony && model == "ILCE-7SM3"
                && data.idata.dng_version == 0 && data.idata.raw_count == 1
                && data.idata.filters == kSonyA7S3BayerPattern && data.idata.colors == 3
                && data.makernotes.sony.SonyRawFileType == kSonyUncompressed14Bit
                && data.sizes.raw_width == 4288 && data.sizes.raw_height == 2848;
        }
        else
        {
            qualified = data.idata.maker_index == LIBRAW_CAMERAMAKER_Nikon && (model == "D500" || model == "D7000")
                && data.idata.dng_version == 0 && data.makernotes.nikon.NEFCompression == kNikonLosslessCompression;
        }
        if (!qualified || (!adobeD500 && data.color.raw_bps != 14))
        {
            errorMessage = dng
                ? L"Linear RAW decode requires a camera-native Pentax K-5 14-bit Bayer DNG 1.1 or a supported "
                  L"Adobe DNG Converter 17.1 Nikon D500 lossless Bayer DNG."
                : cr2 ? L"Linear RAW decode requires a Canon EOS 7D full-resolution 14-bit Bayer CR2."
                : cr3 ? L"Linear RAW decode requires a Canon EOS R6 full-resolution 14-bit RAW CR3, not C-RAW or crop mode."
                : arw ? L"Linear RAW decode requires a Sony a7S III full-resolution uncompressed 14-bit Bayer ARW."
                : L"Linear RAW decode requires a Nikon D500 or D7000 14-bit lossless-compressed NEF.";
            return std::nullopt;
        }

        const std::uint64_t rawPixels = std::uint64_t{data.sizes.raw_width} * data.sizes.raw_height;
        if (rawPixels == 0 || rawPixels > kMaxLinearRawPixels)
        {
            errorMessage = L"Unsupported RAW dimensions for linear RAW decode.";
            return std::nullopt;
        }

        auto& params = processor.imgdata.params;
        params.output_bps = 16;
        params.output_color = 1;
        params.gamm[0] = params.gamm[1] = 1.0;
        params.no_auto_bright = 1;
        params.adjust_maximum_thr = 0.0f;
        params.use_camera_wb = 1;
        processor.imgdata.rawparams.options |= LIBRAW_RAWOPTIONS_CAMERAWB_FALLBACK_TO_DAYLIGHT;
        // Keep maximum-multiplier scaling, but blend chroma where a camera channel saturates.
        params.highlight = 2;

        status = processor.unpack();
        if (status != LIBRAW_SUCCESS) return failed(L"unpack", status);
        if ((cr2 || cr3 || arw) && !data.rawdata.raw_image)
        {
            errorMessage = arw ? L"LibRaw did not return a Sony Bayer RAW mosaic."
                               : L"LibRaw did not return a Canon Bayer RAW mosaic.";
            return std::nullopt;
        }
        if (dng && !data.rawdata.raw_image)
        {
            errorMessage = L"LibRaw did not return a DNG Bayer RAW mosaic.";
            return std::nullopt;
        }
        if (dng && !adobeD500 && processor.adjust_to_raw_inset_crop(1) != 1)
        {
            errorMessage = L"Unable to apply the Pentax K-5 DNG default crop to the Bayer mosaic.";
            return std::nullopt;
        }
        status = processor.dcraw_process();
        if (status != LIBRAW_SUCCESS) return failed(L"processing", status);

        LinearRawImage image;
        int colors{}, bits{};
        processor.get_mem_image_format(&image.width, &image.height, &colors, &bits);
        const auto pixelCount = image.width > 0 && image.height > 0
            ? static_cast<std::uint64_t>(image.width) * static_cast<std::uint64_t>(image.height) : 0;
        if (colors != 3 || bits != 16 || pixelCount == 0 || pixelCount > kMaxLinearRawPixels)
        {
            errorMessage = L"LibRaw returned an unsupported linear RGB layout.";
            return std::nullopt;
        }

        try
        {
            image.linearSrgbRgb16.resize(static_cast<std::size_t>(pixelCount) * 3);
        }
        catch (const std::bad_alloc&)
        {
            errorMessage = L"Unable to allocate the linear RAW RGB buffer.";
            return std::nullopt;
        }
        const auto rowBytes = static_cast<int>(image.width * 3 * sizeof(std::uint16_t));
        status = processor.copy_mem_image(image.linearSrgbRgb16.data(), rowBytes, 0);
        if (status != LIBRAW_SUCCESS) return failed(L"RGB export", status);
        return image;
    }
#endif

    std::optional<LinearRawImage> DecodeLinearRaw(const browser::BrowserItem& item, std::wstring& errorMessage,
                                                std::stop_token stop)
    {
        errorMessage.clear();
#if defined(HYPERBROWSE_ENABLE_LIBRAW)
        if (stop.stop_requested() || !IsLinearRawCandidate(item.fileType))
        {
            errorMessage = stop.stop_requested() ? L"Linear RAW decode was cancelled."
                                                 : L"Linear RAW decode requires a supported NEF, DNG, CR2, CR3, or ARW.";
            return std::nullopt;
        }
        if (!IsLibRawOutOfProcessEnabled()) return DecodeLinearRawInProcess(item, errorMessage, stop);

        const auto outputPath = CreateTemporaryOutputPath(&errorMessage);
        if (outputPath.empty()) return std::nullopt;
        struct TemporaryHelperOutput
        {
            const std::wstring& path;
            ~TemporaryHelperOutput()
            {
                if (!DeleteFileW(path.c_str()))
                    hyperbrowse::util::IncrementCounter(L"viewer.decode.raw.helper.cleanup_failures");
            }
        } temporaryOutput{outputPath};
        const LibRawHelperInvocation invocation{LibRawHelperMode::LinearRgb16, item.filePath, outputPath, 0, 0};
        if (!RunLibRawHelperProcess(invocation, kRawHelperFullImageTimeoutMs, &errorMessage, stop)) return std::nullopt;
        if (stop.stop_requested())
        {
            errorMessage = L"Linear RAW decode was cancelled.";
            return std::nullopt;
        }
        LinearRawImage image;
        if (!ReadLinearRawHelperPayload(outputPath, image, &errorMessage)) return std::nullopt;
        return image;
#else
        (void)item;
        (void)stop;
        errorMessage = L"This build does not include LibRaw support.";
        return std::nullopt;
#endif
    }
}
