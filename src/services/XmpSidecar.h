#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hyperbrowse::services
{
    struct XmpSidecarMetadata
    {
        std::optional<int> rating;
        std::optional<std::wstring> label;
        std::optional<std::vector<std::wstring>> keywords;
        std::optional<std::wstring> title;
        std::optional<std::wstring> description;
        std::optional<std::wstring> creator;
        std::optional<std::wstring> copyright;

        bool operator==(const XmpSidecarMetadata&) const = default;
    };

    enum class XmpSidecarReadStatus
    {
        NotApplicable,
        NotFound,
        Loaded,
        Failed,
    };

    struct XmpSidecarReadResult
    {
        XmpSidecarReadStatus status{XmpSidecarReadStatus::NotApplicable};
        XmpSidecarMetadata metadata;
        std::wstring errorMessage;
    };

    template <typename T>
    struct XmpFieldUpdate
    {
        bool update{};
        std::optional<T> value;
    };

    struct XmpSidecarUpdate
    {
        XmpFieldUpdate<int> rating;
        XmpFieldUpdate<std::wstring> label;
        XmpFieldUpdate<std::vector<std::wstring>> keywords;
        XmpFieldUpdate<std::wstring> title;
        XmpFieldUpdate<std::wstring> description;
        XmpFieldUpdate<std::wstring> creator;
        XmpFieldUpdate<std::wstring> copyright;
    };

    bool IsXmpSidecarSupportedImagePath(std::wstring_view imagePath);
    std::wstring XmpSidecarPathForImage(std::wstring_view imagePath);
    XmpSidecarReadResult ReadXmpSidecarForImagePath(std::wstring_view imagePath);
    bool UpdateXmpSidecarForImagePath(std::wstring_view imagePath,
                                      const XmpSidecarUpdate& update,
                                      std::wstring* errorMessage = nullptr);
}
