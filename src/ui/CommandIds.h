#pragma once

#include <windows.h>

#include "ui/QuickSend.h"

namespace hyperbrowse::ui::command_ids
{
    inline constexpr UINT ID_FILE_OPEN_FOLDER = 1000;
    inline constexpr UINT ID_FILE_REFRESH_TREE = 1001;
    inline constexpr UINT ID_FILE_EXIT = 1002;
    inline constexpr UINT ID_FILE_IMAGE_INFORMATION = 1003;
    inline constexpr UINT ID_FILE_OPEN_SELECTED = 1004;
    inline constexpr UINT ID_FILE_COPY_SELECTION = 1005;
    inline constexpr UINT ID_FILE_MOVE_SELECTION = 1006;
    inline constexpr UINT ID_FILE_DELETE_SELECTION = 1007;
    inline constexpr UINT ID_FILE_DELETE_SELECTION_PERMANENT = 1008;
    inline constexpr UINT ID_FILE_REVEAL_IN_EXPLORER = 1009;
    inline constexpr UINT ID_FILE_BATCH_CONVERT_SELECTION_JPEG = 1010;
    inline constexpr UINT ID_FILE_BATCH_CONVERT_SELECTION_PNG = 1011;
    inline constexpr UINT ID_FILE_BATCH_CONVERT_SELECTION_TIFF = 1012;
    inline constexpr UINT ID_FILE_BATCH_CONVERT_FOLDER_JPEG = 1013;
    inline constexpr UINT ID_FILE_BATCH_CONVERT_FOLDER_PNG = 1014;
    inline constexpr UINT ID_FILE_BATCH_CONVERT_FOLDER_TIFF = 1015;
    inline constexpr UINT ID_FILE_BATCH_CONVERT_CANCEL = 1016;
    inline constexpr UINT ID_FILE_ROTATE_JPEG_LEFT = 1017;
    inline constexpr UINT ID_FILE_ROTATE_JPEG_RIGHT = 1018;
    inline constexpr UINT ID_FILE_OPEN_CONTAINING_FOLDER = 1019;
    inline constexpr UINT ID_FILE_COPY_PATH = 1020;
    inline constexpr UINT ID_FILE_PROPERTIES = 1021;
    inline constexpr UINT ID_FILE_VIEW_ON_SECONDARY_MONITOR = 1022;
    inline constexpr UINT ID_FILE_RENAME_SELECTED = 1023;
    inline constexpr UINT ID_FILE_TOGGLE_CURRENT_FOLDER_FAVORITE_DESTINATION = 1024;
    inline constexpr UINT ID_FILE_COMPARE_SELECTED = 1025;
    inline constexpr UINT ID_FILE_TOGGLE_PAIRED_RAW_JPEG_OPERATIONS = 1026;
    inline constexpr UINT ID_FILE_BATCH_RENAME_SELECTION = 1027;
    inline constexpr UINT ID_FILE_CLEAR_FAVORITE_DESTINATIONS = 1028;
    inline constexpr UINT ID_FILE_CLEAR_RECENT_FOLDERS = 1029;
    inline constexpr UINT ID_FILE_CLEAR_RECENT_DESTINATIONS = 1038;
    inline constexpr UINT ID_FILE_MOVE_SELECTION_TO_NEW_CHILD_FOLDER = 1039;
    inline constexpr UINT ID_FILE_OPEN_IN_NEW_VIEWER_WINDOW = 1042;
    inline constexpr UINT ID_VIEW_NAVIGATE_BACK_FOLDER = 1049;
    inline constexpr UINT ID_VIEW_NAVIGATE_FORWARD_FOLDER = 1050;
    inline constexpr UINT ID_VIEW_GO_TO_ITEM_NUMBER = 1053;
    inline constexpr UINT ID_VIEW_NAVIGATE_PARENT_FOLDER = 1052;

    inline constexpr UINT CommandIdFromXButton(UINT xButton) noexcept
    {
        return xButton == XBUTTON1 ? ID_VIEW_NAVIGATE_BACK_FOLDER
            : xButton == XBUTTON2 ? ID_VIEW_NAVIGATE_FORWARD_FOLDER
            : 0;
    }

    inline constexpr UINT ID_FILE_COPY_FILES_TO_CLIPBOARD = 1087;
    inline constexpr UINT ID_FILE_PASTE_FILES = 1088;
    inline constexpr UINT ID_FILE_SELECT_ALL = 1089;
    inline constexpr UINT ID_FILE_MINIMIZE = 1090;
    inline constexpr UINT ID_FILE_COPY_IMAGE_PIXELS = 1091;
    inline constexpr UINT ID_FILE_DUPLICATE_SELECTION = 1092;
    inline constexpr UINT ID_EDIT_UNDO = 1093;
    inline constexpr UINT ID_EDIT_REDO = 1094;
    inline constexpr UINT ID_FILE_QUICK_SEND_MOVE = 1095;
    inline constexpr UINT ID_FILE_QUICK_SEND_COPY = 1096;
    inline constexpr UINT ID_FILE_RESUME_FILING = 1300;
    inline constexpr UINT ID_FILE_SAVE_CURRENT_FILTER = 1301;
    inline constexpr UINT ID_FILE_UPDATE_SAVED_SEARCH = 1302;
    inline constexpr UINT ID_FILE_RENAME_SAVED_SEARCH = 1303;
    inline constexpr UINT ID_FILE_DELETE_SAVED_SEARCH = 1304;
    inline constexpr UINT ID_FILE_RELOAD_SAVED_SEARCHES = 1305;
    inline constexpr UINT ID_FILE_OPEN_SAVED_SEARCH_BASE = 1400;
    inline constexpr UINT ID_FILE_OPEN_SAVED_SEARCH_LAST = ID_FILE_OPEN_SAVED_SEARCH_BASE + 63;
    inline constexpr UINT ID_FILE_ASSOCIATIONS = 1097;
    inline constexpr UINT ID_EDIT_CUT = 1098;
    inline constexpr UINT ID_EDIT_CLOSE_MAIN_WINDOW_ON_ESCAPE = 1099;
    inline constexpr UINT ID_FILE_ESCAPE = 1051;
    inline constexpr UINT ID_FILE_SET_RATING_0 = 1080;
    inline constexpr UINT ID_FILE_SET_RATING_1 = 1081;
    inline constexpr UINT ID_FILE_SET_RATING_2 = 1082;
    inline constexpr UINT ID_FILE_SET_RATING_3 = 1083;
    inline constexpr UINT ID_FILE_SET_RATING_4 = 1084;
    inline constexpr UINT ID_FILE_SET_RATING_5 = 1085;
    inline constexpr UINT ID_FILE_EDIT_TAGS = 1086;
    inline constexpr UINT ID_FILE_SET_RATING_REJECT = 1470;
    inline constexpr UINT ID_FILE_SET_COLOR_LABEL_CLEAR = 1471;
    inline constexpr UINT ID_FILE_SET_COLOR_LABEL_RED = 1472;
    inline constexpr UINT ID_FILE_SET_COLOR_LABEL_YELLOW = 1473;
    inline constexpr UINT ID_FILE_SET_COLOR_LABEL_GREEN = 1474;
    inline constexpr UINT ID_FILE_SET_COLOR_LABEL_BLUE = 1475;
    inline constexpr UINT ID_FILE_SET_COLOR_LABEL_PURPLE = 1476;
    inline constexpr UINT ID_FILE_TOGGLE_PICK = 1477;
    inline constexpr UINT ID_FILE_EDIT_XMP_METADATA = 1478;
    inline constexpr UINT ID_FILE_BACKFILL_XMP = 1479;
    inline constexpr UINT ID_FILE_OPEN_RECENT_FOLDER_BASE = 1030;
    inline constexpr UINT ID_FILE_OPEN_RECENT_FOLDER_LAST = 1037;
    inline constexpr UINT ID_FILE_COPY_SELECTION_BROWSE = 1040;
    inline constexpr UINT ID_FILE_NEW_FOLDER = 1041;
    inline constexpr UINT ID_FILE_COPY_SELECTION_FAVORITE_BASE = 1100;
    inline constexpr UINT ID_FILE_COPY_SELECTION_FAVORITE_LAST = ID_FILE_COPY_SELECTION_FAVORITE_BASE
        + static_cast<UINT>(kQuickSendShortcutCount) - 1;
    inline constexpr UINT ID_FILE_COPY_SELECTION_RECENT_BASE = 1140;
    inline constexpr UINT ID_FILE_COPY_SELECTION_RECENT_LAST = 1147;
    inline constexpr UINT ID_FILE_MOVE_SELECTION_BROWSE = 1060;
    inline constexpr UINT ID_FILE_MOVE_SELECTION_FAVORITE_BASE = 1150;
    inline constexpr UINT ID_FILE_MOVE_SELECTION_FAVORITE_LAST = ID_FILE_MOVE_SELECTION_FAVORITE_BASE
        + static_cast<UINT>(kQuickSendShortcutCount) - 1;
    inline constexpr UINT ID_FILE_MOVE_SELECTION_RECENT_BASE = 1190;
    inline constexpr UINT ID_FILE_MOVE_SELECTION_RECENT_LAST = 1197;

    inline constexpr UINT ID_VIEW_THUMBNAILS = 2001;
    inline constexpr UINT ID_VIEW_DETAILS = 2002;
    inline constexpr UINT ID_VIEW_RECURSIVE = 2003;
    inline constexpr UINT ID_VIEW_THEME_LIGHT = 2101;
    inline constexpr UINT ID_VIEW_THEME_DARK = 2102;
    inline constexpr UINT ID_VIEW_NVJPEG_ACCELERATION = 2103;
    inline constexpr UINT ID_VIEW_LIBRAW_OUT_OF_PROCESS = 2104;
    inline constexpr UINT ID_VIEW_PERSISTENT_THUMBNAIL_CACHE = 2105;
    inline constexpr UINT ID_VIEW_DEFAULT_VIEWER_SECONDARY_MONITOR = 2106;
    inline constexpr UINT ID_VIEW_PERSISTENT_THUMBNAIL_CACHE_MANAGER = 2107;
    inline constexpr UINT ID_VIEW_SINGLE_INSTANCE = 2108;
    inline constexpr UINT ID_VIEW_THUMBNAIL_SIZE_96 = 2110;
    inline constexpr UINT ID_VIEW_THUMBNAIL_SIZE_128 = 2111;
    inline constexpr UINT ID_VIEW_THUMBNAIL_SIZE_160 = 2112;
    inline constexpr UINT ID_VIEW_THUMBNAIL_SIZE_192 = 2113;
    inline constexpr UINT ID_VIEW_THUMBNAIL_SIZE_256 = 2114;
    inline constexpr UINT ID_VIEW_THUMBNAIL_SIZE_320 = 2115;
    inline constexpr UINT ID_VIEW_THUMBNAIL_SIZE_360 = 2116;
    inline constexpr UINT ID_VIEW_THUMBNAIL_SIZE_420 = 2117;
    inline constexpr UINT ID_VIEW_THUMBNAIL_SIZE_480 = 2118;
    inline constexpr UINT ID_VIEW_THUMBNAIL_SIZE_560 = 2119;
    inline constexpr UINT ID_VIEW_THUMBNAIL_SIZE_640 = 2120;
    inline constexpr UINT ID_VIEW_THUMBNAIL_LAYOUT_COMPACT = 2121;
    inline constexpr UINT ID_VIEW_THUMBNAIL_DETAILS = 2122;
    inline constexpr UINT ID_VIEW_SHOW_SUBFOLDERS = 2123;
    inline constexpr UINT ID_VIEW_THUMBNAIL_SIZE_INCREASE = 2124;
    inline constexpr UINT ID_VIEW_THUMBNAIL_SIZE_DECREASE = 2125;
    inline constexpr UINT ID_VIEW_SORT_FILENAME = 2201;
    inline constexpr UINT ID_VIEW_SORT_MODIFIED = 2202;
    inline constexpr UINT ID_VIEW_SORT_SIZE = 2203;
    inline constexpr UINT ID_VIEW_SORT_DIMENSIONS = 2204;
    inline constexpr UINT ID_VIEW_SORT_TYPE = 2205;
    inline constexpr UINT ID_VIEW_SORT_RANDOM = 2206;
    inline constexpr UINT ID_VIEW_SORT_DATETAKEN = 2207;
    inline constexpr UINT ID_VIEW_SORT_RATING = 2208;
    inline constexpr UINT ID_VIEW_SORT_TAGS = 2209;
    inline constexpr UINT ID_VIEW_SORT_DIRECTION = 2210;
    inline constexpr UINT ID_VIEW_DETAILS_STRIP = 2211;
    inline constexpr UINT ID_VIEW_VIEWER_MOUSE_WHEEL_ZOOM = 2212;
    inline constexpr UINT ID_VIEW_VIEWER_MOUSE_WHEEL_NAVIGATE = 2213;
    inline constexpr UINT ID_VIEW_VIEWER_DETAIL_OVERLAYS = 2214;
    inline constexpr UINT ID_VIEW_PRESSURE_STATE_STATUS = 2215;
    inline constexpr UINT ID_VIEW_PAIRED_RAW_JPEG_PREFER_JPEG = 2216;
    inline constexpr UINT ID_VIEW_PAIRED_RAW_JPEG_PREFER_RAW = 2217;
    inline constexpr UINT ID_VIEW_VIEWER_OVERLAY_TEXT_SMALL = 2218;
    inline constexpr UINT ID_VIEW_VIEWER_OVERLAY_TEXT_MEDIUM = 2219;
    inline constexpr UINT ID_VIEW_VIEWER_OVERLAY_TEXT_LARGE = 2220;
    inline constexpr UINT ID_VIEW_VIEWER_FULL_METADATA = 2221;
    inline constexpr UINT ID_VIEW_USE_SLIDESHOW_TRANSITION = 2222;
    inline constexpr UINT ID_VIEW_APP_TEXT_SIZE_SMALL = 2223;
    inline constexpr UINT ID_VIEW_APP_TEXT_SIZE_MEDIUM = 2224;
    inline constexpr UINT ID_VIEW_APP_TEXT_SIZE_LARGE = 2225;
    inline constexpr UINT ID_VIEW_PERFORMANCE_HUD = 2226;
    inline constexpr UINT ID_VIEW_COLOR_MANAGEMENT = 2227;
    inline constexpr UINT ID_VIEW_SLIDESHOW_SELECTION = 2301;
    inline constexpr UINT ID_VIEW_SLIDESHOW_FOLDER = 2302;
    inline constexpr UINT ID_VIEW_SLIDESHOW_SETTINGS = 2307;
    inline constexpr UINT ID_VIEW_SETTINGS = 2308;
    inline constexpr UINT ID_ACTION_SORT_MENU = 2401;
    inline constexpr UINT ID_ACTION_THUMBNAIL_SIZE_MENU = 2402;
    inline constexpr UINT ID_ACTION_THEME_MENU = 2403;
    inline constexpr UINT ID_ACTION_FILTER_EDIT = 2404;
    inline constexpr UINT ID_ACTION_CLEAR_FILTER = 2405;

    inline constexpr UINT ID_HELP_ABOUT = 9001;
    inline constexpr UINT ID_HELP_DIAGNOSTICS_SNAPSHOT = 9002;
    inline constexpr UINT ID_HELP_DIAGNOSTICS_RESET = 9003;
    inline constexpr UINT ID_HELP_PERFORMANCE_PROFILE_CONSERVATIVE = 9004;
    inline constexpr UINT ID_HELP_PERFORMANCE_PROFILE_BALANCED = 9005;
    inline constexpr UINT ID_HELP_PERFORMANCE_PROFILE_PERFORMANCE = 9006;
    inline constexpr UINT ID_HELP_PERFORMANCE_PROFILE_AGGRESSIVE = 9007;
    inline constexpr UINT ID_HELP_PERFORMANCE_SETTINGS = 9008;
    inline constexpr UINT ID_HELP_USER_GUIDE = 9009;
    inline constexpr UINT ID_HELP_KEYBOARD_SHORTCUTS = 9010;
    inline constexpr UINT ID_HELP_DIAGNOSTICS_EXPORT = 9011;
    inline constexpr UINT ID_ABOUT_OPEN_GITHUB = 9101;
    inline constexpr UINT ID_ABOUT_OPEN_SUPPORT = 9102;
}
