#include "ui/PairedRawJpegResolver.h"

#include <algorithm>
#include <filesystem>
#include <unordered_map>
#include <unordered_set>

#include "decode/ImageDecoder.h"
#include "util/PathUtils.h"
#include "util/StringConvert.h"

namespace hyperbrowse::ui
{
    namespace
    {
        namespace fs = std::filesystem;

        bool IsJpegFileType(std::wstring_view fileType)
        {
            return util::EqualsIgnoreCaseOrdinal(fileType, L"jpg")
                || util::EqualsIgnoreCaseOrdinal(fileType, L"jpeg")
                || util::EqualsIgnoreCaseOrdinal(fileType, L".jpg")
                || util::EqualsIgnoreCaseOrdinal(fileType, L".jpeg");
        }

        std::wstring PairKey(const browser::BrowserItem& item)
        {
            const fs::path itemPath(item.filePath);
            return util::NormalizePathForComparison(itemPath.parent_path().wstring())
                + L'\0'
                + util::NormalizePathForComparison(itemPath.stem().wstring());
        }
    }

    browser::BrowserItem PairedRawJpegResolver::Resolve(
        const browser::BrowserItem& item,
        const std::vector<browser::BrowserItem>& candidates,
        browser::RawJpegDisplayPreference preference,
        const FolderPathEquals& folderPathEquals)
    {
        const bool itemIsRaw = decode::IsRawFileType(item.fileType);
        const bool itemIsJpeg = IsJpegFileType(item.fileType);
        if (!itemIsRaw && !itemIsJpeg)
        {
            return item;
        }

        const bool preferRaw = preference == browser::RawJpegDisplayPreference::Raw;
        if ((preferRaw && itemIsRaw) || (!preferRaw && itemIsJpeg))
        {
            return item;
        }

        const fs::path itemPath(item.filePath);
        const std::wstring itemParent = itemPath.parent_path().wstring();
        const std::wstring itemStem = itemPath.stem().wstring();
        for (const browser::BrowserItem& candidate : candidates)
        {
            if (browser::FilePathsEqual(candidate.filePath, item.filePath))
            {
                continue;
            }

            const fs::path candidatePath(candidate.filePath);
            if (!folderPathEquals(candidatePath.parent_path().wstring(), itemParent)
                || !util::EqualsIgnoreCaseOrdinal(candidatePath.stem().wstring(), itemStem))
            {
                continue;
            }

            if (preferRaw && decode::IsRawFileType(candidate.fileType))
            {
                return candidate;
            }
            if (!preferRaw && IsJpegFileType(candidate.fileType))
            {
                return candidate;
            }
        }

        return item;
    }

    std::vector<browser::BrowserItem> PairedRawJpegResolver::ResolveItems(
        std::vector<browser::BrowserItem> items,
        const std::vector<browser::BrowserItem>& candidates,
        browser::RawJpegDisplayPreference preference,
        const FolderPathEquals& folderPathEquals)
    {
        std::unordered_map<std::wstring, const browser::BrowserItem*> rawCandidates;
        std::unordered_map<std::wstring, const browser::BrowserItem*> jpegCandidates;
        rawCandidates.reserve(candidates.size());
        jpegCandidates.reserve(candidates.size());
        for (const browser::BrowserItem& candidate : candidates)
        {
            if (decode::IsRawFileType(candidate.fileType))
            {
                rawCandidates.emplace(PairKey(candidate), &candidate);
            }
            else if (IsJpegFileType(candidate.fileType))
            {
                jpegCandidates.emplace(PairKey(candidate), &candidate);
            }
        }

        const auto& preferredCandidates = preference == browser::RawJpegDisplayPreference::Raw
            ? rawCandidates
            : jpegCandidates;
        for (browser::BrowserItem& item : items)
        {
            const bool itemIsRaw = decode::IsRawFileType(item.fileType);
            const bool itemIsJpeg = IsJpegFileType(item.fileType);
            if ((preference == browser::RawJpegDisplayPreference::Raw && !itemIsJpeg)
                || (preference == browser::RawJpegDisplayPreference::Jpeg && !itemIsRaw))
            {
                continue;
            }

            const auto candidate = preferredCandidates.find(PairKey(item));
            if (candidate != preferredCandidates.end()
                && !browser::FilePathsEqual(candidate->second->filePath, item.filePath))
            {
                const fs::path itemPath(item.filePath);
                const fs::path candidatePath(candidate->second->filePath);
                if (folderPathEquals(itemPath.parent_path().wstring(), candidatePath.parent_path().wstring()))
                {
                    item = *candidate->second;
                }
            }
        }

        return items;
    }

    std::vector<std::wstring> PairedRawJpegResolver::ExpandPaths(
        const std::vector<std::wstring>& paths,
        const std::vector<browser::BrowserItem>& candidates,
        const FolderPathEquals& folderPathEquals)
    {
        struct PairCandidates
        {
            std::vector<const browser::BrowserItem*> raw;
            std::vector<const browser::BrowserItem*> jpeg;
        };

        std::vector<std::wstring> expandedPaths = paths;
        std::unordered_map<std::wstring, const browser::BrowserItem*> candidatesByPath;
        std::unordered_map<std::wstring, PairCandidates> candidatesByPair;
        candidatesByPath.reserve(candidates.size());
        candidatesByPair.reserve(candidates.size());
        for (const browser::BrowserItem& candidate : candidates)
        {
            candidatesByPath.try_emplace(
                util::NormalizePathForComparison(candidate.filePath),
                &candidate);

            if (decode::IsRawFileType(candidate.fileType))
            {
                candidatesByPair[PairKey(candidate)].raw.push_back(&candidate);
            }
            if (IsJpegFileType(candidate.fileType))
            {
                candidatesByPair[PairKey(candidate)].jpeg.push_back(&candidate);
            }
        }

        std::unordered_set<std::wstring> expandedPathKeys;
        expandedPathKeys.reserve(paths.size() + candidates.size());
        for (const std::wstring& path : paths)
        {
            expandedPathKeys.insert(util::NormalizePathForComparison(path));
        }

        for (const std::wstring& selectedPath : paths)
        {
            const auto selectedItem = candidatesByPath.find(util::NormalizePathForComparison(selectedPath));
            if (selectedItem == candidatesByPath.end())
            {
                continue;
            }

            const browser::BrowserItem& item = *selectedItem->second;
            const bool selectedIsRaw = decode::IsRawFileType(item.fileType);
            const bool selectedIsJpeg = IsJpegFileType(item.fileType);
            if (!selectedIsRaw && !selectedIsJpeg)
            {
                continue;
            }

            const auto pair = candidatesByPair.find(PairKey(item));
            if (pair == candidatesByPair.end())
            {
                continue;
            }

            const fs::path selectedFsPath(item.filePath);
            const std::wstring selectedParent = selectedFsPath.parent_path().wstring();
            const auto appendCompanions = [&](const std::vector<const browser::BrowserItem*>& companions)
            {
                for (const browser::BrowserItem* candidate : companions)
                {
                    if (browser::FilePathsEqual(candidate->filePath, item.filePath))
                    {
                        continue;
                    }

                    const fs::path candidatePath(candidate->filePath);
                    if (!folderPathEquals(candidatePath.parent_path().wstring(), selectedParent))
                    {
                        continue;
                    }

                    if (expandedPathKeys.insert(util::NormalizePathForComparison(candidate->filePath)).second)
                    {
                        expandedPaths.push_back(candidate->filePath);
                    }
                }
            };

            if (selectedIsRaw)
            {
                appendCompanions(pair->second.jpeg);
            }
            if (selectedIsJpeg)
            {
                appendCompanions(pair->second.raw);
            }
        }

        return expandedPaths;
    }
}
