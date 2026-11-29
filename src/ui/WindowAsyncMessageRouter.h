#pragma once

#include <windows.h>

#include <functional>
#include <optional>

namespace hyperbrowse::ui
{
    class WindowAsyncMessageRouter final
    {
    public:
        using NoArgumentHandler = std::function<LRESULT()>;
        using WParamHandler = std::function<LRESULT(WPARAM)>;
        using LParamHandler = std::function<LRESULT(LPARAM)>;
        using WParamLParamHandler = std::function<LRESULT(WPARAM, LPARAM)>;

        struct MessageIds
        {
            UINT externalLaunch{};
            UINT memoryPressureSampled{};
            UINT persistentThumbnailCacheMaintenance{};
            UINT deferredMenuState{};
        };

        struct Handlers
        {
            LParamHandler onFolderEnumeration;
            LParamHandler onFolderTreeEnumeration;
            LParamHandler onFolderWatch;
            WParamLParamHandler onBrowserPaneState;
            WParamLParamHandler onBrowserPaneOpenItem;
            WParamLParamHandler onBrowserPaneInlineRename;
            WParamLParamHandler onBrowserPaneContextMenu;
            WParamLParamHandler onBrowserPaneQuickSendDrag;
            LParamHandler onBatchConvert;
            LParamHandler onImageCommand;
            LParamHandler onFileOperation;
            LParamHandler onFileOperationConflictPlan;
            LParamHandler onFileOperationProgress;
            NoArgumentHandler onUserMetadataSaveError;
            LParamHandler onXmpSidecarUpdate;
            NoArgumentHandler onSavedSearchChanged;
            LParamHandler onDetailsPanelThumbnail;
            LParamHandler onQuickAccessDirectoryMetadata;
            WParamLParamHandler onViewerZoom;
            WParamLParamHandler onViewerActivity;
            WParamHandler onViewerCurrentItemChanged;
            WParamLParamHandler onViewerDeleteRequested;
            WParamLParamHandler onViewerQuickSendRequest;
            WParamHandler onViewerStartFolderSlideshow;
            WParamLParamHandler onViewerContextMenuCommand;
            LParamHandler onViewerDroppedFile;
            WParamHandler onViewerClosed;
            LParamHandler onExternalLaunch;
            LParamHandler onMemoryPressureSampled;
            WParamHandler onPersistentThumbnailCacheMaintenance;
            NoArgumentHandler onDeferredMenuState;
        };

        WindowAsyncMessageRouter() = default;
        WindowAsyncMessageRouter(const WindowAsyncMessageRouter&) = delete;
        WindowAsyncMessageRouter& operator=(const WindowAsyncMessageRouter&) = delete;

        void Configure(Handlers handlers);
        void Configure(MessageIds messageIds, Handlers handlers);
        std::optional<LRESULT> Handle(UINT message, WPARAM wParam, LPARAM lParam) const;

    private:
        MessageIds messageIds_;
        Handlers handlers_;
    };
}
