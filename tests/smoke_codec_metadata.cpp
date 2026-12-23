#include "smoke_support.h"
#include "smoke_scenarios.h"
#include "viewer/RawHdrToneCurve.h"
#include "viewer/ViewerRawHdr.h"
#include "util/ResourceSizing.h"
#include "decode/RawHelperProtocol.h"

namespace hyperbrowse::tests::smoke
{

    void RunWicDecoderScenario()
    {
        TempFolder root(L"HyperBrowsePrompt5Decoder");
        const fs::path jpegPath = root.Root() / L"rotated.jpg";
        const fs::path pngPath = root.Root() / L"sample.png";
        const fs::path gifPath = root.Root() / L"sample.gif";
        const fs::path tiffPath = root.Root() / L"sample.tif";
        const fs::path corruptJpegPath = root.Root() / L"corrupt.jpg";

        WriteTestImage(jpegPath, TestImageFormat::Jpeg, 24, 48, 6);
        WriteTestImage(pngPath, TestImageFormat::Png, 96, 48);
        WriteTestImage(gifPath, TestImageFormat::Gif, 36, 18);
        WriteTestImage(tiffPath, TestImageFormat::Tiff, 18, 54);
        {
            std::ofstream corruptJpeg(corruptJpegPath, std::ios::binary);
            corruptJpeg << "not a JPEG";
        }

        hyperbrowse::decode::WicThumbnailDecoder decoder;

        const auto jpegThumbnail = decoder.Decode(MakeCacheKey(jpegPath, 1));
        Expect(jpegThumbnail != nullptr, "WIC failed to decode the JPEG thumbnail");
         Expect(jpegThumbnail->Width() > jpegThumbnail->Height(), "WIC did not apply JPEG EXIF orientation");
         Expect(jpegThumbnail->SourceWidth() == 48 && jpegThumbnail->SourceHeight() == 24,
             "WIC did not surface the oriented JPEG source dimensions");

         const auto jpegItem = hyperbrowse::browser::BuildBrowserItemFromPath(jpegPath);
         std::wstring fullImageError;
         const auto jpegFullImage = hyperbrowse::decode::DecodeFullImage(jpegItem, &fullImageError);
         Expect(jpegFullImage != nullptr,
             std::string("WIC failed to decode the rotated JPEG full image: ") + Utf8FromWide(fullImageError));
         Expect(jpegFullImage->Width() == 48 && jpegFullImage->Height() == 24,
             "WIC did not apply JPEG EXIF orientation to the full image");

        const auto pngThumbnail = decoder.Decode(MakeCacheKey(pngPath, 2));
        Expect(pngThumbnail != nullptr, "WIC failed to decode the PNG thumbnail");
         Expect(pngThumbnail->Width() <= 160 && pngThumbnail->Height() <= 112, "PNG thumbnail scaling exceeded the target bounds");
         Expect(pngThumbnail->SourceWidth() == 96 && pngThumbnail->SourceHeight() == 48,
             "WIC did not surface the PNG source dimensions");

        const auto gifThumbnail = decoder.Decode(MakeCacheKey(gifPath, 3));
         Expect(gifThumbnail != nullptr, "WIC failed to decode the GIF first frame thumbnail");
         Expect(gifThumbnail->SourceWidth() == 36 && gifThumbnail->SourceHeight() == 18,
             "WIC did not surface the GIF source dimensions");

        const auto tiffThumbnail = decoder.Decode(MakeCacheKey(tiffPath, 4));
         Expect(tiffThumbnail != nullptr, "WIC failed to decode the TIFF first page thumbnail");
         Expect(tiffThumbnail->SourceWidth() == 18 && tiffThumbnail->SourceHeight() == 54,
             "WIC did not surface the TIFF source dimensions");

         std::wstring corruptJpegError;
         const auto corruptJpegThumbnail = decoder.Decode(MakeCacheKey(corruptJpegPath, 5), &corruptJpegError);
         Expect(corruptJpegThumbnail == nullptr, "WIC unexpectedly decoded a corrupt JPEG");
         Expect(corruptJpegError.find(L"HRESULT 0x") != std::wstring::npos,
             "WIC did not provide an HRESULT for the corrupt JPEG decode failure");
    }

    void RunWicErrorReportingScenario()
    {
        namespace wic = hyperbrowse::decode::wic_support;

        std::wstring errorMessage;
        wic::SetError(&errorMessage, L"Invalid WIC input.", HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
        Expect(errorMessage.find(L"HRESULT 0x8007000D") != std::wstring::npos,
               "WIC error formatting did not preserve the failing HRESULT");
        Expect(errorMessage.find(L"HRESULT 0x00000000") == std::wstring::npos,
               "WIC error formatting reported success for a failure status");

        void* bits = nullptr;
        HRESULT bitmapResult = S_OK;
        HBITMAP bitmap = wic::CreateBitmapBuffer(0, 1, &bits, &bitmapResult);
        if (bitmap)
        {
            DeleteObject(bitmap);
        }
        Expect(bitmap == nullptr, "WIC bitmap helper accepted an invalid width");
        Expect(bitmapResult == E_INVALIDARG, "WIC bitmap helper lost its invalid-argument status");
    }

    void RunJpegOrientationAdjustmentScenario()
    {
        TempFolder root(L"HyperBrowseJpegOrientation");

        const fs::path missingOrientationPath = root.Root() / L"missing-orientation.jpg";
        WriteTestImage(missingOrientationPath, TestImageFormat::Jpeg, 24, 48);
        const std::vector<BYTE> missingOrientationScan = ReadJpegScanData(missingOrientationPath);
        std::wstring missingOrientationError;
        const bool adjustedMissingOrientation = hyperbrowse::services::AdjustJpegOrientation(
            missingOrientationPath.wstring(),
            1,
            &missingOrientationError);
        Expect(adjustedMissingOrientation,
               std::string("JPEG orientation adjustment without an existing EXIF orientation failed: ")
                   + Utf8FromWide(missingOrientationError));
        Expect(ReadJpegOrientation(missingOrientationPath) == 6,
               "JPEG orientation adjustment did not add the missing EXIF orientation value");
        Expect(ReadJpegScanData(missingOrientationPath) == missingOrientationScan,
               "Adding JPEG orientation metadata changed the compressed image data");

        const fs::path existingExifPath = root.Root() / L"existing-exif-no-orientation.jpg";
        constexpr std::string_view kJpegDescription = "metadata remains intact";
        WriteTestImage(
            existingExifPath,
            TestImageFormat::Jpeg,
            24,
            48,
            1,
            {},
            {},
            kJpegDescription);
        const std::vector<BYTE> existingExifScan = ReadJpegScanData(existingExifPath);
        std::wstring existingExifError;
        const bool adjustedExistingExif = hyperbrowse::services::AdjustJpegOrientation(
            existingExifPath.wstring(),
            1,
            &existingExifError);
        Expect(adjustedExistingExif,
               std::string("JPEG orientation adjustment in existing EXIF metadata failed: ")
                   + Utf8FromWide(existingExifError));
        Expect(ReadJpegOrientation(existingExifPath) == 6,
               "JPEG orientation adjustment did not add the missing EXIF Orientation entry");
        Expect(ReadJpegMetadataString(existingExifPath, L"/app1/ifd/{ushort=270}") == kJpegDescription,
               "Adding JPEG Orientation did not preserve existing EXIF metadata");
        Expect(ReadJpegScanData(existingExifPath) == existingExifScan,
               "Adding JPEG Orientation changed the compressed image data");

        const auto runCase = [&](const wchar_t* fileName, int quarterTurnsDelta, std::uint16_t expectedOrientation)
        {
            const fs::path jpegPath = root.Root() / fileName;
            WriteTestImage(jpegPath, TestImageFormat::Jpeg, 24, 48, 6);
            const std::vector<BYTE> originalScan = ReadJpegScanData(jpegPath);

            std::wstring errorMessage;
            Expect(hyperbrowse::services::AdjustJpegOrientation(jpegPath.wstring(), quarterTurnsDelta, &errorMessage),
                   std::string("JPEG orientation adjustment failed: ") + Utf8FromWide(errorMessage));
            Expect(ReadJpegOrientation(jpegPath) == expectedOrientation,
                   "JPEG orientation adjustment wrote the wrong EXIF orientation value");
            Expect(ReadJpegScanData(jpegPath) == originalScan,
                   "Updating JPEG orientation metadata changed the compressed image data");
        };

        runCase(L"minus-one.jpg", -1, 1);
        runCase(L"plus-one.jpg", +1, 3);
        runCase(L"minus-three.jpg", -3, 3);
        runCase(L"plus-three.jpg", +3, 1);
    }

    void RunNvJpegHardwareScenario(const fs::path& jpegPath)
    {
        Expect(fs::is_regular_file(jpegPath), "nvJPEG hardware fixture does not exist");
        hyperbrowse::decode::SetNvJpegAccelerationEnabled(true);
        hyperbrowse::decode::NvJpegDecoder decoder;
        std::wstring errorMessage;
        const auto thumbnail = decoder.Decode(MakeCacheKey(jpegPath, 1), &errorMessage);
        Expect(thumbnail != nullptr,
               std::string("nvJPEG did not decode the hardware fixture: ") + Utf8FromWide(errorMessage));
        Expect(thumbnail->Width() > 0 && thumbnail->Height() > 0,
               "nvJPEG returned an empty hardware-decoded thumbnail");
    }

    void RunImageMetadataServiceScenario()
    {
        const auto itemA = MakeMetadataItem(L"alpha.jpg", L"C:\\Metadata\\alpha.jpg", 11);
        const auto itemB = MakeMetadataItem(L"beta.jpg", L"C:\\Metadata\\beta.jpg", 12);
        const auto itemC = MakeMetadataItem(L"gamma.jpg", L"C:\\Metadata\\gamma.jpg", 13);

        {
            hyperbrowse::services::ImageMetadataService service(
                1,
                2,
                hyperbrowse::util::ResourceProfile::Balanced,
                [](const hyperbrowse::browser::BrowserItem& item, std::wstring*)
                {
                    return MakeMetadata(item.fileName);
                });

            Expect(service.CacheCapacityEntries() == 2, "Metadata cache did not preserve the configured entry capacity");

            service.Schedule(1, {0, itemA, 0});
            service.Schedule(1, {1, itemB, 0});
            Expect(PumpMessagesUntil([&]()
            {
                return service.FindCachedMetadata(itemA) != nullptr && service.FindCachedMetadata(itemB) != nullptr;
            }, 5000), "Metadata service did not populate the initial cache entries");
            Expect(service.CacheEntryCount() == 2, "Metadata cache did not report the expected initial entry count");

            const auto cachedA = service.FindCachedMetadata(itemA);
            Expect(cachedA != nullptr && cachedA->cameraModel == L"alpha.jpg",
                   "Metadata service returned the wrong cached payload for the first item");

            service.Schedule(1, {2, itemC, 0});
            Expect(PumpMessagesUntil([&]()
            {
                return service.FindCachedMetadata(itemC) != nullptr;
            }, 5000), "Metadata service did not populate the replacement cache entry");
            Expect(service.CacheEntryCount() == 2, "Metadata cache grew past the configured entry capacity");
            Expect(service.FindCachedMetadata(itemA) != nullptr,
                   "Metadata cache evicted the most recently used entry instead of keeping it resident");
            Expect(service.FindCachedMetadata(itemB) == nullptr,
                   "Metadata cache did not evict the least recently used entry after reaching capacity");
                 const auto statistics = service.GetCacheStatistics();
                 Expect(statistics.hitCount >= 4 && statistics.missCount >= 1 && statistics.evictionCount == 1,
                     "Metadata cache statistics did not report lookup and eviction activity");
        }

        {
            struct BlockingState
            {
                std::mutex mutex;
                std::condition_variable started;
                std::condition_variable released;
                bool extractionStarted{};
                bool allowCompletion{};
            } cancellationState;

            const auto cancelledItem = MakeMetadataItem(L"cancelled.jpg", L"C:\\Metadata\\cancelled.jpg", 21);
            const auto currentItem = MakeMetadataItem(L"current.jpg", L"C:\\Metadata\\current.jpg", 22);

            hyperbrowse::services::ImageMetadataService service(
                1,
                4,
                hyperbrowse::util::ResourceProfile::Balanced,
                [&](const hyperbrowse::browser::BrowserItem& item, std::wstring*)
                {
                    if (item.modifiedTimestampUtc == cancelledItem.modifiedTimestampUtc)
                    {
                        std::unique_lock lock(cancellationState.mutex);
                        cancellationState.extractionStarted = true;
                        cancellationState.started.notify_all();
                        cancellationState.released.wait(lock, [&]()
                        {
                            return cancellationState.allowCompletion;
                        });
                    }

                    return MakeMetadata(item.fileName);
                });

            service.Schedule(41, {0, cancelledItem, 0});
            Expect(PumpMessagesUntil([&]()
            {
                std::scoped_lock lock(cancellationState.mutex);
                return cancellationState.extractionStarted;
            }, 1000), "Metadata cancellation scenario never started the blocked extraction");

            service.CancelOutstanding();
            service.Schedule(42, {1, currentItem, 0});

            {
                std::scoped_lock lock(cancellationState.mutex);
                cancellationState.allowCompletion = true;
            }
            cancellationState.released.notify_all();

            Expect(PumpMessagesUntil([&]()
            {
                return service.FindCachedMetadata(currentItem) != nullptr;
            }, 5000), "Metadata cancellation scenario did not cache the latest session item");
            PumpMessagesFor(100);
            Expect(service.FindCachedMetadata(cancelledItem) == nullptr,
                   "Metadata cancellation allowed an in-flight stale result to repopulate the cache");
        }

        {
            struct BlockingState
            {
                std::mutex mutex;
                std::condition_variable started;
                std::condition_variable released;
                bool extractionStarted{};
                bool allowCompletion{};
            } invalidationState;

            const auto staleItem = MakeMetadataItem(L"watched.jpg", L"C:\\Metadata\\watched.jpg", 31);
            const auto refreshedItem = MakeMetadataItem(L"watched.jpg", L"C:\\Metadata\\watched.jpg", 32);

            hyperbrowse::services::ImageMetadataService service(
                1,
                4,
                hyperbrowse::util::ResourceProfile::Balanced,
                [&](const hyperbrowse::browser::BrowserItem& item, std::wstring*)
                {
                    if (item.modifiedTimestampUtc == staleItem.modifiedTimestampUtc)
                    {
                        std::unique_lock lock(invalidationState.mutex);
                        invalidationState.extractionStarted = true;
                        invalidationState.started.notify_all();
                        invalidationState.released.wait(lock, [&]()
                        {
                            return invalidationState.allowCompletion;
                        });
                    }

                    return MakeMetadata(item.fileName + L"-" + std::to_wstring(item.modifiedTimestampUtc));
                });

            service.Schedule(55, {0, staleItem, 0});
            Expect(PumpMessagesUntil([&]()
            {
                std::scoped_lock lock(invalidationState.mutex);
                return invalidationState.extractionStarted;
            }, 1000), "Metadata invalidation scenario never started the blocked extraction");

            service.InvalidateFilePaths({staleItem.filePath});
            service.Schedule(55, {1, refreshedItem, 0});

            {
                std::scoped_lock lock(invalidationState.mutex);
                invalidationState.allowCompletion = true;
            }
            invalidationState.released.notify_all();

            Expect(PumpMessagesUntil([&]()
            {
                return service.FindCachedMetadata(refreshedItem) != nullptr;
            }, 5000), "Metadata invalidation scenario did not cache the refreshed file metadata");
            PumpMessagesFor(100);

            const auto refreshedMetadata = service.FindCachedMetadata(refreshedItem);
            Expect(refreshedMetadata != nullptr && refreshedMetadata->cameraModel == L"watched.jpg-32",
                   "Metadata invalidation scenario cached the wrong refreshed payload");
            Expect(service.FindCachedMetadata(staleItem) == nullptr,
                   "Metadata invalidation allowed an in-flight stale result to repopulate the cache");
        }
    }

    void RunSwarmUiMetadataExtractionScenario()
    {
        TempFolder root(L"HyperBrowsePrompt9SwarmMetadata");
        const fs::path pngPath = root.Root() / L"swarm-ui.png";
        const std::string parameters =
            "{ sui_image_params : { prompt : cinematic portrait, volumetric lighting, sharp focus, negativeprompt : low quality, deformed hands, text, model : swarm-model-xl, seed : 12345, steps : 30, cfgscale : 7, swarm_version : 0.9.1.1, date : 2026-05-16, generation_time : 1.23 seconds } }";
        WriteTestImage(pngPath,
                       TestImageFormat::Png,
                       96,
                       48,
                       1,
                       L"parameters",
                       parameters);

        hyperbrowse::browser::BrowserItem item;
        item.fileName = pngPath.filename().wstring();
        item.filePath = pngPath.wstring();
        item.fileType = L"PNG";
        item.modifiedTimestampUtc = 77;

        std::wstring errorMessage;
        const auto metadata = hyperbrowse::services::ExtractImageMetadata(item, &errorMessage);
        Expect(metadata != nullptr, "SwarmUI PNG metadata extraction returned a null result");

        const auto findProperty = [&](std::wstring_view canonicalName)
            -> const hyperbrowse::services::MetadataPropertyEntry*
        {
            const auto match = std::find_if(metadata->properties.begin(),
                                            metadata->properties.end(),
                                            [&](const hyperbrowse::services::MetadataPropertyEntry& property)
                                            {
                                                return property.canonicalName == canonicalName;
                                            });
            return match != metadata->properties.end() ? &(*match) : nullptr;
        };

        Expect(findProperty(L"PNG.Text.parameters") != nullptr,
               "PNG tEXt metadata was not surfaced from the metadata query reader");

        const auto* prompt = findProperty(L"SwarmUI.prompt");
        Expect(prompt != nullptr
                   && prompt->value == L"cinematic portrait, volumetric lighting, sharp focus",
               "SwarmUI prompt metadata was not extracted from the PNG parameters chunk");

        const auto* negativePrompt = findProperty(L"SwarmUI.negativeprompt");
        Expect(negativePrompt != nullptr
                   && negativePrompt->value == L"low quality, deformed hands, text",
               "SwarmUI negative prompt metadata was not extracted from the PNG parameters chunk");

        const auto* swarmVersion = findProperty(L"SwarmUI.swarm_version");
        Expect(swarmVersion != nullptr && swarmVersion->value == L"0.9.1.1",
               "SwarmUI version metadata was not extracted from the PNG parameters chunk");

        const std::wstring expanded = hyperbrowse::services::FormatImageInfoExpanded(*metadata);
        Expect(expanded.find(L"Prompt: cinematic portrait, volumetric lighting, sharp focus") != std::wstring::npos,
               "Expanded image information did not surface the extracted SwarmUI prompt");
        Expect(expanded.find(L"Negative prompt: low quality, deformed hands, text") != std::wstring::npos,
               "Expanded image information did not surface the extracted SwarmUI negative prompt");
         Expect(hyperbrowse::services::ExtractImagePrompt(*metadata)
                 == L"cinematic portrait, volumetric lighting, sharp focus",
             "Image prompt extraction returned more than the positive prompt");

        const fs::path indexedPngPath = root.Root() / L"swarm-ui-indexed.png";
        const std::string indexedParameters =
            R"({"sui_image_params":{"prompt":"indexed SwarmUI prompt","model":"swarm-model-xl","images":["image"],"seed":12345,"steps":30,"cfgscale":7,"width":96,"height":48,"negativeprompt":"","swarm_version":"0.9.1.1"},"sui_extra_data":{"seed":12345}})";
        const std::array<std::pair<std::string_view, std::string_view>, 4> indexedPngTextEntries{{
            {"Title", "multiple text chunk fixture"},
            {"Author", "HyperBrowse smoke test"},
            {"Comment", "indexed PNG tEXt regression"},
            {"parameters", indexedParameters},
        }};
        WritePngWithTextChunks(indexedPngPath, 96, 48, indexedPngTextEntries);
        ComPtr<IWICImagingFactory> indexedFactory;
        CheckHResult(CoCreateInstance(CLSID_WICImagingFactory,
                                      nullptr,
                                      CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&indexedFactory)),
                     "Failed to create a WIC imaging factory for indexed PNG metadata verification");
        ComPtr<IWICBitmapDecoder> indexedDecoder;
        CheckHResult(indexedFactory->CreateDecoderFromFilename(indexedPngPath.c_str(),
                                                               nullptr,
                                                               GENERIC_READ,
                                                               WICDecodeMetadataCacheOnLoad,
                                                               &indexedDecoder),
                     "Failed to decode the indexed PNG metadata fixture");
        ComPtr<IWICBitmapFrameDecode> indexedFrame;
        CheckHResult(indexedDecoder->GetFrame(0, &indexedFrame), "Failed to read the indexed PNG metadata frame");
        ComPtr<IWICMetadataQueryReader> indexedMetadataReader;
        CheckHResult(indexedFrame->GetMetadataQueryReader(&indexedMetadataReader),
                     "Failed to acquire the indexed PNG metadata reader");
        ComPtr<IEnumString> indexedMetadataPaths;
        CheckHResult(indexedMetadataReader->GetEnumerator(&indexedMetadataPaths),
                     "Failed to enumerate the indexed PNG metadata paths");
        bool parametersAreIndexed = false;
        std::wstring indexedMetadataPathSummary;
        while (!parametersAreIndexed)
        {
            LPOLESTR path = nullptr;
            ULONG fetched = 0;
            const HRESULT nextResult = indexedMetadataPaths->Next(1, &path, &fetched);
            if (FAILED(nextResult) || fetched != 1 || !path)
            {
                CoTaskMemFree(path);
                break;
            }

            const std::wstring_view pathView(path);
            if (!indexedMetadataPathSummary.empty())
            {
                indexedMetadataPathSummary.append(L", ");
            }
            indexedMetadataPathSummary.append(pathView);
            if (pathView.starts_with(L"/[") && pathView.ends_with(L"]tEXt"))
            {
                std::wstring query(pathView);
                query.append(L"/{str=parameters}");
                PROPVARIANT value;
                PropVariantInit(&value);
                parametersAreIndexed = SUCCEEDED(indexedMetadataReader->GetMetadataByName(query.c_str(), &value));
                PropVariantClear(&value);
            }

            CoTaskMemFree(path);
        }
        Expect(parametersAreIndexed,
               "The PNG fixture did not place parameters in an indexed tEXt chunk; metadata paths: "
                   + Utf8FromWide(indexedMetadataPathSummary));
        const hyperbrowse::browser::BrowserItem indexedItem = hyperbrowse::browser::BuildBrowserItemFromPath(indexedPngPath);
        std::wstring indexedErrorMessage;
        const auto indexedMetadata = hyperbrowse::services::ExtractImageMetadata(indexedItem, &indexedErrorMessage);
        Expect(indexedMetadata != nullptr,
               std::string("Indexed SwarmUI PNG metadata extraction returned null: ")
                   + Utf8FromWide(indexedErrorMessage));
        const std::wstring indexedParametersWide(indexedParameters.begin(), indexedParameters.end());
        const auto indexedParametersProperty = std::find_if(indexedMetadata->properties.begin(),
                                                             indexedMetadata->properties.end(),
                                                             [](const hyperbrowse::services::MetadataPropertyEntry& property)
                                                             {
                                                                 return property.canonicalName == L"PNG.Text.parameters";
                                                             });
        Expect(indexedParametersProperty != indexedMetadata->properties.end()
                   && indexedParametersProperty->value == indexedParametersWide,
               "PNG parameters metadata was not extracted from an indexed tEXt chunk");
        const std::wstring indexedPrompt = L"indexed SwarmUI prompt";
        const auto indexedPromptProperty = std::find_if(indexedMetadata->properties.begin(),
                                                        indexedMetadata->properties.end(),
                                                        [](const hyperbrowse::services::MetadataPropertyEntry& property)
                                                        {
                                                            return property.canonicalName == L"SwarmUI.prompt";
                                                        });
        Expect(indexedPromptProperty != indexedMetadata->properties.end()
                   && indexedPromptProperty->value == indexedPrompt
                   && hyperbrowse::services::ExtractImagePrompt(*indexedMetadata) == indexedPrompt,
               "The prompt in an indexed SwarmUI tEXt chunk was not extracted");
        Expect(hyperbrowse::services::FormatImageInfoExpanded(*indexedMetadata).find(L"Prompt: " + indexedPrompt)
                   != std::wstring::npos,
               "Expanded viewer metadata omitted a prompt from an indexed tEXt chunk");
        Expect(hyperbrowse::services::FormatImageMetadataReport(indexedItem, *indexedMetadata)
                   .find(L"Prompt: " + indexedPrompt) != std::wstring::npos,
               "The browser details report omitted a prompt from an indexed tEXt chunk");

         hyperbrowse::services::ImageMetadata jsonMetadata;
         jsonMetadata.properties.push_back({
             L"PNG.Text.parameters",
             L"Parameters",
             L"{\"prompt\":\"a quiet forest\",\"steps\":30,\"sampler\":\"Euler\"}"});
         const std::wstring formattedJson = hyperbrowse::services::FormatImageInfoExpanded(jsonMetadata);
         Expect(formattedJson.find(L"{\r\n  \"prompt\": \"a quiet forest\",") != std::wstring::npos,
             "JSON metadata was not formatted as an indented object");
         Expect(hyperbrowse::services::ExtractImagePrompt(jsonMetadata) == L"a quiet forest",
             "JSON metadata prompt extraction did not return only the prompt value");

        hyperbrowse::services::ImageMetadata comfyPromptMetadata;
        comfyPromptMetadata.properties.push_back({
            L"PNG.Text.prompt",
            L"Prompt",
            L"{\"prompt\":\"a mountain observatory at dawn\",\"model\":\"example-model\",\"steps\":30}"});
        Expect(hyperbrowse::services::ExtractImagePrompt(comfyPromptMetadata)
                   == L"a mountain observatory at dawn",
               "JSON-valued prompt metadata returned the complete ComfyUI chunk");

        const std::string quotedParameters =
            R"({"prompt":"photo of a refinery at sunset\nwith dramatic smoke","model":"Flux Diffusion/pixelwave_flux1_dev_Q6_K_03.gguf","steps":50,"negativeprompt":""})";
        WriteTestImage(pngPath,
                       TestImageFormat::Png,
                       96,
                       48,
                       1,
                       L"parameters",
                       quotedParameters);
        const auto quotedMetadata = hyperbrowse::services::ExtractImageMetadata(item, &errorMessage);
        Expect(quotedMetadata != nullptr, "Quoted SwarmUI metadata extraction returned a null result");
        const auto quotedPrompt = std::find_if(quotedMetadata->properties.begin(),
                                               quotedMetadata->properties.end(),
                                               [](const hyperbrowse::services::MetadataPropertyEntry& property)
                                               {
                                                   return property.canonicalName == L"SwarmUI.prompt";
                                               });
        Expect(quotedPrompt != quotedMetadata->properties.end()
                   && quotedPrompt->value == L"photo of a refinery at sunset\nwith dramatic smoke",
               "Quoted SwarmUI metadata included following JSON fields in the prompt");
        Expect(hyperbrowse::services::ExtractImagePrompt(*quotedMetadata)
                   == L"photo of a refinery at sunset\nwith dramatic smoke",
               "Quoted SwarmUI prompt extraction returned following JSON fields");

         hyperbrowse::services::ImageMetadata negativeOnlyMetadata;
         negativeOnlyMetadata.properties.push_back({
             L"PNG.Text.parameters",
             L"Parameters",
             L"Negative prompt: low quality"});
         Expect(hyperbrowse::services::ExtractImagePrompt(negativeOnlyMetadata).empty(),
             "Negative prompt metadata was incorrectly exposed as the image prompt");
    }

    void RunD500LinearRawScenario(bool qualifyFixtures)
    {
        using namespace hyperbrowse::decode;
        using hyperbrowse::viewer::RawHdrToneCurve;
        constexpr double diffuseWhiteNits = 240.0;
        constexpr double peakNits = 600.0;
        const auto example = RawHdrToneCurve::Create(0.125, diffuseWhiteNits, peakNits);
        Expect(example.has_value(), "Expected an HDR tone curve for a valid target");
        Expect(!RawHdrToneCurve::Create(0.125, diffuseWhiteNits, diffuseWhiteNits),
               "HDR tone curve accepted a target with no headroom");
        Expect(example->MapToNits(0.0625) == 120.0 && example->MapToNits(0.125) == 240.0,
               "The HDR shoulder changed levels at or below diffuse white");
        const auto below = example->MapToNits(0.124875);
        const auto above = example->MapToNits(0.125125);
        Expect(std::abs((240.0 - below) - (above - 240.0)) < 0.001,
               "The HDR shoulder slope should join the linear segment smoothly");
        Expect(example->MapToNits(0.25) < example->MapToNits(0.5) && example->MapToNits(0.5) < peakNits,
               "The HDR shoulder clipped or flattened distinct highlights");
        constexpr auto gib = 1024ULL * 1024 * 1024;
        Expect(RawHdrBudget(8 * gib) == 4 * gib && RawHdrBudget(2 * gib) == gib,
               "The RAW HDR budget did not account for available memory");
        Expect(hyperbrowse::viewer::ViewerRawHdrFitsBudget(61'000'000, 3840ULL * 2160, 4 * gib)
                   && !hyperbrowse::viewer::ViewerRawHdrFitsBudget(61'000'000, 3840ULL * 2160, gib)
                   && !hyperbrowse::viewer::ViewerRawHdrFitsBudget(kMaxLinearRawPixels + 1, 1, 4 * gib),
               "The RAW HDR budget did not guard high-resolution images");
        Expect(hyperbrowse::viewer::ViewerRawHdrFitsBudget(5496ULL * 3670, 3840ULL * 2160, gib, true)
                   && !hyperbrowse::viewer::ViewerRawHdrFitsBudget(24'000'000, 3840ULL * 2160, gib, true),
               "The highlight expansion budget did not account for its extra surfaces");

        TempFolder helperFiles(L"LinearRawHelper");
        const auto payload = helperFiles.Root() / L"pixels.bin";
        const LinearRawImage exampleImage{2, 1, {12, 340, 65535, 101, 2180, 55800}};
        LinearRawImage received;
        std::wstring payloadError;
        Expect(WriteLinearRawHelperPayload(payload.wstring(), exampleImage, &payloadError)
                   && ReadLinearRawHelperPayload(payload.wstring(), received, &payloadError)
                   && received.width == 2 && received.height == 1
                   && received.linearSrgbRgb16 == exampleImage.linearSrgbRgb16,
               "The typed RAW helper response did not preserve linear RGB16");
        RawHelperDecodedPixels legacy;
        Expect(!ReadRawHelperPayload(payload.wstring(), &legacy, &payloadError),
               "An SDR RAW helper reader must not accept typed HDR pixels as BGRA8");
        fs::resize_file(payload, fs::file_size(payload) + 1);
        Expect(!ReadLinearRawHelperPayload(payload.wstring(), received, &payloadError) && received.linearSrgbRgb16.empty(),
               "The typed RAW helper reader accepted an invalid payload length");

        const auto legacyNef = TestSourceDirectory() / L"fixtures" / L"raw" / L"RAW_NIKON_D1.NEF";
        const auto legacyItem = hyperbrowse::browser::BuildBrowserItemFromPath(legacyNef);
        std::wstring error;
        if (!IsLibRawBuildEnabled())
        {
            Expect(!qualifyFixtures, "D500 fixture qualification requires LibRaw");
            Expect(!DecodeLinearRaw(legacyItem, error) && error.find(L"does not include LibRaw") != std::wstring::npos,
                   "The linear RAW path should report when LibRaw is unavailable");
            return;
        }

        struct RestoreHelper
        {
            bool enabled = IsLibRawOutOfProcessEnabled();
            ~RestoreHelper() { SetLibRawOutOfProcessEnabled(enabled); }
        } restore;
        SetLibRawOutOfProcessEnabled(false);
        const auto legacyImage = DecodeLinearRaw(legacyItem, error);
        Expect(legacyImage && !legacyImage->linearSrgbRgb16.empty(),
               "The Nikon linear decode path rejected a previously unsupported Nikon D1 NEF: " + Utf8FromWide(error));
#if defined(HYPERBROWSE_ENABLE_LIBRAW)
        const LibRawHelperInvocation legacyAsLinear{LibRawHelperMode::LinearRgb16, legacyNef.wstring(), payload.wstring(), 0, 0};
        Expect(RunLibRawHelperInvocation(legacyAsLinear, &error)
                   && ReadLinearRawHelperPayload(payload.wstring(), received, &error)
                   && received.width == legacyImage->width && received.height == legacyImage->height
                   && received.linearSrgbRgb16 == legacyImage->linearSrgbRgb16,
               "The linear helper did not match in-process Nikon D1 decoding: " + Utf8FromWide(error));
#endif
        const DWORD genericLength = GetEnvironmentVariableW(L"HYPERBROWSE_GENERIC_RAW_HDR_FIXTURES", nullptr, 0);
        if (genericLength > 1)
        {
            std::wstring root(genericLength, L'\0');
            Expect(GetEnvironmentVariableW(L"HYPERBROWSE_GENERIC_RAW_HDR_FIXTURES", root.data(), genericLength) == genericLength - 1,
                   "Could not read the generic RAW HDR fixture directory");
            root.resize(genericLength - 1);
            for (const auto* filename : {L"Nikon-D7000-12bit-compressed.NEF", L"Canon-7D-mraw.CR2", L"Canon-R6-craw.CR3",
                                         L"Sony-a7SIII-compressed.ARW", L"Canon-5D-converted.DNG", L"Canon-5D-oriented.DNG",
                                         L"Sony-a7RIV-61MP.ARW"})
            {
                const auto item = hyperbrowse::browser::BuildBrowserItemFromPath(fs::path(root) / filename);
                SetLibRawOutOfProcessEnabled(false);
                if (std::wstring_view(filename) == L"Sony-a7RIV-61MP.ARW")
                {
                    struct RestoreMemorySnapshot
                    {
                        ~RestoreMemorySnapshot() { hyperbrowse::util::ClearMemorySnapshotOverrideForTests(); }
                    } restoreMemory;
                    hyperbrowse::util::SetMemorySnapshotOverrideForTests({gib, gib});
                    Expect(!DecodeLinearRaw(item, error) && error.find(L"memory budget") != std::wstring::npos,
                           "A high-resolution RAW image bypassed the low-memory fallback");
                }
                const auto image = DecodeLinearRaw(item, error);
                Expect(image && !image->linearSrgbRgb16.empty(),
                       "Generic RAW HDR decode failed for " + Utf8FromWide(filename) + ": " + Utf8FromWide(error));
                if (std::wstring_view(filename) == L"Sony-a7RIV-61MP.ARW")
                    Expect(static_cast<std::uint64_t>(image->width) * image->height > 60'000'000,
                           "High-resolution RAW HDR fixture did not decode at its full resolution");
                SetLibRawOutOfProcessEnabled(true);
                const auto helper = DecodeLinearRaw(item, error);
                Expect(helper && helper->width == image->width && helper->height == image->height
                           && helper->linearSrgbRgb16 == image->linearSrgbRgb16,
                       "Generic RAW HDR helper mismatch for " + Utf8FromWide(filename) + ": " + Utf8FromWide(error));
                if (std::wstring_view(filename).ends_with(L".DNG"))
                {
                    const auto preview = DecodeViewerFullImage(item, &error);
                    Expect(preview && preview->SourceWidth() == image->width && preview->SourceHeight() == image->height,
                           "Converted DNG SDR and HDR dimensions differ: " + Utf8FromWide(error));
                    if (std::wstring_view(filename) == L"Canon-5D-oriented.DNG")
                        Expect(image->height > image->width, "Converted DNG orientation was not applied");
                }
            }
            SetLibRawOutOfProcessEnabled(false);
            const auto opcodes = hyperbrowse::browser::BuildBrowserItemFromPath(fs::path(root) / L"Canon-5D-opcodes.DNG");
            Expect(!DecodeLinearRaw(opcodes, error) && error.find(L"opcodes") != std::wstring::npos,
                   "A DNG with unsupported processing opcodes did not fall back");
        }
        if (!qualifyFixtures) return;

        const auto readFixture = [&](const wchar_t* name)
        {
            const DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
            Expect(needed > 1, "Set both D500 qualification fixture environment variables");
            std::wstring path(needed, L'\0');
            const DWORD copied = GetEnvironmentVariableW(name, path.data(), needed);
            Expect(copied > 0 && copied < needed, "Could not read the D500 fixture path");
            path.resize(copied);
            auto image = DecodeLinearRaw(hyperbrowse::browser::BuildBrowserItemFromPath(fs::path(path)), error);
            Expect(image.has_value(), "D500 linear RAW decode failed: " + Utf8FromWide(error));
            Expect(image->width == 5600 && image->height == 3728 && image->linearSrgbRgb16.size() == 5600ULL * 3728 * 3,
                   "Unexpected orientation, resolution, or layout for the qualification fixture");
            return std::move(*image);
        };
        const auto luminance = [](const std::uint16_t* rgb)
        {
            return (0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2]) / 65535.0;
        };
        double sceneWhite{};
        {
            const auto image = readFixture(L"HYPERBROWSE_D500_HDR_HIGHLIGHTS");
            const auto measureTile = [&](int column, int row, const auto& transform)
            {
                const int left = column * image.width / 16;
                const int right = (column + 1) * image.width / 16;
                const int top = row * image.height / 16;
                const int bottom = (row + 1) * image.height / 16;
                double sum = 0.0;
                for (int y = top; y < bottom; ++y)
                {
                    for (int x = left; x < right; ++x)
                    {
                        const auto* rgb = image.linearSrgbRgb16.data() + (static_cast<std::size_t>(y) * image.width + x) * 3;
                        Expect(std::max({rgb[0], rgb[1], rgb[2]}) < 65535, "A reference or highlight tile clipped");
                        sum += transform(luminance(rgb));
                    }
                }
                return sum / ((right - left) * (bottom - top));
            };
            const auto identity = [](double value) { return value; };
            sceneWhite = measureTile(0, 7, identity);
            const auto curve = RawHdrToneCurve::Create(sceneWhite, diffuseWhiteNits, peakNits);
            Expect(curve.has_value(), "Could not establish the provisional diffuse-white reference");
            const auto toNits = [&](double y) { return curve->MapToNits(y); };
            const double lower = measureTile(4, 1, toNits);
            const double higher = measureTile(3, 1, toNits);
            Expect(sceneWhite > 0.12 && sceneWhite < 0.13 && lower > 300.0 && higher - lower > 50.0 && higher < peakNits,
                   "The selected unclipped D500 regions did not retain the expected highlight separation");

            std::size_t brightSamples = 0;
            std::size_t magentaSamples = 0;
            for (int y = 0; y < image.height / 16; ++y)
            {
                for (int x = image.width * 2 / 16; x < image.width * 3 / 16; ++x)
                {
                    const auto* rgb = image.linearSrgbRgb16.data() + (static_cast<std::size_t>(y) * image.width + x) * 3;
                    const auto redBlueMin = (std::min)(rgb[0], rgb[2]);
                    if (redBlueMin < 32768) continue;
                    ++brightSamples;
                    if ((redBlueMin - rgb[1]) / 65535.0 > 0.15 * luminance(rgb)) ++magentaSamples;
                }
            }
            Expect(brightSamples > 10000 && magentaSamples * 100 < brightSamples,
                   "The near-clipped D500 highlights became magenta or lost their brightness");
            std::cout << "D500 diffuse tile relative Y: " << sceneWhite << "; highlight relative Y: "
                      << measureTile(4, 1, identity) << ", " << measureTile(3, 1, identity)
                      << "; mapped highlight means: " << lower << ", " << higher
                      << " nits; magenta highlight samples: " << magentaSamples << '/' << brightSamples << '\n';
        }
        const auto control = readFixture(L"HYPERBROWSE_D500_HDR_CONTROL");
        const auto curve = RawHdrToneCurve::Create(sceneWhite, diffuseWhiteNits, peakNits);
        Expect(curve.has_value(), "Invalid HDR tone curve for control");
        std::array<unsigned, 4096> bins{};
        for (std::size_t i = 0; i < control.linearSrgbRgb16.size(); i += 3)
        {
            const double y = luminance(control.linearSrgbRgb16.data() + i);
            ++bins[static_cast<std::size_t>(y * (bins.size() - 1))];
        }
        const auto medianTarget = control.linearSrgbRgb16.size() / 6;
        std::size_t medianBin = 0;
        for (std::size_t count = bins[0]; count < medianTarget;)
            count += bins[++medianBin];
        const double median = static_cast<double>(medianBin) / (bins.size() - 1);
        const double beforeShoulder = (median / sceneWhite) * diffuseWhiteNits;
        const double afterShoulder = curve->MapToNits(median);
        Expect(median > 0.020 && median < 0.023 && beforeShoulder == afterShoulder,
               "The D500 control has unexpected midtones or the highlight shoulder changed them");
        std::cout << "D500 control median relative Y: " << median << "; before/after shoulder: "
                  << beforeShoulder << '/' << afterShoulder << " nits\n";
        SetLibRawOutOfProcessEnabled(true);
        const auto helperControl = readFixture(L"HYPERBROWSE_D500_HDR_CONTROL");
        Expect(helperControl.width == control.width && helperControl.height == control.height
                   && helperControl.linearSrgbRgb16 == control.linearSrgbRgb16,
               "The D500 RAW helper and in-process results differed");
    }

    void RunExpandedLinearRawScenario(RawHdrPilotFixture camera)
    {
        using namespace hyperbrowse::decode;
        const auto input = GetRawHdrFixtureInfo(camera);
        const bool adobeD500 = camera == RawHdrPilotFixture::AdobeD500;
        const auto root = RawHdrFixtureDirectory(input.directoryVariable);
        const auto fixture = [&](const wchar_t* name) { return hyperbrowse::browser::BuildBrowserItemFromPath(root / name); };
        Expect(IsLibRawBuildEnabled(), "RAW HDR fixture qualification requires LibRaw");
        struct RestoreHelper
        {
            bool enabled = IsLibRawOutOfProcessEnabled();
            ~RestoreHelper() { SetLibRawOutOfProcessEnabled(enabled); }
        } restore;

        SetLibRawOutOfProcessEnabled(false);
        std::wstring error;
        const auto reject = [&](const wchar_t* name, const wchar_t* reason)
        {
            const auto image = DecodeLinearRaw(fixture(name), error);
            Expect(!image && error.find(reason) != std::wstring::npos,
                   "The linear decoder did not reject " + Utf8FromWide(name) + ": " + Utf8FromWide(error));
        };
        if (camera == RawHdrPilotFixture::PentaxK5)
        {
            reject(input.fallback, L"does not support this camera");
        }

        const auto source = fixture(input.original);
        const auto original = DecodeLinearRaw(source, error);
        Expect(original && original->width == input.width && original->height == input.height,
               "Unexpected RAW HDR source crop or layout: " + Utf8FromWide(error));
        if (adobeD500)
        {
            const auto sdr = DecodeViewerFullImage(source, &error);
            Expect(sdr && sdr->Width() == input.width && sdr->Height() == input.height
                       && sdr->SourceWidth() == input.width && sdr->SourceHeight() == input.height,
                   "The Adobe DNG viewer used the embedded preview instead of the full SDR raster: " + Utf8FromWide(error));
        }
        SetLibRawOutOfProcessEnabled(true);
        {
            const auto helper = DecodeLinearRaw(source, error);
            Expect(helper && helper->width == original->width && helper->height == original->height
                       && helper->linearSrgbRgb16 == original->linearSrgbRgb16,
                   "RAW HDR helper and in-process RGB16 differ: " + Utf8FromWide(error));
        }
        const auto rotatedItem = fixture(input.rotated);
        const auto rotated = DecodeLinearRaw(rotatedItem, error);
        Expect(rotated && rotated->width == original->height && rotated->height == original->width,
               "The orientation-tagged helper decode did not rotate: " + Utf8FromWide(error));
        for (int y = 0; y < original->height; ++y)
        {
            const auto* rgb = original->linearSrgbRgb16.data() + static_cast<std::size_t>(y) * original->width * 3;
            for (int x = 0; x < original->width; ++x, rgb += 3)
            {
                const auto* target = rotated->linearSrgbRgb16.data()
                    + (static_cast<std::size_t>(x) * rotated->width + (original->height - 1 - y)) * 3;
                if (!std::equal(rgb, rgb + 3, target))
                    Expect(false, "EXIF Orientation=6 did not rotate each RAW RGB16 pixel clockwise");
            }
        }
        const auto sdr = adobeD500 ? DecodeViewerFullImage(rotatedItem, &error) : DecodeFullImage(rotatedItem, &error);
        Expect(sdr && sdr->Width() < sdr->Height(), "SDR fallback orientation disagrees with HDR: " + Utf8FromWide(error));
        if (camera != RawHdrPilotFixture::D7000)
        {
            Expect(sdr->SourceWidth() == rotated->width && sdr->SourceHeight() == rotated->height
                       && (!adobeD500 || (sdr->Width() == rotated->width && sdr->Height() == rotated->height)),
                   "SDR and HDR portrait crops differ");
        }
        std::cout << input.label << " exact RGB16 helper parity and clockwise orientation passed.\n";
    }

    void RunRawDecoderScenario()
    {
        const fs::path fixtureRoot = TestSourceDirectory() / L"fixtures" / L"raw";
        const fs::path nefPath = fixtureRoot / L"RAW_NIKON_D1.NEF";
        const fs::path nrwPath = fixtureRoot / L"RAW_NIKON_P7000.NRW";

        Expect(fs::exists(nefPath), "The NEF fixture is missing from tests/fixtures/raw");
        Expect(fs::exists(nrwPath), "The NRW fixture is missing from tests/fixtures/raw");

        const hyperbrowse::browser::BrowserItem nefItem = hyperbrowse::browser::BuildBrowserItemFromPath(nefPath);
        const hyperbrowse::browser::BrowserItem nrwItem = hyperbrowse::browser::BuildBrowserItemFromPath(nrwPath);

        Expect(hyperbrowse::decode::CanDecodeThumbnail(nefItem), "NEF fixture should be thumbnail-decodable");
        Expect(hyperbrowse::decode::CanDecodeFullImage(nefItem), "NEF fixture should be full-image decodable");
        Expect(hyperbrowse::decode::CanDecodeThumbnail(nrwItem), "NRW fixture should be thumbnail-decodable");
        Expect(hyperbrowse::decode::CanDecodeFullImage(nrwItem), "NRW fixture should be full-image decodable");

        std::wstring errorMessage;
        const auto nefThumbnail = hyperbrowse::decode::DecodeThumbnail(MakeCacheKey(nefPath, nefItem.modifiedTimestampUtc), &errorMessage);
        Expect(nefThumbnail != nullptr, std::string("LibRaw failed to decode the NEF thumbnail fixture: ") + Utf8FromWide(errorMessage));
        Expect(nefThumbnail->SourceWidth() > 0 && nefThumbnail->SourceHeight() > 0,
               "LibRaw did not surface NEF thumbnail source dimensions");

        errorMessage.clear();
        const auto nrwThumbnail = hyperbrowse::decode::DecodeThumbnail(MakeCacheKey(nrwPath, nrwItem.modifiedTimestampUtc), &errorMessage);
        Expect(nrwThumbnail != nullptr, std::string("LibRaw failed to decode the NRW thumbnail fixture: ") + Utf8FromWide(errorMessage));
        Expect(nrwThumbnail->SourceWidth() > 0 && nrwThumbnail->SourceHeight() > 0,
               "LibRaw did not surface NRW thumbnail source dimensions");

        errorMessage.clear();
        const auto nefFullImage = hyperbrowse::decode::DecodeFullImage(nefItem, &errorMessage);
        Expect(nefFullImage != nullptr, std::string("LibRaw failed to decode the NEF full-image fixture: ") + Utf8FromWide(errorMessage));
        Expect(nefFullImage->SourceWidth() > 0 && nefFullImage->SourceHeight() > 0,
               "LibRaw did not surface NEF full-image source dimensions");

        errorMessage.clear();
        const auto nrwFullImage = hyperbrowse::decode::DecodeFullImage(nrwItem, &errorMessage);
        Expect(nrwFullImage != nullptr, std::string("LibRaw failed to decode the NRW full-image fixture: ") + Utf8FromWide(errorMessage));
        Expect(nrwFullImage->SourceWidth() > 0 && nrwFullImage->SourceHeight() > 0,
               "LibRaw did not surface NRW full-image source dimensions");
        }
}
