#include "smoke_metadata.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "services/ImageMetadataService.h"
#include "services/UserMetadataStore.h"
#include "services/XmpSidecar.h"

namespace hyperbrowse::tests
{
    namespace
    {
        namespace fs = std::filesystem;

        constexpr std::chrono::seconds kSaveTimeout{10};
        constexpr wchar_t kFirstProcessPath[] = L"C:\\fixtures\\process-a.jpg";
        constexpr wchar_t kSecondProcessPath[] = L"C:\\fixtures\\process-b.jpg";

        void Expect(bool condition, const std::string& message)
        {
            if (!condition)
            {
                throw std::runtime_error(message);
            }
        }

        class UniqueHandle final
        {
        public:
            UniqueHandle() = default;
            explicit UniqueHandle(HANDLE handle) noexcept : handle_(handle) {}
            ~UniqueHandle()
            {
                if (handle_ && handle_ != INVALID_HANDLE_VALUE)
                {
                    CloseHandle(handle_);
                }
            }

            UniqueHandle(const UniqueHandle&) = delete;
            UniqueHandle& operator=(const UniqueHandle&) = delete;
            UniqueHandle(UniqueHandle&&) = delete;
            UniqueHandle& operator=(UniqueHandle&&) = delete;

            HANDLE Get() const noexcept
            {
                return handle_;
            }

            explicit operator bool() const noexcept
            {
                return handle_ && handle_ != INVALID_HANDLE_VALUE;
            }

            void Reset() noexcept
            {
                if (*this)
                {
                    CloseHandle(handle_);
                }
                handle_ = INVALID_HANDLE_VALUE;
            }

        private:
            HANDLE handle_{INVALID_HANDLE_VALUE};
        };

        fs::path SystemTempDirectory()
        {
            std::vector<wchar_t> buffer(32768);
            const DWORD length = GetTempPathW(static_cast<DWORD>(buffer.size()), buffer.data());
            Expect(length > 0 && static_cast<std::size_t>(length) < buffer.size(), "Could not resolve the metadata test temp directory");
            return fs::path(std::wstring(buffer.data(), length));
        }

        fs::path SharedProcessRoot(std::wstring_view token)
        {
            return SystemTempDirectory() / (L"HyperBrowseMetadataProcesses-" + std::wstring(token));
        }

        class TempMetadataDirectory final
        {
        public:
            explicit TempMetadataDirectory(std::wstring_view label)
            {
                static unsigned long counter = 0;
                root_ = SystemTempDirectory()
                    / (L"HyperBrowseMetadata-"
                       + std::to_wstring(GetCurrentProcessId())
                       + L"-"
                       + std::to_wstring(GetTickCount64())
                       + L"-"
                       + std::to_wstring(++counter)
                       + L"-"
                       + std::wstring(label));
                std::error_code error;
                fs::create_directories(root_, error);
                Expect(!error, "Could not create an isolated metadata test directory");
            }

            ~TempMetadataDirectory()
            {
                std::error_code error;
                fs::remove_all(root_, error);
            }

            const fs::path& Root() const noexcept
            {
                return root_;
            }

        private:
            fs::path root_;
        };

        void WriteBytes(const fs::path& path, std::string_view bytes)
        {
            UniqueHandle file(CreateFileW(
                path.c_str(),
                GENERIC_WRITE,
                0,
                nullptr,
                CREATE_ALWAYS,
                FILE_ATTRIBUTE_NORMAL,
                nullptr));
            Expect(static_cast<bool>(file), "Could not create a metadata test file");
            DWORD written = 0;
            Expect(bytes.size() <= static_cast<std::size_t>(MAXDWORD)
                       && WriteFile(file.Get(), bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) != FALSE
                       && static_cast<std::size_t>(written) == bytes.size(),
                   "Could not write a metadata test file");
        }

        std::string ReadBytes(const fs::path& path)
        {
            UniqueHandle file(CreateFileW(
                path.c_str(),
                GENERIC_READ,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL,
                nullptr));
            Expect(static_cast<bool>(file), "Could not open a metadata test file");
            LARGE_INTEGER size{};
            Expect(GetFileSizeEx(file.Get(), &size) != FALSE && size.QuadPart >= 0 && size.QuadPart <= MAXDWORD,
                   "Could not size a metadata test file");
            std::string bytes(static_cast<std::size_t>(size.QuadPart), '\0');
            DWORD read = 0;
            Expect(bytes.empty()
                       || (ReadFile(file.Get(), bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr) != FALSE
                           && static_cast<std::size_t>(read) == bytes.size()),
                   "Could not read a metadata test file");
            return bytes;
        }

        void FlushStore(services::UserMetadataStore* store, const std::string& message)
        {
            std::wstring error;
            if (!store->Flush(kSaveTimeout, &error))
            {
                std::string readableError;
                readableError.reserve(error.size());
                for (const wchar_t character : error)
                {
                    readableError.push_back(character >= 0x20 && character <= 0x7e
                        ? static_cast<char>(character)
                        : '?');
                }
                throw std::runtime_error(message + ": " + readableError);
            }
            Expect(error.empty() && store->LastSaveError().empty(), "A successful metadata save retained an error");
        }

        bool WaitForPath(const fs::path& path, DWORD timeoutMs)
        {
            const ULONGLONG deadline = GetTickCount64() + timeoutMs;
            std::error_code error;
            while (GetTickCount64() < deadline)
            {
                if (fs::exists(path, error) && !error)
                {
                    return true;
                }
                error.clear();
                Sleep(10);
            }
            return false;
        }

        void RunUnicodeAndMigrationScenario()
        {
            TempMetadataDirectory directory(L"unicode");
            const std::wstring unicodePath = L"C:\\fixtures\\日本\\café-😀.jpg";
            const std::wstring escapedPath = L"C:\\fixtures\\tab\tline\nphoto.jpg";
            {
                services::UserMetadataStore store(directory.Root().wstring());
                store.SetRating({unicodePath, escapedPath}, 5);
                store.SetTags({unicodePath}, L"café; 日本; 😀; slash\\tag");
                store.SetPicked({unicodePath}, true);
                FlushStore(&store, "Unicode metadata did not save");
            }

            const std::string bytes = ReadBytes(directory.Root() / L"user-metadata.tsv");
            Expect(bytes.starts_with("# HyperBrowse user metadata v3; encoding=utf-8\n"),
                   "Metadata did not use the versioned UTF-8 schema");
            Expect(bytes.find("caf\xC3\xA9") != std::string::npos,
                   "Metadata did not contain UTF-8 accented text");

            {
                services::UserMetadataStore reopened(directory.Root().wstring());
                const services::UserMetadataEntry unicodeEntry = reopened.EntryForPath(unicodePath);
                Expect(unicodeEntry.rating == 5
                           && unicodeEntry.tags.find(L"café") != std::wstring::npos
                           && unicodeEntry.tags.find(L"日本") != std::wstring::npos
                           && unicodeEntry.tags.find(L"😀") != std::wstring::npos
                           && unicodeEntry.tags.find(L"slash\\tag") != std::wstring::npos
                           && unicodeEntry.picked,
                       "Unicode ratings, tags, or Pick state did not survive restart");
                Expect(reopened.EntryForPath(escapedPath).rating == 5,
                       "Escaped path characters did not survive restart");
            }

            TempMetadataDirectory legacyDirectory(L"legacy");
            WriteBytes(
                legacyDirectory.Root() / L"user-metadata.tsv",
                "c:\\\\fixtures\\\\legacy.jpg\t4\told\\ttag\n");
            {
                services::UserMetadataStore legacy(legacyDirectory.Root().wstring());
                const services::UserMetadataEntry entry = legacy.EntryForPath(L"C:\\fixtures\\legacy.jpg");
                Expect(entry.rating == 4 && entry.tags == L"old\ttag",
                       "Readable legacy metadata was not migrated (rating="
                           + std::to_string(entry.rating)
                           + ", tag-length="
                           + std::to_string(entry.tags.size())
                           + ")");
                legacy.SetRating({L"C:\\fixtures\\new.jpg"}, 3);
                FlushStore(&legacy, "Migrated legacy metadata did not save");
            }
            Expect(ReadBytes(legacyDirectory.Root() / L"user-metadata.tsv").starts_with(
                       "# HyperBrowse user metadata v3; encoding=utf-8\n"),
                   "A legacy metadata update did not publish the versioned schema");
        }

        void RunPathRemappingScenario()
        {
            TempMetadataDirectory directory(L"remapping");
            services::UserMetadataStore store(directory.Root().wstring());
            const std::wstring caseSource = L"C:\\Pictures\\Photo.JPG";
            const std::wstring caseDestination = L"c:\\pictures\\photo.jpg";
            store.SetRating({caseSource}, 4);
            store.ApplyFileOperationUpdate(
                services::FileOperationType::Rename,
                {caseSource},
                {caseDestination});
            Expect(store.EntryForPath(caseDestination).rating == 4,
                   "A case-only rename erased metadata");

            const std::wstring folderSource = L"C:\\old-日本";
            const std::wstring folderDestination = L"C:\\new-日本";
            const std::wstring nestedSource = folderSource + L"\\nested\\photo.jpg";
            const std::wstring sibling = L"C:\\old-日本2\\photo.jpg";
            store.SetRating({nestedSource}, 5);
            store.SetRating({sibling}, 2);
            store.ApplyFileOperationUpdate(
                services::FileOperationType::Move,
                {folderSource},
                {folderDestination});
            const std::wstring nestedDestination = folderDestination + L"\\nested\\photo.jpg";
            Expect(store.EntryForPath(nestedSource).rating == 0
                       && store.EntryForPath(nestedDestination).rating == 5
                       && store.EntryForPath(sibling).rating == 2,
                   "Folder metadata remapping crossed a path boundary or lost a descendant");

            const std::wstring copyDestination = L"C:\\copy-日本";
            store.ApplyFileOperationUpdate(
                services::FileOperationType::Copy,
                {folderDestination},
                {copyDestination});
            const std::wstring copiedNested = copyDestination + L"\\nested\\photo.jpg";
            Expect(store.EntryForPath(nestedDestination).rating == 5
                       && store.EntryForPath(copiedNested).rating == 5,
                   "Folder-copy metadata did not retain both source and destination entries");

            store.ApplyFileOperationUpdate(
                services::FileOperationType::DeletePermanent,
                {copyDestination},
                {});
            Expect(store.EntryForPath(copiedNested).rating == 0,
                   "Folder deletion retained descendant metadata");

            std::vector<std::wstring> rehashPaths;
            rehashPaths.reserve(1024);
            for (int index = 0; index < 1024; ++index)
            {
                rehashPaths.push_back(L"C:\\rehash\\item-" + std::to_wstring(index) + L".jpg");
            }
            store.SetRating(rehashPaths, 3);
            store.ApplyFileOperationUpdate(
                services::FileOperationType::Rename,
                {rehashPaths.front()},
                {L"C:\\rehash\\renamed.jpg"});
            Expect(store.EntryForPath(rehashPaths.front()).rating == 0
                       && store.EntryForPath(L"C:\\rehash\\renamed.jpg").rating == 3,
                   "Metadata rename failed at a map-growth boundary");
            FlushStore(&store, "Remapped metadata did not save");
        }

        void RunBulkFilePathRemappingScenario()
        {
            constexpr std::size_t kFileCount = 256;
            TempMetadataDirectory directory(L"bulk-file-remapping");
            services::UserMetadataStore store(directory.Root().wstring());
            const fs::path sourceFolder = directory.Root() / L"bulk-source";
            const fs::path destinationFolder = directory.Root() / L"bulk-destination";
            fs::create_directories(sourceFolder);
            fs::create_directories(destinationFolder);

            std::vector<std::wstring> sourcePaths;
            std::vector<std::wstring> createdPaths;
            sourcePaths.reserve(kFileCount);
            createdPaths.reserve(kFileCount);
            for (std::size_t index = 0; index < kFileCount; ++index)
            {
                const std::wstring fileName = L"item-" + std::to_wstring(index) + L".jpg";
                const fs::path sourcePath = sourceFolder / fileName;
                const fs::path createdPath = destinationFolder / fileName;
                WriteBytes(sourcePath, "source");
                sourcePaths.push_back(sourcePath.wstring());
                createdPaths.push_back(createdPath.wstring());
            }

            const std::vector<std::wstring> taggedSourcePaths(sourcePaths.begin(), sourcePaths.end() - 1);
            store.SetRating(taggedSourcePaths, 4);
            store.SetTags(taggedSourcePaths, L"bulk");
            WriteBytes(createdPaths.back(), "stale destination");
            store.SetRating({createdPaths.back()}, 2);

            fs::remove(createdPaths.back());
            for (std::size_t index = 0; index < kFileCount; ++index)
            {
                fs::rename(sourcePaths[index], createdPaths[index]);
            }

            const std::vector<services::FileOperationPathState> createdPathStates =
                services::CaptureFileOperationPathStates(createdPaths);
            Expect(createdPathStates.size() == kFileCount
                       && std::all_of(createdPathStates.begin(), createdPathStates.end(), [](const auto& pathState)
                       {
                           return pathState.valid;
                       }),
                   "Bulk file move fixture did not produce destination identities");
            store.ApplyFileOperationUpdate(
                services::FileOperationType::Move,
                sourcePaths,
                createdPaths,
                createdPathStates);

            const services::UserMetadataEntry movedEntry = store.EntryForPath(createdPaths.front());
            const services::UserMetadataEntry staleEntry = store.EntryForPath(createdPaths.back());
            Expect(movedEntry.rating == 4
                       && movedEntry.tags == L"bulk"
                       && store.EntryForPath(sourcePaths.front()).rating == 0,
                   "Bulk file move did not transfer per-file metadata to the new paths");
            Expect(staleEntry.rating == 0 && staleEntry.tags.empty(),
                   "Bulk file move retained stale metadata from a destination without source metadata");
            FlushStore(&store, "Bulk file metadata remapping did not save");
        }

        void RunSaveFailureAndRetryScenario()
        {
            TempMetadataDirectory directory(L"failure");
            const fs::path metadataPath = directory.Root() / L"user-metadata.tsv";
            const std::wstring firstPath = L"C:\\fixtures\\durable.jpg";
            const std::wstring secondPath = L"C:\\fixtures\\retry.jpg";
            services::UserMetadataStore store(directory.Root().wstring());
            store.SetRating({firstPath}, 3);
            FlushStore(&store, "Initial metadata snapshot did not save");
            const std::string lastGoodBytes = ReadBytes(metadataPath);

            UniqueHandle replacementBlocker(CreateFileW(
                metadataPath.c_str(),
                GENERIC_READ,
                FILE_SHARE_READ,
                nullptr,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL,
                nullptr));
            Expect(static_cast<bool>(replacementBlocker), "Could not block metadata replacement for failure coverage");
            store.SetRating({secondPath}, 4);
            std::wstring saveError;
            Expect(!store.Flush(kSaveTimeout, &saveError)
                       && !saveError.empty()
                       && !store.LastSaveError().empty(),
                   "A failed metadata replacement was acknowledged as durable");
            Expect(ReadBytes(metadataPath) == lastGoodBytes,
                   "A failed metadata replacement changed the last good file");

            replacementBlocker.Reset();
            {
                services::UserMetadataStore lastGood(directory.Root().wstring());
                Expect(lastGood.EntryForPath(firstPath).rating == 3
                           && lastGood.EntryForPath(secondPath).rating == 0,
                       "A failed metadata replacement leaked into the durable snapshot");
            }

            store.SetTags({secondPath}, L"retry");
            FlushStore(&store, "A later metadata edit did not retry retained dirty changes");
            {
                services::UserMetadataStore reopened(directory.Root().wstring());
                const services::UserMetadataEntry retried = reopened.EntryForPath(secondPath);
                Expect(reopened.EntryForPath(firstPath).rating == 3
                           && retried.rating == 4
                           && retried.tags == L"retry",
                       "Retained dirty metadata did not survive a successful retry");
            }

            for (int index = 0; index < 20; ++index)
            {
                services::UserMetadataStore cycle(directory.Root().wstring());
                cycle.SetRating({L"C:\\fixtures\\cycle.jpg"}, (index % 5) + 1);
                FlushStore(&cycle, "Repeated metadata create/save/destroy failed");
            }
        }

        std::wstring CurrentExecutablePath()
        {
            std::vector<wchar_t> path(32768);
            const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
            Expect(length > 0 && static_cast<std::size_t>(length) < path.size(), "Could not resolve the metadata test executable");
            return std::wstring(path.data(), length);
        }

        UniqueHandle LaunchMetadataChild(std::wstring_view token, int childIndex)
        {
            std::wstring commandLine = L"\"" + CurrentExecutablePath() + L"\" --user-metadata-child ";
            commandLine.append(token);
            commandLine.push_back(L' ');
            commandLine.append(std::to_wstring(childIndex));
            std::vector<wchar_t> mutableCommandLine(commandLine.begin(), commandLine.end());
            mutableCommandLine.push_back(L'\0');

            STARTUPINFOW startupInfo{sizeof(startupInfo)};
            PROCESS_INFORMATION processInfo{};
            const BOOL created = CreateProcessW(
                nullptr,
                mutableCommandLine.data(),
                nullptr,
                nullptr,
                FALSE,
                CREATE_NO_WINDOW,
                nullptr,
                nullptr,
                &startupInfo,
                &processInfo);
            Expect(created != FALSE, "Could not launch an independent metadata writer process");
            CloseHandle(processInfo.hThread);
            return UniqueHandle(processInfo.hProcess);
        }

        void RunIndependentProcessScenario()
        {
            const std::wstring token = std::to_wstring(GetCurrentProcessId())
                + L"-"
                + std::to_wstring(GetTickCount64());
            const fs::path root = SharedProcessRoot(token);
            std::error_code error;
            fs::create_directories(root, error);
            Expect(!error, "Could not create the cross-process metadata directory");

            {
                services::UserMetadataStore seed(root.wstring());
                seed.SetTags({L"C:\\fixtures\\seed.jpg"}, L"seed");
                FlushStore(&seed, "Could not seed cross-process metadata");
            }

            UniqueHandle first = LaunchMetadataChild(token, 1);
            UniqueHandle second = LaunchMetadataChild(token, 2);
            Expect(WaitForPath(root / L"ready-1", 10000)
                       && WaitForPath(root / L"ready-2", 10000),
                   "Independent metadata writers did not load the common snapshot");
            WriteBytes(root / L"go", "go");

            const HANDLE processes[]{first.Get(), second.Get()};
            Expect(WaitForMultipleObjects(2, processes, TRUE, 15000) == WAIT_OBJECT_0,
                   "Independent metadata writers did not finish");
            DWORD firstExit = 1;
            DWORD secondExit = 1;
            Expect(GetExitCodeProcess(first.Get(), &firstExit) != FALSE
                       && GetExitCodeProcess(second.Get(), &secondExit) != FALSE
                       && firstExit == 0
                       && secondExit == 0,
                   "An independent metadata writer failed");

            {
                services::UserMetadataStore merged(root.wstring());
                Expect(merged.EntryForPath(kFirstProcessPath).rating == 4
                           && merged.EntryForPath(kSecondProcessPath).rating == 5
                           && merged.EntryForPath(L"C:\\fixtures\\seed.jpg").tags == L"seed",
                       "Independent metadata writers overwrote each other's changes");
            }
            fs::remove_all(root, error);
        }
    }

    bool IsUserMetadataChildScenario(int argc, char* argv[]) noexcept
    {
        return argc >= 4 && std::string_view(argv[1]) == "--user-metadata-child";
    }

    int RunUserMetadataChildScenario(int argc, char* argv[])
    {
        if (!IsUserMetadataChildScenario(argc, argv))
        {
            return 2;
        }
        try
        {
            std::wstring token;
            for (const char* cursor = argv[2]; *cursor != '\0'; ++cursor)
            {
                token.push_back(static_cast<wchar_t>(static_cast<unsigned char>(*cursor)));
            }
            const int childIndex = std::stoi(argv[3]);
            const fs::path root = SharedProcessRoot(token);
            std::error_code error;
            fs::create_directories(root, error);
            Expect(!error, "Child could not create its metadata directory");

            services::UserMetadataStore store(root.wstring());
            (void)store.EntryForPath(L"C:\\fixtures\\seed.jpg");
            WriteBytes(root / (L"ready-" + std::to_wstring(childIndex)), "ready");
            Expect(WaitForPath(root / L"go", 10000), "Child did not receive the metadata write signal");
            if (childIndex == 1)
            {
                store.SetRating({kFirstProcessPath}, 4);
            }
            else
            {
                store.SetRating({kSecondProcessPath}, 5);
            }
            FlushStore(&store, "Child metadata save failed");
            return 0;
        }
        catch (...)
        {
            return 1;
        }
    }

    void RunXmpSidecarCodecScenario()
    {
        TempMetadataDirectory directory(L"xmp-sidecar");
        const fs::path rawPath = directory.Root() / L"DSC_1234.NEF";
        const fs::path sidecarPath = directory.Root() / L"DSC_1234.xmp";
        WriteBytes(rawPath, "not a decoded RAW image");
        WriteBytes(
            sidecarPath,
            R"xml(<?xml version="1.0" encoding="UTF-8"?>
<x:xmpmeta xmlns:x="adobe:ns:meta/">
  <r:RDF xmlns:r="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
    <r:Description r:about=""
      xmlns:ad="http://ns.adobe.com/xap/1.0/"
      xmlns:d="http://purl.org/dc/elements/1.1/"
      xmlns:custom="urn:hyperbrowse:test"
      ad:Rating="0"
      ad:Label="Blue">
      <d:subject><r:Bag><r:li>Mountains</r:li><r:li>blue hour</r:li></r:Bag></d:subject>
      <d:title><r:Alt><r:li xml:lang="x-default">Night scene</r:li><r:li xml:lang="fr">Nuit</r:li></r:Alt></d:title>
      <d:description><r:Alt><r:li xml:lang="x-default"></r:li></r:Alt></d:description>
      <d:creator><r:Seq><r:li>Photographer</r:li></r:Seq></d:creator>
      <d:rights><r:Alt><r:li xml:lang="x-default">Copyright 2026</r:li></r:Alt></d:rights>
      <custom:Marker>KeepMe</custom:Marker>
    </r:Description>
  </r:RDF>
</x:xmpmeta>)xml");

        Expect(services::IsXmpSidecarSupportedImagePath(rawPath.wstring()),
               "NEF files were not recognized for XMP sidecars");
        Expect(services::XmpSidecarPathForImage(rawPath.wstring()) == sidecarPath.wstring(),
               "The sidecar path did not use the sibling basename.xmp convention");
        Expect(services::ReadXmpSidecarForImagePath((directory.Root() / L"missing.NRW").wstring()).status
                   == services::XmpSidecarReadStatus::NotFound,
               "A missing sidecar did not produce the not-found status");
        Expect(services::ReadXmpSidecarForImagePath((directory.Root() / L"image.jpg").wstring()).status
                   == services::XmpSidecarReadStatus::NotApplicable,
               "Non-NEF/NRW images were treated as sidecar-backed");

        const services::XmpSidecarReadResult parsed =
            services::ReadXmpSidecarForImagePath(rawPath.wstring());
        Expect(parsed.status == services::XmpSidecarReadStatus::Loaded
                   && parsed.metadata.rating == 0
                   && parsed.metadata.label == L"Blue"
                   && parsed.metadata.keywords == std::vector<std::wstring>{L"Mountains", L"blue hour"}
                   && parsed.metadata.title == L"Night scene"
                   && parsed.metadata.description == L""
                   && parsed.metadata.creator == L"Photographer"
                   && parsed.metadata.copyright == L"Copyright 2026",
               "The XMP codec did not read namespace-qualified fields and explicit empty/zero values");

        browser::BrowserItem item{};
        item.filePath = rawPath.wstring();
        const std::shared_ptr<const services::ImageMetadata> merged =
            services::ExtractImageMetadata(item);
        Expect(merged
                   && merged->xmpSidecarChecked
                   && merged->xmpSidecarPresent
                   && merged->xmpSidecar.rating == 0
                   && merged->title == L"Night scene"
                   && merged->author == L"Photographer"
                   && merged->keywords == L"Mountains; blue hour"
                   && merged->comment.empty()
                   && merged->copyright == L"Copyright 2026"
                   && merged->hasXmp,
               "The metadata pipeline did not merge XMP sidecar values into image metadata");

        services::XmpSidecarUpdate update;
        update.rating.update = true;
        update.rating.value = 5;
        update.keywords.update = true;
        update.keywords.value = std::vector<std::wstring>{L"New, keyword", L"日本"};
        std::wstring errorMessage;
        const bool updateSucceeded =
            services::UpdateXmpSidecarForImagePath(rawPath.wstring(), update, &errorMessage);
        std::string readableError;
        for (const wchar_t character : errorMessage)
        {
            readableError.push_back(character >= 0x20 && character <= 0x7e
                ? static_cast<char>(character)
                : '?');
        }
        Expect(updateSucceeded,
               "The XMP writer failed to update an existing sidecar: " + readableError);

        const services::XmpSidecarReadResult roundTrip =
            services::ReadXmpSidecarForImagePath(rawPath.wstring());
        Expect(roundTrip.status == services::XmpSidecarReadStatus::Loaded
                   && roundTrip.metadata.rating == 5
                   && roundTrip.metadata.keywords == update.keywords.value
                   && roundTrip.metadata.label == L"Blue"
                   && roundTrip.metadata.title == L"Night scene"
                   && roundTrip.metadata.description == L""
                   && ReadBytes(sidecarPath).find("KeepMe") != std::string::npos,
               "The XMP writer lost unrelated known or unknown sidecar properties");

        const fs::path rejectedRawPath = directory.Root() / L"Rejected.NRW";
        WriteBytes(rejectedRawPath, "not a decoded RAW image");
        services::XmpSidecarUpdate rejectUpdate;
        rejectUpdate.rating.update = true;
        rejectUpdate.rating.value = -1;
        rejectUpdate.title.update = true;
        rejectUpdate.title.value = L"";
        Expect(services::UpdateXmpSidecarForImagePath(rejectedRawPath.wstring(), rejectUpdate, &errorMessage),
               "The XMP writer could not create a sidecar for a new NRW image");
        const services::XmpSidecarReadResult created =
            services::ReadXmpSidecarForImagePath(rejectedRawPath.wstring());
        Expect(created.status == services::XmpSidecarReadStatus::Loaded
                   && created.metadata.rating == -1
                   && created.metadata.title == L"",
               "The XMP writer did not preserve reject and explicit-empty values");

        const fs::path malformedRawPath = directory.Root() / L"Malformed.NEF";
        const fs::path malformedSidecarPath = directory.Root() / L"Malformed.xmp";
        WriteBytes(malformedRawPath, "not a decoded RAW image");
        const std::string malformedXml = "<x:xmpmeta><";
        WriteBytes(malformedSidecarPath, malformedXml);
        services::XmpSidecarUpdate malformedUpdate;
        malformedUpdate.label.update = true;
        malformedUpdate.label.value = L"Red";
        Expect(!services::UpdateXmpSidecarForImagePath(
                   malformedRawPath.wstring(), malformedUpdate, &errorMessage)
                   && !errorMessage.empty()
                   && ReadBytes(malformedSidecarPath) == malformedXml,
               "A malformed sidecar was overwritten instead of being reported and preserved");

        const fs::path missingRawPath = directory.Root() / L"Missing.NEF";
        services::XmpSidecarUpdate missingUpdate;
        missingUpdate.rating.update = true;
        missingUpdate.rating.value = 3;
        errorMessage.clear();
        Expect(!services::UpdateXmpSidecarForImagePath(
                   missingRawPath.wstring(), missingUpdate, &errorMessage)
                   && !errorMessage.empty()
                   && !fs::exists(services::XmpSidecarPathForImage(missingRawPath.wstring())),
               "The XMP writer created a sidecar without a source RAW image");

        const fs::path dtdRawPath = directory.Root() / L"Dtd.NEF";
        WriteBytes(dtdRawPath, "not a decoded RAW image");
        WriteBytes(
            directory.Root() / L"Dtd.xmp",
            R"xml(<!DOCTYPE x:xmpmeta [<!ENTITY unsafe "resolved">]>
<x:xmpmeta xmlns:x="adobe:ns:meta/"/>)xml");
        Expect(services::ReadXmpSidecarForImagePath(dtdRawPath.wstring()).status
                   == services::XmpSidecarReadStatus::Failed,
               "The XMP parser accepted a DTD despite external entity resolution being disabled");

        std::atomic_uint32_t extractionCount{0};
        services::ImageMetadataService metadataService(
            1,
            4,
            util::ResourceProfile::Conservative,
            [&](const browser::BrowserItem&, std::wstring*)
            {
                extractionCount.fetch_add(1, std::memory_order_relaxed);
                return std::make_shared<const services::ImageMetadata>();
            });
        const browser::BrowserItem cacheItem = item;
        metadataService.Schedule(1, services::MetadataWorkItem{0, cacheItem, 0});
        const ULONGLONG firstDeadline = GetTickCount64() + 5000;
        while (metadataService.CacheEntryCount() == 0 && GetTickCount64() < firstDeadline)
        {
            Sleep(1);
        }
        Expect(metadataService.CacheEntryCount() == 1
                   && metadataService.FindCachedMetadata(cacheItem) != nullptr,
               "The metadata cache did not retain the first extraction");
        metadataService.InvalidateFilePaths({sidecarPath.wstring()});
        Expect(metadataService.CacheEntryCount() == 0,
               "Changing an XMP sidecar did not invalidate its NEF metadata cache entry");
        metadataService.Schedule(1, services::MetadataWorkItem{0, cacheItem, 0});
        const ULONGLONG secondDeadline = GetTickCount64() + 5000;
        while (extractionCount.load(std::memory_order_relaxed) < 2
               && GetTickCount64() < secondDeadline)
        {
            Sleep(1);
        }
        Expect(extractionCount.load(std::memory_order_relaxed) == 2,
               "The metadata cache did not re-extract after XMP sidecar invalidation");
    }

    void RunXmpUserMetadataScenario()
    {
        TempMetadataDirectory directory(L"xmp-user-metadata");
        const fs::path overrideJpegPath = directory.Root() / L"Override.jpg";
        const fs::path fallbackJpegPath = directory.Root() / L"Fallback.jpg";
        const fs::path overrideRawPath = directory.Root() / L"Override.NEF";
        const fs::path fallbackRawPath = directory.Root() / L"Fallback.NEF";
        const fs::path metadataPath = directory.Root() / L"user-metadata.tsv";

        {
            services::UserMetadataStore seed(directory.Root().wstring());
            seed.SetRating({overrideJpegPath.wstring()}, 4);
            seed.SetTags({overrideJpegPath.wstring()}, L"app-tag");
            seed.SetRating({fallbackJpegPath.wstring()}, 3);
            seed.SetTags({fallbackJpegPath.wstring()}, L"fallback-tag");
            FlushStore(&seed, "XMP precedence fixture metadata did not save");
        }

        std::string seededMetadata = ReadBytes(metadataPath);
        for (const auto& [sourceLeaf, rawLeaf] : {
                 std::pair<std::string_view, std::string_view>{"override.jpg", "override.nef"},
                 std::pair<std::string_view, std::string_view>{"fallback.jpg", "fallback.nef"}})
        {
            const std::size_t position = seededMetadata.find(sourceLeaf);
            Expect(position != std::string::npos, "Could not locate a seeded app-metadata path");
            seededMetadata.replace(position, sourceLeaf.size(), rawLeaf);
        }
        WriteBytes(metadataPath, seededMetadata);
        WriteBytes(overrideRawPath, "RAW fixture");
        WriteBytes(fallbackRawPath, "RAW fixture");

        const fs::path overrideSidecarPath =
            services::XmpSidecarPathForImage(overrideRawPath.wstring());
        const fs::path fallbackSidecarPath =
            services::XmpSidecarPathForImage(fallbackRawPath.wstring());
        WriteBytes(
            overrideSidecarPath,
            R"xml(<?xml version="1.0" encoding="UTF-8"?>
<x:xmpmeta xmlns:x="adobe:ns:meta/">
  <r:RDF xmlns:r="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
    <r:Description r:about=""
      xmlns:ad="http://ns.adobe.com/xap/1.0/"
      xmlns:d="http://purl.org/dc/elements/1.1/"
      ad:Rating="0" ad:Label="Blue">
      <d:subject><r:Bag/></d:subject>
    </r:Description>
  </r:RDF>
</x:xmpmeta>)xml");
        WriteBytes(
            fallbackSidecarPath,
            R"xml(<?xml version="1.0" encoding="UTF-8"?>
<x:xmpmeta xmlns:x="adobe:ns:meta/">
  <r:RDF xmlns:r="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
    <r:Description r:about=""
      xmlns:ad="http://ns.adobe.com/xap/1.0/"
      ad:Label="Green"/>
  </r:RDF>
</x:xmpmeta>)xml");

        {
            services::UserMetadataStore store(directory.Root().wstring());
            const services::UserMetadataEntry initialOverride =
                store.EntryForPath(overrideRawPath.wstring());
            Expect(initialOverride.rating == 4 && initialOverride.tags == L"app-tag",
                   "App metadata was unavailable before its asynchronous sidecar read completed");

            services::UserMetadataEntry overrideEntry;
            services::UserMetadataEntry fallbackEntry;
            const ULONGLONG deadline = GetTickCount64() + 5000;
            do
            {
                overrideEntry = store.EntryForPath(overrideRawPath.wstring());
                fallbackEntry = store.EntryForPath(fallbackRawPath.wstring());
                if (overrideEntry.rating == 0
                    && overrideEntry.tags.empty()
                    && overrideEntry.colorLabel == L"Blue"
                    && fallbackEntry.rating == 3
                    && fallbackEntry.tags == L"fallback-tag"
                    && fallbackEntry.colorLabel == L"Green")
                {
                    break;
                }
                Sleep(5);
            } while (GetTickCount64() < deadline);
            Expect(overrideEntry.rating == 0
                       && overrideEntry.tags.empty()
                       && overrideEntry.colorLabel == L"Blue"
                       && fallbackEntry.rating == 3
                       && fallbackEntry.tags == L"fallback-tag"
                       && fallbackEntry.colorLabel == L"Green",
                   "Sidecar zero/empty values did not override app metadata or omitted fields did not fall back");

            services::XmpSidecarUpdate descriptiveUpdate;
            descriptiveUpdate.label.update = true;
            descriptiveUpdate.label.value = L"Purple";
            descriptiveUpdate.title.update = true;
            descriptiveUpdate.title.value = L"";
            descriptiveUpdate.description.update = true;
            descriptiveUpdate.description.value = L"Night scene";
            descriptiveUpdate.creator.update = true;
            descriptiveUpdate.creator.value = L"Photographer";
            descriptiveUpdate.copyright.update = true;
            descriptiveUpdate.copyright.value = L"Copyright 2026";
            store.SetXmpSidecarFields({overrideRawPath.wstring()}, descriptiveUpdate);
            std::wstring xmpError;
            Expect(store.FlushXmpSidecarWork(kSaveTimeout, &xmpError),
                   "Asynchronous XMP field editing failed");
            const services::XmpSidecarReadResult edited =
                services::ReadXmpSidecarForImagePath(overrideRawPath.wstring());
            Expect(edited.status == services::XmpSidecarReadStatus::Loaded
                       && edited.metadata.label == L"Purple"
                       && edited.metadata.title == L""
                       && edited.metadata.description == L"Night scene"
                       && edited.metadata.creator == L"Photographer"
                       && edited.metadata.copyright == L"Copyright 2026",
                   "Asynchronous XMP field editing lost color-label or descriptive metadata");

            store.BackfillXmpSidecars({overrideRawPath.wstring(), fallbackRawPath.wstring()});
            Expect(store.FlushXmpSidecarWork(kSaveTimeout, &xmpError),
                   "XMP backfill failed");
            const services::XmpSidecarReadResult preserved =
                services::ReadXmpSidecarForImagePath(overrideRawPath.wstring());
            const services::XmpSidecarReadResult backfilled =
                services::ReadXmpSidecarForImagePath(fallbackRawPath.wstring());
            Expect(preserved.metadata.rating == 0
                       && preserved.metadata.keywords == std::vector<std::wstring>{}
                       && backfilled.metadata.rating == 3
                       && backfilled.metadata.keywords == std::vector<std::wstring>{L"fallback-tag"}
                       && backfilled.metadata.label == L"Green",
                   "XMP backfill overwrote present values or failed to fill missing app metadata");

            store.SetRating({overrideRawPath.wstring()}, -1);
            store.SetTags({overrideRawPath.wstring()}, L"new-tag; another-tag");
            const std::string sidecarBeforePick = ReadBytes(fallbackSidecarPath);
            store.SetPicked({fallbackRawPath.wstring()}, true);
            FlushStore(&store, "XMP-backed ratings, tags, or local Pick state did not save");
            const services::XmpSidecarReadResult updated =
                services::ReadXmpSidecarForImagePath(overrideRawPath.wstring());
            Expect(updated.metadata.rating == -1,
                   "SetRating did not write the reject rating to XMP");
            Expect(updated.metadata.keywords == std::vector<std::wstring>{L"another-tag", L"new-tag"},
                   "SetTags did not write normalized keywords to XMP");
            Expect(ReadBytes(fallbackSidecarPath) == sidecarBeforePick,
                   "The local-only Pick changed an XMP sidecar");
        }

        {
            services::UserMetadataStore reopened(directory.Root().wstring());
            const services::UserMetadataEntry picked =
                reopened.EntryForPath(fallbackRawPath.wstring());
            Expect(picked.picked && picked.rating == 3 && picked.tags == L"fallback-tag",
                   "Pick did not persist locally across store restart");
        }

        Expect(!browser::IsSupportedImageExtension(L".xmp"),
               "XMP sidecars were counted as supported browser images");
    }

    void RunXmpSidecarWriteFailureScenario()
    {
        TempMetadataDirectory directory(L"xmp-write-failure");
        const fs::path rawPath = directory.Root() / L"Malformed.NEF";
        const fs::path sidecarPath = directory.Root() / L"Malformed.xmp";
        const std::string malformedXml = "<x:xmpmeta><";
        WriteBytes(rawPath, "RAW fixture");
        WriteBytes(sidecarPath, malformedXml);

        services::UserMetadataStore store(directory.Root().wstring());
        services::XmpSidecarUpdate update;
        update.label.update = true;
        update.label.value = L"Red";
        store.SetXmpSidecarFields({rawPath.wstring()}, update);
        std::wstring errorMessage;
        Expect(!store.FlushXmpSidecarWork(kSaveTimeout, &errorMessage)
                   && !errorMessage.empty()
                   && ReadBytes(sidecarPath) == malformedXml,
               "A failed asynchronous XMP write was not surfaced or it damaged the malformed sidecar");
    }

    void RunXmpSidecarFileOperationScenario()
    {
        TempMetadataDirectory directory(L"xmp-file-operations");
        services::UserMetadataStore store(directory.Root().wstring());
        const fs::path sourceRawPath = directory.Root() / L"Source.NEF";
        const fs::path copiedRawPath = directory.Root() / L"Copied.NEF";
        const fs::path conflictRawPath = directory.Root() / L"Conflict.NEF";
        const fs::path movedSourceRawPath = directory.Root() / L"MoveSource.NRW";
        const fs::path movedRawPath = directory.Root() / L"Moved.NRW";
        const fs::path renamedSourceRawPath = directory.Root() / L"RenameSource.NEF";
        const fs::path renamedRawPath = directory.Root() / L"Renamed.NEF";
        const fs::path deletedRawPath = directory.Root() / L"Deleted.NRW";
        const std::string sourceSidecarBytes = "<xmp>source</xmp>";

        WriteBytes(sourceRawPath, "RAW fixture");
        WriteBytes(services::XmpSidecarPathForImage(sourceRawPath.wstring()), sourceSidecarBytes);
        WriteBytes(copiedRawPath, "RAW fixture");
        store.ApplyFileOperationUpdate(
            services::FileOperationType::Copy,
            {sourceRawPath.wstring()},
            {copiedRawPath.wstring()},
            services::CaptureFileOperationPathStates({copiedRawPath.wstring()}));
        std::wstring xmpError;
        Expect(store.FlushXmpSidecarWork(kSaveTimeout, &xmpError)
                   && ReadBytes(services::XmpSidecarPathForImage(copiedRawPath.wstring())) == sourceSidecarBytes
                   && fs::exists(services::XmpSidecarPathForImage(sourceRawPath.wstring())),
               "Copying a RAW image did not copy its XMP sidecar while retaining the source");

        WriteBytes(conflictRawPath, "RAW fixture");
        const fs::path conflictSidecarPath =
            services::XmpSidecarPathForImage(conflictRawPath.wstring());
        const std::string preservedSidecarBytes = "<xmp>preserve destination</xmp>";
        WriteBytes(conflictSidecarPath, preservedSidecarBytes);
        store.ApplyFileOperationUpdate(
            services::FileOperationType::Copy,
            {sourceRawPath.wstring()},
            {conflictRawPath.wstring()},
            services::CaptureFileOperationPathStates({conflictRawPath.wstring()}),
            services::FileConflictPolicy::PromptShell);
        Expect(!store.FlushXmpSidecarWork(kSaveTimeout, &xmpError)
                   && !xmpError.empty()
                   && ReadBytes(conflictSidecarPath) == preservedSidecarBytes,
               "A sidecar conflict overwrote the destination without an explicit overwrite policy");

        store.ApplyFileOperationUpdate(
            services::FileOperationType::Copy,
            {sourceRawPath.wstring()},
            {conflictRawPath.wstring()},
            services::CaptureFileOperationPathStates({conflictRawPath.wstring()}),
            services::FileConflictPolicy::OverwriteExisting);
        Expect(store.FlushXmpSidecarWork(kSaveTimeout, &xmpError)
                   && ReadBytes(conflictSidecarPath) == sourceSidecarBytes,
               "An explicit overwrite policy did not replace the destination sidecar");

        WriteBytes(movedSourceRawPath, "RAW fixture");
        WriteBytes(services::XmpSidecarPathForImage(movedSourceRawPath.wstring()), sourceSidecarBytes);
        fs::rename(movedSourceRawPath, movedRawPath);
        store.ApplyFileOperationUpdate(
            services::FileOperationType::Move,
            {movedSourceRawPath.wstring()},
            {movedRawPath.wstring()},
            services::CaptureFileOperationPathStates({movedRawPath.wstring()}));
        Expect(store.FlushXmpSidecarWork(kSaveTimeout, &xmpError)
                   && !fs::exists(services::XmpSidecarPathForImage(movedSourceRawPath.wstring()))
                   && ReadBytes(services::XmpSidecarPathForImage(movedRawPath.wstring())) == sourceSidecarBytes,
               "Moving a RAW image did not move its XMP sidecar");

        WriteBytes(renamedSourceRawPath, "RAW fixture");
        WriteBytes(services::XmpSidecarPathForImage(renamedSourceRawPath.wstring()), sourceSidecarBytes);
        fs::rename(renamedSourceRawPath, renamedRawPath);
        store.ApplyFileOperationUpdate(
            services::FileOperationType::Rename,
            {renamedSourceRawPath.wstring()},
            {renamedRawPath.wstring()},
            services::CaptureFileOperationPathStates({renamedRawPath.wstring()}));
        Expect(store.FlushXmpSidecarWork(kSaveTimeout, &xmpError)
                   && !fs::exists(services::XmpSidecarPathForImage(renamedSourceRawPath.wstring()))
                   && ReadBytes(services::XmpSidecarPathForImage(renamedRawPath.wstring())) == sourceSidecarBytes,
               "Renaming a RAW image did not rename its XMP sidecar");

        WriteBytes(deletedRawPath, "RAW fixture");
        const fs::path deletedSidecarPath =
            services::XmpSidecarPathForImage(deletedRawPath.wstring());
        WriteBytes(deletedSidecarPath, sourceSidecarBytes);
        fs::remove(deletedRawPath);
        store.ApplyFileOperationUpdate(
            services::FileOperationType::DeletePermanent,
            {deletedRawPath.wstring()},
            {});
        Expect(store.FlushXmpSidecarWork(kSaveTimeout, &xmpError)
                   && !fs::exists(deletedSidecarPath),
               "Deleting a RAW image did not delete its XMP sidecar");
    }

    void RunUserMetadataScenarios()
    {
        RunXmpSidecarCodecScenario();
        RunXmpUserMetadataScenario();
        RunXmpSidecarWriteFailureScenario();
        RunXmpSidecarFileOperationScenario();
        RunUnicodeAndMigrationScenario();
        RunPathRemappingScenario();
        RunBulkFilePathRemappingScenario();
        RunSaveFailureAndRetryScenario();
        RunIndependentProcessScenario();
    }
}
