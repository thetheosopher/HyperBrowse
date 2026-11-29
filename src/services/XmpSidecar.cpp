#include "services/XmpSidecar.h"

#include <msxml6.h>
#include <shlwapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

#include "util/StringConvert.h"

namespace
{
    using Microsoft::WRL::ComPtr;
    namespace fs = std::filesystem;

    constexpr wchar_t kXmpMetaNamespace[] = L"adobe:ns:meta/";
    constexpr wchar_t kRdfNamespace[] = L"http://www.w3.org/1999/02/22-rdf-syntax-ns#";
    constexpr wchar_t kXmpNamespace[] = L"http://ns.adobe.com/xap/1.0/";
    constexpr wchar_t kDublinCoreNamespace[] = L"http://purl.org/dc/elements/1.1/";
    constexpr std::uint64_t kMaximumSidecarBytes = 16ULL * 1024ULL * 1024ULL;
    constexpr std::wstring_view kSelectionNamespaces =
        L"xmlns:rdf='http://www.w3.org/1999/02/22-rdf-syntax-ns#' "
        L"xmlns:xmp='http://ns.adobe.com/xap/1.0/' "
        L"xmlns:dc='http://purl.org/dc/elements/1.1/'";

    class ScopedBstr final
    {
    public:
        explicit ScopedBstr(std::wstring_view value)
            : value_(SysAllocStringLen(value.data(), static_cast<UINT>(value.size())))
        {
        }

        ~ScopedBstr()
        {
            SysFreeString(value_);
        }

        ScopedBstr(const ScopedBstr&) = delete;
        ScopedBstr& operator=(const ScopedBstr&) = delete;

        BSTR Get() const noexcept
        {
            return value_;
        }

        explicit operator bool() const noexcept
        {
            return value_ != nullptr;
        }

    private:
        BSTR value_{};
    };

    class ScopedHandle final
    {
    public:
        explicit ScopedHandle(HANDLE handle = INVALID_HANDLE_VALUE) noexcept
            : handle_(handle)
        {
        }

        ~ScopedHandle()
        {
            if (handle_ != INVALID_HANDLE_VALUE)
            {
                CloseHandle(handle_);
            }
        }

        ScopedHandle(const ScopedHandle&) = delete;
        ScopedHandle& operator=(const ScopedHandle&) = delete;

        ScopedHandle(ScopedHandle&& other) noexcept
            : handle_(std::exchange(other.handle_, INVALID_HANDLE_VALUE))
        {
        }

        ScopedHandle& operator=(ScopedHandle&& other) noexcept
        {
            if (this != &other)
            {
                Reset();
                handle_ = std::exchange(other.handle_, INVALID_HANDLE_VALUE);
            }
            return *this;
        }

        HANDLE Get() const noexcept
        {
            return handle_;
        }

        explicit operator bool() const noexcept
        {
            return handle_ != INVALID_HANDLE_VALUE;
        }

        void Reset(HANDLE handle = INVALID_HANDLE_VALUE) noexcept
        {
            if (handle_ != INVALID_HANDLE_VALUE)
            {
                CloseHandle(handle_);
            }
            handle_ = handle;
        }

    private:
        HANDLE handle_{INVALID_HANDLE_VALUE};
    };

    class ComApartment final
    {
    public:
        ComApartment() noexcept
            : result_(CoInitializeEx(nullptr, COINIT_MULTITHREADED))
            , shouldUninitialize_(SUCCEEDED(result_))
        {
        }

        ~ComApartment()
        {
            if (shouldUninitialize_)
            {
                CoUninitialize();
            }
        }

        HRESULT Result() const noexcept
        {
            return result_ == RPC_E_CHANGED_MODE ? S_OK : result_;
        }

    private:
        HRESULT result_{};
        bool shouldUninitialize_{};
    };

    struct SidecarFileRead
    {
        bool exists{};
        std::vector<BYTE> bytes;
        std::wstring errorMessage;
    };

    std::wstring HResultMessage(std::wstring_view operation, HRESULT result)
    {
        std::wstring message(operation);
        message.append(L" (HRESULT 0x");
        constexpr wchar_t kHexDigits[] = L"0123456789ABCDEF";
        const unsigned long value = static_cast<unsigned long>(result);
        for (int shift = 28; shift >= 0; shift -= 4)
        {
            message.push_back(kHexDigits[(value >> shift) & 0x0fUL]);
        }
        message.push_back(L')');
        return message;
    }

    std::wstring Win32ErrorMessage(std::wstring_view operation, DWORD error)
    {
        std::wstring message(operation);
        message.append(L" (Windows error ");
        message.append(std::to_wstring(error));
        message.push_back(L')');
        return message;
    }

    bool ReadSidecarBytes(const fs::path& path, SidecarFileRead* result)
    {
        if (!result)
        {
            return false;
        }

        result->exists = false;
        result->bytes.clear();
        result->errorMessage.clear();

        ScopedHandle file(CreateFileW(path.c_str(),
                                      GENERIC_READ,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr,
                                      OPEN_EXISTING,
                                      FILE_ATTRIBUTE_NORMAL,
                                      nullptr));
        if (!file)
        {
            const DWORD error = GetLastError();
            if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
            {
                return true;
            }
            result->errorMessage = Win32ErrorMessage(L"Could not open the XMP sidecar", error);
            return false;
        }

        LARGE_INTEGER size{};
        if (GetFileSizeEx(file.Get(), &size) == FALSE || size.QuadPart < 0)
        {
            result->errorMessage = Win32ErrorMessage(L"Could not determine the XMP sidecar size", GetLastError());
            return false;
        }
        if (static_cast<std::uint64_t>(size.QuadPart) > kMaximumSidecarBytes)
        {
            result->errorMessage = L"The XMP sidecar exceeds the 16 MiB safety limit.";
            return false;
        }

        result->exists = true;
        result->bytes.resize(static_cast<std::size_t>(size.QuadPart));
        std::size_t offset = 0;
        while (offset < result->bytes.size())
        {
            const DWORD chunkSize = static_cast<DWORD>(std::min<std::size_t>(
                result->bytes.size() - offset,
                static_cast<std::size_t>(MAXDWORD)));
            DWORD bytesRead = 0;
            if (ReadFile(file.Get(), result->bytes.data() + offset, chunkSize, &bytesRead, nullptr) == FALSE
                || bytesRead == 0)
            {
                result->errorMessage = Win32ErrorMessage(L"Could not read the XMP sidecar", GetLastError());
                result->bytes.clear();
                return false;
            }
            offset += bytesRead;
        }
        return true;
    }

    bool SetDomProperty(IXMLDOMDocument2* document,
                        std::wstring_view name,
                        std::wstring_view value,
                        std::wstring* errorMessage)
    {
        ScopedBstr propertyName(name);
        ScopedBstr propertyValue(value);
        if (!propertyName || !propertyValue)
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not allocate an XML parser setting.";
            }
            return false;
        }

        VARIANT variantValue{};
        VariantInit(&variantValue);
        variantValue.vt = VT_BSTR;
        variantValue.bstrVal = SysAllocStringLen(propertyValue.Get(), SysStringLen(propertyValue.Get()));
        if (!variantValue.bstrVal)
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not allocate an XML parser setting.";
            }
            return false;
        }

        const HRESULT result = document->setProperty(propertyName.Get(), variantValue);
        VariantClear(&variantValue);
        if (FAILED(result))
        {
            if (errorMessage)
            {
                *errorMessage = HResultMessage(L"Could not configure the XML parser", result);
            }
            return false;
        }
        return true;
    }

    bool SetDomBooleanProperty(IXMLDOMDocument2* document,
                               std::wstring_view name,
                               VARIANT_BOOL value,
                               std::wstring* errorMessage)
    {
        ScopedBstr propertyName(name);
        if (!propertyName)
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not allocate an XML parser setting.";
            }
            return false;
        }

        VARIANT variantValue{};
        VariantInit(&variantValue);
        variantValue.vt = VT_BOOL;
        variantValue.boolVal = value;
        const HRESULT result = document->setProperty(propertyName.Get(), variantValue);
        if (FAILED(result))
        {
            if (errorMessage)
            {
                *errorMessage = HResultMessage(L"Could not configure the XML parser", result);
            }
            return false;
        }
        return true;
    }

    bool ConfigureDocument(IXMLDOMDocument2* document, std::wstring* errorMessage)
    {
        if (FAILED(document->put_async(VARIANT_FALSE))
            || FAILED(document->put_validateOnParse(VARIANT_FALSE))
            || FAILED(document->put_resolveExternals(VARIANT_FALSE))
            || FAILED(document->put_preserveWhiteSpace(VARIANT_TRUE)))
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not configure the XML parser.";
            }
            return false;
        }

        return SetDomBooleanProperty(document, L"ProhibitDTD", VARIANT_TRUE, errorMessage)
            && SetDomProperty(document, L"SelectionLanguage", L"XPath", errorMessage)
            && SetDomProperty(document, L"SelectionNamespaces", kSelectionNamespaces, errorMessage);
    }

    bool CreateDocument(ComPtr<IXMLDOMDocument2>* document, std::wstring* errorMessage)
    {
        if (!document)
        {
            return false;
        }

        CLSID classId{};
        HRESULT result = CLSIDFromProgID(L"Msxml2.DOMDocument.6.0", &classId);
        if (FAILED(result))
        {
            if (errorMessage)
            {
                *errorMessage = HResultMessage(L"MSXML 6.0 is unavailable", result);
            }
            return false;
        }

        result = CoCreateInstance(classId,
                                  nullptr,
                                  CLSCTX_INPROC_SERVER,
                                  __uuidof(IXMLDOMDocument2),
                                  reinterpret_cast<void**>(document->GetAddressOf()));
        if (FAILED(result) || !*document)
        {
            if (errorMessage)
            {
                *errorMessage = HResultMessage(L"Could not create an XML document", result);
            }
            return false;
        }
        return ConfigureDocument(document->Get(), errorMessage);
    }

    std::wstring ParseErrorMessage(IXMLDOMDocument2* document)
    {
        ComPtr<IXMLDOMParseError> parseError;
        if (FAILED(document->get_parseError(parseError.GetAddressOf())) || !parseError)
        {
            return L"The XMP sidecar is not valid XML.";
        }

        BSTR reason = nullptr;
        if (FAILED(parseError->get_reason(&reason)) || !reason)
        {
            return L"The XMP sidecar is not valid XML.";
        }

        std::wstring message(reason, SysStringLen(reason));
        SysFreeString(reason);
        if (message.empty())
        {
            return L"The XMP sidecar is not valid XML.";
        }
        return message;
    }

    bool LoadDocument(const fs::path& path,
                      ComPtr<IXMLDOMDocument2>* document,
                      bool* exists,
                      std::wstring* errorMessage)
    {
        if (!document || !exists)
        {
            return false;
        }

        *exists = false;
        SidecarFileRead fileRead;
        if (!ReadSidecarBytes(path, &fileRead))
        {
            if (errorMessage)
            {
                *errorMessage = std::move(fileRead.errorMessage);
            }
            return false;
        }
        if (!fileRead.exists)
        {
            return true;
        }
        *exists = true;

        if (fileRead.bytes.size() > static_cast<std::size_t>(MAXDWORD))
        {
            if (errorMessage)
            {
                *errorMessage = L"The XMP sidecar is too large to parse.";
            }
            return false;
        }

        if (!CreateDocument(document, errorMessage))
        {
            return false;
        }

        ComPtr<IStream> stream(SHCreateMemStream(
            fileRead.bytes.empty() ? nullptr : fileRead.bytes.data(),
            static_cast<UINT>(fileRead.bytes.size())));
        if (!stream)
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not create a memory stream for the XMP sidecar.";
            }
            return false;
        }

        VARIANT source{};
        VariantInit(&source);
        source.vt = VT_UNKNOWN;
        source.punkVal = stream.Get();
        source.punkVal->AddRef();
        VARIANT_BOOL loaded = VARIANT_FALSE;
        const HRESULT loadResult = document->Get()->load(source, &loaded);
        VariantClear(&source);
        if (FAILED(loadResult) || loaded != VARIANT_TRUE)
        {
            if (errorMessage)
            {
                *errorMessage = ParseErrorMessage(document->Get());
            }
            return false;
        }

        return SetDomProperty(document->Get(), L"SelectionLanguage", L"XPath", errorMessage)
            && SetDomProperty(document->Get(), L"SelectionNamespaces", kSelectionNamespaces, errorMessage);
    }

    bool CreateNode(IXMLDOMDocument2* document,
                    DOMNodeType type,
                    std::wstring_view qualifiedName,
                    std::wstring_view namespaceUri,
                    ComPtr<IXMLDOMNode>* node)
    {
        if (!node)
        {
            return false;
        }

        ScopedBstr name(qualifiedName);
        ScopedBstr uri(namespaceUri);
        if (!name || !uri)
        {
            return false;
        }

        VARIANT typeValue{};
        VariantInit(&typeValue);
        typeValue.vt = VT_I4;
        typeValue.lVal = static_cast<LONG>(type);
        return SUCCEEDED(document->createNode(typeValue,
                                               name.Get(),
                                               uri.Get(),
                                               node->GetAddressOf()))
            && *node;
    }

    bool AppendNode(IXMLDOMNode* parent, IXMLDOMNode* child)
    {
        ComPtr<IXMLDOMNode> appended;
        return SUCCEEDED(parent->appendChild(child, appended.GetAddressOf()));
    }

    bool SetAttribute(IXMLDOMElement* element, std::wstring_view name, std::wstring_view value)
    {
        ScopedBstr attributeName(name);
        ScopedBstr attributeValue(value);
        if (!attributeName || !attributeValue)
        {
            return false;
        }

        VARIANT variantValue{};
        VariantInit(&variantValue);
        variantValue.vt = VT_BSTR;
        variantValue.bstrVal = SysAllocStringLen(attributeValue.Get(), SysStringLen(attributeValue.Get()));
        if (!variantValue.bstrVal)
        {
            return false;
        }

        const HRESULT result = element->setAttribute(attributeName.Get(), variantValue);
        VariantClear(&variantValue);
        return SUCCEEDED(result);
    }

    bool HasNamespaceDeclarationInScope(IXMLDOMElement* element,
                                        std::wstring_view prefix,
                                        std::wstring_view namespaceUri)
    {
        std::wstring declarationName = L"xmlns:";
        declarationName.append(prefix);
        ScopedBstr attributeName(declarationName);
        if (!element || !attributeName)
        {
            return false;
        }

        ComPtr<IXMLDOMNode> current;
        if (FAILED(element->QueryInterface(IID_PPV_ARGS(current.GetAddressOf()))))
        {
            return false;
        }

        while (current)
        {
            ComPtr<IXMLDOMElement> currentElement;
            if (SUCCEEDED(current.As(&currentElement)) && currentElement)
            {
                VARIANT currentValue{};
                VariantInit(&currentValue);
                const HRESULT attributeResult =
                    currentElement->getAttribute(attributeName.Get(), &currentValue);
                if (SUCCEEDED(attributeResult)
                    && currentValue.vt != VT_EMPTY
                    && currentValue.vt != VT_NULL)
                {
                    const bool matches = currentValue.vt == VT_BSTR
                        && currentValue.bstrVal
                        && std::wstring_view(currentValue.bstrVal, SysStringLen(currentValue.bstrVal))
                            == namespaceUri;
                    VariantClear(&currentValue);
                    return matches;
                }
                VariantClear(&currentValue);
            }

            ComPtr<IXMLDOMNode> parent;
            if (FAILED(current->get_parentNode(parent.GetAddressOf())) || !parent)
            {
                break;
            }
            current = std::move(parent);
        }
        return false;
    }

    bool EnsureNamespaceDeclaration(IXMLDOMElement* element,
                                   std::wstring_view prefix,
                                   std::wstring_view namespaceUri)
    {
        if (HasNamespaceDeclarationInScope(element, prefix, namespaceUri))
        {
            return true;
        }

        std::wstring declarationName = L"xmlns:";
        declarationName.append(prefix);
        return SetAttribute(element, declarationName, namespaceUri);
    }

    bool GetNodeText(IXMLDOMNode* node, std::wstring* text)
    {
        if (!node || !text)
        {
            return false;
        }

        BSTR value = nullptr;
        if (FAILED(node->get_text(&value)))
        {
            return false;
        }

        *text = value ? std::wstring(value, SysStringLen(value)) : std::wstring{};
        SysFreeString(value);
        return true;
    }

    bool SelectSingleNode(IXMLDOMNode* parent,
                          std::wstring_view query,
                          ComPtr<IXMLDOMNode>* node)
    {
        if (!node)
        {
            return false;
        }

        ScopedBstr queryString(query);
        if (!queryString)
        {
            return false;
        }
        const HRESULT result = parent->selectSingleNode(queryString.Get(), node->GetAddressOf());
        return SUCCEEDED(result);
    }

    bool SelectNodes(IXMLDOMNode* parent,
                     std::wstring_view query,
                     ComPtr<IXMLDOMNodeList>* nodes)
    {
        if (!nodes)
        {
            return false;
        }

        ScopedBstr queryString(query);
        if (!queryString)
        {
            return false;
        }
        const HRESULT result = parent->selectNodes(queryString.Get(), nodes->GetAddressOf());
        return SUCCEEDED(result);
    }

    std::optional<std::wstring> ReadSimpleProperty(IXMLDOMDocument2* document,
                                                  std::wstring_view qualifiedName)
    {
        const std::wstring query = L"//rdf:Description/@"
            + std::wstring(qualifiedName)
            + L" | //rdf:Description/"
            + std::wstring(qualifiedName);
        ComPtr<IXMLDOMNode> node;
        if (!SelectSingleNode(document, query, &node) || !node)
        {
            return std::nullopt;
        }

        std::wstring value;
        return GetNodeText(node.Get(), &value) ? std::optional<std::wstring>(std::move(value)) : std::nullopt;
    }

    std::optional<std::wstring> ReadAltProperty(IXMLDOMDocument2* document,
                                                std::wstring_view qualifiedName)
    {
        const std::wstring base = L"//rdf:Description/"
            + std::wstring(qualifiedName);
        for (const std::wstring& query : {
                 base + L"/rdf:Alt/rdf:li[@xml:lang='x-default']",
                 base + L"/rdf:Alt/rdf:li[1]",
                 base})
        {
            ComPtr<IXMLDOMNode> node;
            if (!SelectSingleNode(document, query, &node))
            {
                return std::nullopt;
            }
            if (node)
            {
                std::wstring value;
                return GetNodeText(node.Get(), &value)
                    ? std::optional<std::wstring>(std::move(value))
                    : std::nullopt;
            }
        }
        return std::nullopt;
    }

    std::optional<std::wstring> ReadSequenceProperty(IXMLDOMDocument2* document,
                                                     std::wstring_view qualifiedName)
    {
        const std::wstring base = L"//rdf:Description/"
            + std::wstring(qualifiedName);
        for (const std::wstring& query : {
                 base + L"/rdf:Seq/rdf:li[1]",
                 base + L"/rdf:Bag/rdf:li[1]",
                 base + L"/rdf:Alt/rdf:li[1]",
                 base})
        {
            ComPtr<IXMLDOMNode> node;
            if (!SelectSingleNode(document, query, &node))
            {
                return std::nullopt;
            }
            if (node)
            {
                std::wstring value;
                return GetNodeText(node.Get(), &value)
                    ? std::optional<std::wstring>(std::move(value))
                    : std::nullopt;
            }
        }
        return std::nullopt;
    }

    std::optional<std::vector<std::wstring>> ReadKeywords(IXMLDOMDocument2* document)
    {
        ComPtr<IXMLDOMNode> property;
        if (!SelectSingleNode(document,
                              L"//rdf:Description/@dc:subject | //rdf:Description/dc:subject",
                              &property))
        {
            return std::nullopt;
        }
        if (!property)
        {
            return std::nullopt;
        }

        DOMNodeType nodeType{};
        if (FAILED(property->get_nodeType(&nodeType)))
        {
            return std::nullopt;
        }
        if (nodeType == NODE_ATTRIBUTE)
        {
            std::wstring value;
            return GetNodeText(property.Get(), &value)
                ? std::optional<std::vector<std::wstring>>({std::move(value)})
                : std::nullopt;
        }

        ComPtr<IXMLDOMNodeList> items;
        if (!SelectNodes(property.Get(),
                         L"./rdf:Bag/rdf:li | ./rdf:Seq/rdf:li | ./rdf:Alt/rdf:li",
                         &items))
        {
            return std::nullopt;
        }

        long length = 0;
        if (items && FAILED(items->get_length(&length)))
        {
            return std::nullopt;
        }

        std::vector<std::wstring> keywords;
        if (length > 0)
        {
            keywords.reserve(static_cast<std::size_t>(length));
            for (long index = 0; index < length; ++index)
            {
                ComPtr<IXMLDOMNode> item;
                if (FAILED(items->get_item(index, item.GetAddressOf())) || !item)
                {
                    return std::nullopt;
                }
                std::wstring value;
                if (!GetNodeText(item.Get(), &value))
                {
                    return std::nullopt;
                }
                keywords.push_back(std::move(value));
            }
            return keywords;
        }

        std::wstring value;
        if (!GetNodeText(property.Get(), &value))
        {
            return std::nullopt;
        }
        if (!value.empty())
        {
            keywords.push_back(std::move(value));
        }
        return keywords;
    }

    bool TryParseRating(std::wstring_view text, int* rating)
    {
        if (!rating)
        {
            return false;
        }

        const auto first = std::find_if_not(text.begin(), text.end(), [](wchar_t character)
        {
            return std::iswspace(character) != 0;
        });
        const auto last = std::find_if_not(text.rbegin(), text.rend(), [](wchar_t character)
        {
            return std::iswspace(character) != 0;
        }).base();
        if (first >= last)
        {
            return false;
        }

        std::wstring value(first, last);
        wchar_t* end = nullptr;
        const long parsed = wcstol(value.c_str(), &end, 10);
        if (end == value.c_str() || !end || *end != L'\0' || parsed < -1 || parsed > 5)
        {
            return false;
        }
        *rating = static_cast<int>(parsed);
        return true;
    }

    bool ReadMetadata(IXMLDOMDocument2* document,
                      hyperbrowse::services::XmpSidecarMetadata* metadata,
                      std::wstring* errorMessage)
    {
        if (!metadata)
        {
            return false;
        }

        if (const auto ratingValue = ReadSimpleProperty(document, L"xmp:Rating"))
        {
            int rating = 0;
            if (TryParseRating(*ratingValue, &rating))
            {
                metadata->rating = rating;
            }
            else if (errorMessage)
            {
                *errorMessage = L"The XMP sidecar contains an invalid xmp:Rating value.";
            }
        }

        metadata->label = ReadSimpleProperty(document, L"xmp:Label");
        metadata->keywords = ReadKeywords(document);
        metadata->title = ReadAltProperty(document, L"dc:title");
        metadata->description = ReadAltProperty(document, L"dc:description");
        metadata->creator = ReadSequenceProperty(document, L"dc:creator");
        metadata->copyright = ReadAltProperty(document, L"dc:rights");
        return true;
    }

    bool CreateNewDocument(IXMLDOMDocument2* document,
                           ComPtr<IXMLDOMNode>* rdfNode,
                           ComPtr<IXMLDOMNode>* descriptionNode,
                           std::wstring* errorMessage)
    {
        if (!document || !rdfNode || !descriptionNode)
        {
            return false;
        }

        ComPtr<IXMLDOMNode> xmpMeta;
        if (!CreateNode(document, NODE_ELEMENT, L"x:xmpmeta", kXmpMetaNamespace, &xmpMeta))
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not create the XMP packet root.";
            }
            return false;
        }
        ComPtr<IXMLDOMElement> xmpMetaElement;
        if (FAILED(xmpMeta.As(&xmpMetaElement))
            || !EnsureNamespaceDeclaration(xmpMetaElement.Get(), L"x", kXmpMetaNamespace)
            || !AppendNode(document, xmpMeta.Get()))
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not create the XMP packet root.";
            }
            return false;
        }

        if (!CreateNode(document, NODE_ELEMENT, L"rdf:RDF", kRdfNamespace, rdfNode))
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not create the XMP RDF container.";
            }
            return false;
        }
        ComPtr<IXMLDOMElement> rdfElement;
        if (FAILED(rdfNode->As(&rdfElement))
            || !EnsureNamespaceDeclaration(rdfElement.Get(), L"rdf", kRdfNamespace)
            || !AppendNode(xmpMeta.Get(), rdfNode->Get()))
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not create the XMP RDF container.";
            }
            return false;
        }

        if (!CreateNode(document, NODE_ELEMENT, L"rdf:Description", kRdfNamespace, descriptionNode))
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not create the XMP description.";
            }
            return false;
        }
        ComPtr<IXMLDOMElement> descriptionElement;
        if (FAILED(descriptionNode->As(&descriptionElement))
            || !EnsureNamespaceDeclaration(descriptionElement.Get(), L"rdf", kRdfNamespace)
            || !EnsureNamespaceDeclaration(descriptionElement.Get(), L"xmp", kXmpNamespace)
            || !EnsureNamespaceDeclaration(descriptionElement.Get(), L"dc", kDublinCoreNamespace)
            || !SetAttribute(descriptionElement.Get(), L"rdf:about", L"")
            || !AppendNode(rdfNode->Get(), descriptionNode->Get()))
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not create the XMP description.";
            }
            return false;
        }
        return true;
    }

    bool GetOrCreateDescription(IXMLDOMDocument2* document,
                               bool creatingNewDocument,
                               ComPtr<IXMLDOMNode>* rdfNode,
                               ComPtr<IXMLDOMNode>* descriptionNode,
                               std::wstring* errorMessage)
    {
        if (!document || !rdfNode || !descriptionNode)
        {
            return false;
        }

        if (creatingNewDocument)
        {
            return CreateNewDocument(document, rdfNode, descriptionNode, errorMessage);
        }

        if (!SelectSingleNode(document, L"//rdf:RDF[1]", rdfNode))
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not locate the RDF container in the XMP sidecar.";
            }
            return false;
        }

        if (!*rdfNode)
        {
            ComPtr<IXMLDOMElement> root;
            if (FAILED(document->get_documentElement(root.GetAddressOf())) || !root)
            {
                if (errorMessage)
                {
                    *errorMessage = L"The existing XMP sidecar has no document root.";
                }
                return false;
            }

            BSTR rootNamespace = nullptr;
            BSTR rootName = nullptr;
            const HRESULT namespaceResult = root->get_namespaceURI(&rootNamespace);
            const HRESULT nameResult = root->get_baseName(&rootName);
            const std::wstring rootNamespaceValue = SUCCEEDED(namespaceResult) && rootNamespace
                ? std::wstring(rootNamespace, SysStringLen(rootNamespace))
                : std::wstring{};
            const std::wstring rootNameValue = SUCCEEDED(nameResult) && rootName
                ? std::wstring(rootName, SysStringLen(rootName))
                : std::wstring{};
            SysFreeString(rootNamespace);
            SysFreeString(rootName);

            if (rootNamespaceValue == kRdfNamespace && rootNameValue == L"RDF")
            {
                *rdfNode = root;
            }
            else if (rootNamespaceValue == kXmpMetaNamespace && rootNameValue == L"xmpmeta")
            {
                if (!CreateNode(document, NODE_ELEMENT, L"rdf:RDF", kRdfNamespace, rdfNode))
                {
                    if (errorMessage)
                    {
                        *errorMessage = L"Could not create the XMP RDF container.";
                    }
                    return false;
                }
                ComPtr<IXMLDOMElement> rdfElement;
                if (FAILED(rdfNode->As(&rdfElement))
                    || !EnsureNamespaceDeclaration(rdfElement.Get(), L"rdf", kRdfNamespace)
                    || !AppendNode(root.Get(), rdfNode->Get()))
                {
                    if (errorMessage)
                    {
                        *errorMessage = L"Could not create the XMP RDF container.";
                    }
                    return false;
                }
            }
            else
            {
                if (errorMessage)
                {
                    *errorMessage = L"The existing sidecar has no recognized XMP RDF container.";
                }
                return false;
            }
        }

        if (!SelectSingleNode(document, L"//rdf:RDF/rdf:Description[1]", descriptionNode))
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not locate the XMP description.";
            }
            return false;
        }

        if (!*descriptionNode)
        {
            if (!CreateNode(document, NODE_ELEMENT, L"rdf:Description", kRdfNamespace, descriptionNode))
            {
                if (errorMessage)
                {
                    *errorMessage = L"Could not create the XMP description.";
                }
                return false;
            }
            ComPtr<IXMLDOMElement> descriptionElement;
            if (FAILED(descriptionNode->As(&descriptionElement))
                || !EnsureNamespaceDeclaration(descriptionElement.Get(), L"rdf", kRdfNamespace)
                || !EnsureNamespaceDeclaration(descriptionElement.Get(), L"xmp", kXmpNamespace)
                || !EnsureNamespaceDeclaration(descriptionElement.Get(), L"dc", kDublinCoreNamespace)
                || !SetAttribute(descriptionElement.Get(), L"rdf:about", L"")
                || !AppendNode(rdfNode->Get(), descriptionNode->Get()))
            {
                if (errorMessage)
                {
                    *errorMessage = L"Could not create the XMP description.";
                }
                return false;
            }
        }
        else
        {
            ComPtr<IXMLDOMElement> descriptionElement;
            if (FAILED(descriptionNode->As(&descriptionElement))
                || !EnsureNamespaceDeclaration(descriptionElement.Get(), L"rdf", kRdfNamespace)
                || !EnsureNamespaceDeclaration(descriptionElement.Get(), L"xmp", kXmpNamespace)
                || !EnsureNamespaceDeclaration(descriptionElement.Get(), L"dc", kDublinCoreNamespace))
            {
                if (errorMessage)
                {
                    *errorMessage = L"Could not prepare the XMP description for updates.";
                }
                return false;
            }
        }
        return true;
    }

    bool RemovePropertyNodes(IXMLDOMDocument2* document,
                             std::wstring_view qualifiedName,
                             std::wstring* errorMessage)
    {
        const std::wstring query = L"//rdf:Description/@"
            + std::wstring(qualifiedName)
            + L" | //rdf:Description/"
            + std::wstring(qualifiedName);
        ComPtr<IXMLDOMNodeList> nodes;
        if (!SelectNodes(document, query, &nodes) || !nodes)
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not locate an existing XMP property for update.";
            }
            return false;
        }

        long length = 0;
        if (FAILED(nodes->get_length(&length)))
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not enumerate existing XMP properties.";
            }
            return false;
        }

        std::vector<ComPtr<IXMLDOMNode>> selectedNodes;
        selectedNodes.reserve(static_cast<std::size_t>(std::max(0L, length)));
        for (long index = 0; index < length; ++index)
        {
            ComPtr<IXMLDOMNode> node;
            if (FAILED(nodes->get_item(index, node.GetAddressOf())) || !node)
            {
                if (errorMessage)
                {
                    *errorMessage = L"Could not read an existing XMP property.";
                }
                return false;
            }
            selectedNodes.push_back(std::move(node));
        }

        for (const ComPtr<IXMLDOMNode>& node : selectedNodes)
        {
            DOMNodeType type{};
            if (FAILED(node->get_nodeType(&type)))
            {
                if (errorMessage)
                {
                    *errorMessage = L"Could not update an existing XMP property.";
                }
                return false;
            }

            if (type == NODE_ATTRIBUTE)
            {
                BSTR nodeName = nullptr;
                if (FAILED(node->get_nodeName(&nodeName))
                    || !nodeName)
                {
                    SysFreeString(nodeName);
                    if (errorMessage)
                    {
                        *errorMessage = L"Could not remove an existing XMP attribute.";
                    }
                    return false;
                }

                const std::wstring attributeName(nodeName, SysStringLen(nodeName));
                SysFreeString(nodeName);
                ScopedBstr attributeNameBstr(attributeName);
                if (!attributeNameBstr)
                {
                    if (errorMessage)
                    {
                        *errorMessage = L"Could not remove an existing XMP attribute.";
                    }
                    return false;
                }

                ComPtr<IXMLDOMNodeList> descriptions;
                if (!SelectNodes(document, L"//rdf:Description", &descriptions) || !descriptions)
                {
                    if (errorMessage)
                    {
                        *errorMessage = L"Could not locate XMP descriptions while removing an attribute.";
                    }
                    return false;
                }

                long descriptionCount = 0;
                if (FAILED(descriptions->get_length(&descriptionCount)))
                {
                    if (errorMessage)
                    {
                        *errorMessage = L"Could not enumerate XMP descriptions while removing an attribute.";
                    }
                    return false;
                }
                for (long descriptionIndex = 0; descriptionIndex < descriptionCount; ++descriptionIndex)
                {
                    ComPtr<IXMLDOMNode> description;
                    ComPtr<IXMLDOMElement> descriptionElement;
                    if (FAILED(descriptions->get_item(descriptionIndex, description.GetAddressOf()))
                        || !description
                        || FAILED(description.As(&descriptionElement))
                        || FAILED(descriptionElement->removeAttribute(attributeNameBstr.Get())))
                    {
                        if (errorMessage)
                        {
                            *errorMessage = L"Could not remove an existing XMP attribute.";
                        }
                        return false;
                    }
                }
            }
            else
            {
                ComPtr<IXMLDOMNode> parent;
                if (FAILED(node->get_parentNode(parent.GetAddressOf())) || !parent)
                {
                    if (errorMessage)
                    {
                        *errorMessage = L"Could not update an existing XMP property.";
                    }
                    return false;
                }
                ComPtr<IXMLDOMNode> removed;
                if (FAILED(parent->removeChild(node.Get(), removed.GetAddressOf())))
                {
                    if (errorMessage)
                    {
                        *errorMessage = L"Could not remove an existing XMP element.";
                    }
                    return false;
                }
            }
        }
        return true;
    }

    bool AppendTextElement(IXMLDOMDocument2* document,
                           IXMLDOMNode* parent,
                           std::wstring_view qualifiedName,
                           std::wstring_view namespaceUri,
                           std::wstring_view text)
    {
        ComPtr<IXMLDOMNode> element;
        ScopedBstr value(text);
        ComPtr<IXMLDOMNode> appended;
        return value
            && CreateNode(document, NODE_ELEMENT, qualifiedName, namespaceUri, &element)
            && SUCCEEDED(element->put_text(value.Get()))
            && SUCCEEDED(parent->appendChild(element.Get(), appended.GetAddressOf()));
    }

    bool AppendArrayProperty(IXMLDOMDocument2* document,
                            IXMLDOMNode* description,
                            std::wstring_view propertyName,
                            std::wstring_view namespaceUri,
                            std::wstring_view containerName,
                            const std::vector<std::wstring>& values,
                            bool addDefaultLanguage)
    {
        ComPtr<IXMLDOMNode> property;
        if (!CreateNode(document, NODE_ELEMENT, propertyName, namespaceUri, &property))
        {
            return false;
        }

        ComPtr<IXMLDOMNode> container;
        if (!CreateNode(document, NODE_ELEMENT, containerName, kRdfNamespace, &container))
        {
            return false;
        }
        ComPtr<IXMLDOMNode> appendedContainer;
        if (FAILED(property->appendChild(container.Get(), appendedContainer.GetAddressOf())))
        {
            return false;
        }

        for (const std::wstring& value : values)
        {
            ComPtr<IXMLDOMNode> item;
            ScopedBstr text(value);
            if (!text || !CreateNode(document, NODE_ELEMENT, L"rdf:li", kRdfNamespace, &item)
                || FAILED(item->put_text(text.Get()))
                || (addDefaultLanguage
                    && ([&]()
                    {
                        ComPtr<IXMLDOMElement> itemElement;
                        return FAILED(item.As(&itemElement))
                            || !SetAttribute(itemElement.Get(), L"xml:lang", L"x-default");
                    })()))
            {
                return false;
            }
            ComPtr<IXMLDOMNode> appendedItem;
            if (FAILED(container->appendChild(item.Get(), appendedItem.GetAddressOf())))
            {
                return false;
            }
        }

        ComPtr<IXMLDOMNode> appendedProperty;
        return SUCCEEDED(description->appendChild(property.Get(), appendedProperty.GetAddressOf()));
    }

    bool AppendSimpleProperty(IXMLDOMDocument2* document,
                              IXMLDOMNode* description,
                              std::wstring_view propertyName,
                              std::wstring_view namespaceUri,
                              std::wstring_view value)
    {
        return AppendTextElement(document, description, propertyName, namespaceUri, value);
    }

    bool WriteUtf8Atomically(const fs::path& destination,
                             std::string_view contents,
                             std::wstring* errorMessage)
    {
        static std::atomic_uint64_t nextTemporaryFileId{0};
        fs::path temporaryPath;
        ScopedHandle temporaryFile;
        for (int attempt = 0; attempt < 16; ++attempt)
        {
            temporaryPath = destination;
            temporaryPath += L".tmp."
                + std::to_wstring(GetCurrentProcessId())
                + L"."
                + std::to_wstring(GetTickCount64())
                + L"."
                + std::to_wstring(nextTemporaryFileId.fetch_add(1, std::memory_order_relaxed));

            temporaryFile = ScopedHandle(CreateFileW(temporaryPath.c_str(),
                                                     GENERIC_WRITE,
                                                     0,
                                                     nullptr,
                                                     CREATE_NEW,
                                                     FILE_ATTRIBUTE_NORMAL,
                                                     nullptr));
            if (temporaryFile)
            {
                break;
            }
            if (GetLastError() != ERROR_FILE_EXISTS && GetLastError() != ERROR_ALREADY_EXISTS)
            {
                if (errorMessage)
                {
                    *errorMessage = Win32ErrorMessage(L"Could not create a temporary XMP sidecar", GetLastError());
                }
                return false;
            }
        }

        if (!temporaryFile)
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not reserve a unique temporary XMP sidecar file.";
            }
            return false;
        }

        std::size_t offset = 0;
        while (offset < contents.size())
        {
            const DWORD chunkSize = static_cast<DWORD>(std::min<std::size_t>(
                contents.size() - offset,
                static_cast<std::size_t>(MAXDWORD)));
            DWORD bytesWritten = 0;
            if (WriteFile(temporaryFile.Get(), contents.data() + offset, chunkSize, &bytesWritten, nullptr) == FALSE
                || bytesWritten == 0)
            {
                const DWORD error = GetLastError();
                temporaryFile = ScopedHandle();
                DeleteFileW(temporaryPath.c_str());
                if (errorMessage)
                {
                    *errorMessage = Win32ErrorMessage(L"Could not write the temporary XMP sidecar", error);
                }
                return false;
            }
            offset += bytesWritten;
        }

        if (FlushFileBuffers(temporaryFile.Get()) == FALSE)
        {
            const DWORD error = GetLastError();
            temporaryFile = ScopedHandle();
            DeleteFileW(temporaryPath.c_str());
            if (errorMessage)
            {
                *errorMessage = Win32ErrorMessage(L"Could not flush the temporary XMP sidecar", error);
            }
            return false;
        }
        temporaryFile = ScopedHandle();

        if (MoveFileExW(temporaryPath.c_str(),
                        destination.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == FALSE)
        {
            const DWORD error = GetLastError();
            DeleteFileW(temporaryPath.c_str());
            if (errorMessage)
            {
                *errorMessage = Win32ErrorMessage(L"Could not atomically replace the XMP sidecar", error);
            }
            return false;
        }
        return true;
    }

    bool SerializeDocument(IXMLDOMDocument2* document,
                          std::string* utf8,
                          std::wstring* errorMessage)
    {
        if (!utf8)
        {
            return false;
        }

        BSTR xml = nullptr;
        if (FAILED(document->get_xml(&xml)) || !xml)
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not serialize the XMP sidecar.";
            }
            SysFreeString(xml);
            return false;
        }

        std::wstring xmlText(xml, SysStringLen(xml));
        SysFreeString(xml);
        if (xmlText.starts_with(L"<?xml"))
        {
            const std::size_t declarationEnd = xmlText.find(L"?>");
            if (declarationEnd != std::wstring::npos)
            {
                xmlText.erase(0, declarationEnd + 2);
            }
        }
        const std::wstring completeXml = L"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n" + xmlText;
        const int requiredBytes = WideCharToMultiByte(CP_UTF8,
                                                       WC_ERR_INVALID_CHARS,
                                                       completeXml.data(),
                                                       static_cast<int>(completeXml.size()),
                                                       nullptr,
                                                       0,
                                                       nullptr,
                                                       nullptr);
        if (requiredBytes <= 0)
        {
            if (errorMessage)
            {
                *errorMessage = L"The XMP sidecar contains text that cannot be encoded as UTF-8.";
            }
            return false;
        }
        utf8->resize(static_cast<std::size_t>(requiredBytes));
        if (WideCharToMultiByte(CP_UTF8,
                                WC_ERR_INVALID_CHARS,
                                completeXml.data(),
                                static_cast<int>(completeXml.size()),
                                utf8->data(),
                                requiredBytes,
                                nullptr,
                                nullptr) != requiredBytes)
        {
            if (errorMessage)
            {
                *errorMessage = L"Could not encode the XMP sidecar as UTF-8.";
            }
            return false;
        }
        return true;
    }

    template <typename T, typename Writer>
    bool ApplyUpdate(IXMLDOMDocument2* document,
                     IXMLDOMNode* description,
                     const hyperbrowse::services::XmpFieldUpdate<T>& field,
                     std::wstring_view propertyName,
                     Writer&& writer,
                     std::wstring* errorMessage)
    {
        if (!field.update)
        {
            return true;
        }
        if (!RemovePropertyNodes(document, propertyName, errorMessage))
        {
            return false;
        }
        return !field.value || writer(document, description, *field.value);
    }

    bool ApplyUpdateToDocument(IXMLDOMDocument2* document,
                               bool creatingNewDocument,
                               const hyperbrowse::services::XmpSidecarUpdate& update,
                               std::wstring* errorMessage)
    {
        ComPtr<IXMLDOMNode> rdfNode;
        ComPtr<IXMLDOMNode> descriptionNode;
        if (!GetOrCreateDescription(document,
                                    creatingNewDocument,
                                    &rdfNode,
                                    &descriptionNode,
                                    errorMessage))
        {
            return false;
        }

        const auto appendSimple = [](IXMLDOMDocument2* targetDocument,
                                     IXMLDOMNode* description,
                                     std::wstring_view propertyName,
                                     std::wstring_view namespaceUri,
                                     const auto& value)
        {
            return AppendSimpleProperty(targetDocument,
                                        description,
                                        propertyName,
                                        namespaceUri,
                                        value);
        };
        const auto appendArray = [](IXMLDOMDocument2* targetDocument,
                                    IXMLDOMNode* description,
                                    std::wstring_view propertyName,
                                    std::wstring_view namespaceUri,
                                    std::wstring_view containerName,
                                    const std::vector<std::wstring>& value,
                                    bool defaultLanguage)
        {
            return AppendArrayProperty(targetDocument,
                                       description,
                                       propertyName,
                                       namespaceUri,
                                       containerName,
                                       value,
                                       defaultLanguage);
        };

        const bool succeeded =
            ApplyUpdate(document,
                        descriptionNode.Get(),
                        update.rating,
                        L"xmp:Rating",
                        [&](IXMLDOMDocument2* targetDocument,
                            IXMLDOMNode* description,
                            int value)
                        {
                            if (value < -1 || value > 5)
                            {
                                if (errorMessage)
                                {
                                    *errorMessage = L"XMP rating must be between -1 and 5.";
                                }
                                return false;
                            }
                            return appendSimple(targetDocument,
                                                description,
                                                L"xmp:Rating",
                                                kXmpNamespace,
                                                std::to_wstring(value));
                        },
                        errorMessage)
            && ApplyUpdate(document,
                           descriptionNode.Get(),
                           update.label,
                           L"xmp:Label",
                           [&](IXMLDOMDocument2* targetDocument,
                               IXMLDOMNode* description,
                               const std::wstring& value)
                           {
                               return appendSimple(targetDocument,
                                                   description,
                                                   L"xmp:Label",
                                                   kXmpNamespace,
                                                   value);
                           },
                           errorMessage)
            && ApplyUpdate(document,
                           descriptionNode.Get(),
                           update.keywords,
                           L"dc:subject",
                           [&](IXMLDOMDocument2* targetDocument,
                               IXMLDOMNode* description,
                               const std::vector<std::wstring>& value)
                           {
                               return appendArray(targetDocument,
                                                  description,
                                                  L"dc:subject",
                                                  kDublinCoreNamespace,
                                                  L"rdf:Bag",
                                                  value,
                                                  false);
                           },
                           errorMessage)
            && ApplyUpdate(document,
                           descriptionNode.Get(),
                           update.title,
                           L"dc:title",
                           [&](IXMLDOMDocument2* targetDocument,
                               IXMLDOMNode* description,
                               const std::wstring& value)
                           {
                               return appendArray(targetDocument,
                                                  description,
                                                  L"dc:title",
                                                  kDublinCoreNamespace,
                                                  L"rdf:Alt",
                                                  {value},
                                                  true);
                           },
                           errorMessage)
            && ApplyUpdate(document,
                           descriptionNode.Get(),
                           update.description,
                           L"dc:description",
                           [&](IXMLDOMDocument2* targetDocument,
                               IXMLDOMNode* description,
                               const std::wstring& value)
                           {
                               return appendArray(targetDocument,
                                                  description,
                                                  L"dc:description",
                                                  kDublinCoreNamespace,
                                                  L"rdf:Alt",
                                                  {value},
                                                  true);
                           },
                           errorMessage)
            && ApplyUpdate(document,
                           descriptionNode.Get(),
                           update.creator,
                           L"dc:creator",
                           [&](IXMLDOMDocument2* targetDocument,
                               IXMLDOMNode* description,
                               const std::wstring& value)
                           {
                               return appendArray(targetDocument,
                                                  description,
                                                  L"dc:creator",
                                                  kDublinCoreNamespace,
                                                  L"rdf:Seq",
                                                  {value},
                                                  false);
                           },
                           errorMessage)
            && ApplyUpdate(document,
                           descriptionNode.Get(),
                           update.copyright,
                           L"dc:rights",
                           [&](IXMLDOMDocument2* targetDocument,
                               IXMLDOMNode* description,
                               const std::wstring& value)
                           {
                               return appendArray(targetDocument,
                                                  description,
                                                  L"dc:rights",
                                                  kDublinCoreNamespace,
                                                  L"rdf:Alt",
                                                  {value},
                                                  true);
                           },
                           errorMessage);
        return succeeded;
    }

    bool HasUpdates(const hyperbrowse::services::XmpSidecarUpdate& update)
    {
        return update.rating.update
            || update.label.update
            || update.keywords.update
            || update.title.update
            || update.description.update
            || update.creator.update
            || update.copyright.update;
    }
}

namespace hyperbrowse::services
{
    bool IsXmpSidecarSupportedImagePath(std::wstring_view imagePath)
    {
        if (imagePath.empty())
        {
            return false;
        }
        const fs::path path(imagePath);
        const std::wstring extension = path.extension().wstring();
        return util::EqualsIgnoreCaseOrdinal(extension, L".nef")
            || util::EqualsIgnoreCaseOrdinal(extension, L".nrw");
    }

    std::wstring XmpSidecarPathForImage(std::wstring_view imagePath)
    {
        if (!IsXmpSidecarSupportedImagePath(imagePath))
        {
            return {};
        }

        const fs::path path(imagePath);
        return (path.parent_path() / (path.stem().wstring() + L".xmp")).wstring();
    }

    XmpSidecarReadResult ReadXmpSidecarForImagePath(std::wstring_view imagePath)
    {
        XmpSidecarReadResult result;
        if (!IsXmpSidecarSupportedImagePath(imagePath))
        {
            return result;
        }

        ComApartment apartment;
        const HRESULT apartmentResult = apartment.Result();
        if (FAILED(apartmentResult))
        {
            result.status = XmpSidecarReadStatus::Failed;
            result.errorMessage = HResultMessage(L"Could not initialize COM for XMP parsing", apartmentResult);
            return result;
        }

        const fs::path sidecarPath(XmpSidecarPathForImage(imagePath));
        ComPtr<IXMLDOMDocument2> document;
        bool exists = false;
        if (!LoadDocument(sidecarPath, &document, &exists, &result.errorMessage))
        {
            result.status = XmpSidecarReadStatus::Failed;
            return result;
        }
        if (!exists)
        {
            result.status = XmpSidecarReadStatus::NotFound;
            result.errorMessage.clear();
            return result;
        }

        if (!ReadMetadata(document.Get(), &result.metadata, &result.errorMessage))
        {
            result.status = XmpSidecarReadStatus::Failed;
            return result;
        }
        result.status = XmpSidecarReadStatus::Loaded;
        return result;
    }

    bool UpdateXmpSidecarForImagePath(std::wstring_view imagePath,
                                      const XmpSidecarUpdate& update,
                                      std::wstring* errorMessage)
    {
        if (errorMessage)
        {
            errorMessage->clear();
        }
        if (!IsXmpSidecarSupportedImagePath(imagePath))
        {
            if (errorMessage)
            {
                *errorMessage = L"XMP sidecars are supported only for NEF and NRW images.";
            }
            return false;
        }
        if (!HasUpdates(update))
        {
            return true;
        }

        const bool hasInvalidRating = update.rating.update
            && update.rating.value
            && (*update.rating.value < -1 || *update.rating.value > 5);
        if (hasInvalidRating)
        {
            if (errorMessage)
            {
                *errorMessage = L"XMP rating must be between -1 and 5.";
            }
            return false;
        }

        const std::wstring imagePathCopy(imagePath);
        const DWORD imageAttributes = GetFileAttributesW(imagePathCopy.c_str());
        if (imageAttributes == INVALID_FILE_ATTRIBUTES)
        {
            if (errorMessage)
            {
                *errorMessage = Win32ErrorMessage(L"Could not access the source NEF/NRW image", GetLastError());
            }
            return false;
        }
        if ((imageAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        {
            if (errorMessage)
            {
                *errorMessage = L"The source NEF/NRW image path is a directory.";
            }
            return false;
        }

        ComApartment apartment;
        const HRESULT apartmentResult = apartment.Result();
        if (FAILED(apartmentResult))
        {
            if (errorMessage)
            {
                *errorMessage = HResultMessage(L"Could not initialize COM for XMP writing", apartmentResult);
            }
            return false;
        }

        const fs::path sidecarPath(XmpSidecarPathForImage(imagePath));
        ComPtr<IXMLDOMDocument2> document;
        bool exists = false;
        if (!LoadDocument(sidecarPath, &document, &exists, errorMessage))
        {
            return false;
        }
        if (!exists && !CreateDocument(&document, errorMessage))
        {
            return false;
        }

        if (!ApplyUpdateToDocument(document.Get(), !exists, update, errorMessage))
        {
            if (errorMessage && errorMessage->empty())
            {
                *errorMessage = L"Could not update the XMP sidecar.";
            }
            return false;
        }

        std::string serialized;
        if (!SerializeDocument(document.Get(), &serialized, errorMessage))
        {
            return false;
        }
        return WriteUtf8Atomically(sidecarPath, serialized, errorMessage);
    }
}
