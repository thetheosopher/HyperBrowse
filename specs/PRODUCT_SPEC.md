# HyperBrowse Product Specification (Authoritative)

**Current release:** 2.9.0
**Status:** Current product contract
**Authority:** Source code, smoke tests, and this document define shipped
behavior. Proposed work belongs in [FUTURE-ROADMAP.md](FUTURE-ROADMAP.md) and
must not be described here as implemented until it lands.

## 1. Product Summary

**Working name:** HyperBrowse

HyperBrowse is a native Windows image browser and viewer optimized for very fast browsing of folders containing thousands of images. The product focuses on low-latency interaction, fast thumbnail creation, smooth scrolling, fast full-image viewing, and a familiar Explorer-like layout.

The application is intentionally scoped as a **browser/viewer first** product
rather than an editor or catalog. It competes on browsing speed, viewing speed,
metadata visibility, slideshow workflow, practical file management, batch
conversion, and low-friction culling.

## 2. Core Product Goals

1. Make thumbnail creation the highest-priority performance target.
2. Keep the UI responsive in folders containing thousands of images.
3. Open a separate viewer window quickly on double-click.
4. Use GPU acceleration where it measurably improves throughput or responsiveness.
5. Degrade gracefully on systems without NVIDIA hardware.
6. Keep the UI minimal: menus, status bar, shortcuts, and compact chrome.
7. Support both installed and portable distribution models.

## 3. Supported Platforms

- Windows 10
- Windows 11
- x64 only

## 4. Supported Formats

### Standard image formats
- JPEG / JPG
- PNG
- GIF
- TIFF / TIF
- WebP
- HEIC (`.heic`), when a compatible Windows WIC codec is installed
- JPEG XL (`.jxl`), when a compatible Windows WIC codec is installed

### RAW formats
- Sony ARW
- Canon CR2
- Canon CR3
- Adobe DNG
- Nikon NEF
- Nikon NRW
- Fujifilm RAF
- Panasonic RW2

## 5. Current Feature Scope

### Shipped capabilities
- Folder tree on the left
- Resizable splitter
- Right pane with:
  - thumbnail mode
  - details/list mode
- Status bar showing:
  - folder image count
  - folder total size
  - selected image count
  - selected total size
  - current zoom level while viewer window is active
- Main-window title identifies the active folder path; the status bar surfaces
  view mode, recursive-browsing, and theme state.
- Separate viewer window
- Configurable viewer overlays for file information, image status, full
  metadata, and RGB histogram
- Recursive browsing support, default off
- Folder-tree visibility aligned with Windows Explorer's hidden-folder and
  protected-system-folder settings
- Folder watching / live refresh
- Slideshow
- JPEG orientation adjustment (EXIF metadata-only rotation)
- Batch convert
- Metadata support:
  - EXIF
  - IPTC
  - XMP
- NEF/NRW sibling XMP sidecars support ratings, tags/keywords, color labels,
  title, description, creator, and copyright. Present sidecar ratings and
  keywords override app-local values; absent ones fall back to local metadata.
  Descriptive sidecar values override corresponding embedded metadata, which
  remains the fallback when a sidecar omits them. An explicit XMP rating of
  `0` or an empty keyword list remains meaningful; Reject maps to XMP rating
  `-1`, while Pick is app-local only.
- XMP sidecars are read and written asynchronously, can be backfilled with
  missing ratings and keywords from local metadata, and follow supported
  NEF/NRW file operations. `.xmp` is not a browsable image format.
- JPEG EXIF orientation handling
- Background prefetch of next/previous viewer images
- Dark mode and light mode
- Portable build and installer build
- Two-to-four-image N-up compare with synchronized zoom and pan, ratings, tags,
  structured in-folder filtering, date-taken sorting, and ascending/descending
  sort direction
- Context-aware `0-5` rating shortcuts for selected thumbnails and the focused
  compare tile; `0` clears the rating, and compare-mode ratings temporarily
  take precedence over the viewer's fit/actual-size shortcuts
- Named saved searches through **File > Save Current Filter** and **File > Open
  Saved Search**, with asynchronous load/save and update/rename/delete/reload
  commands. Expressions evaluate the current folder or recursive scope through
  the existing filename/rating/tag filter; `type:raw` uses the supported RAW
  classifier and `type:extension` matches an exact recognized extension.
  Predicates are conjunctive and case-insensitive; unknown/empty type tokens
  remain literal filename terms. Manual edits clear active search identity;
  deleting a saved entry does not clear the displayed filter. A trailing clear
  action is available while the filter is nonempty.
- Inline Save Current Filter icon beside the filter edit, sharing the File
  command and its ready/not-busy/nonempty enablement. Fixed scaled button bounds,
  tooltip, push-button accessibility, and default action use the existing
  command bar. Narrow layouts hide the optional icon to preserve filter space;
  the File command remains available.
- Saved-search persistence under `%LOCALAPPDATA%\HyperBrowse\saved-searches.tsv`:
  versioned strict UTF-8, escaped fields, insertion order, 64 entries, trimmed
  single-line names up to 128 UTF-16 code units, expressions up to 260, and a
  256 KiB input bound. Case-insensitive duplicate names and blank inputs are
  rejected. Exclusive lock/reload/mutate/atomic publication preserves other
  windows' entries; failures retain the prior file/list and appear in the status
  bar. Malformed storage is not silently replaced. Explicit reload refreshes
  another window's changes; no new indexer or metadata extraction is added.
- Copy, move, rename, batch rename (`Ctrl+Shift+R`), delete, permanent delete,
  duplicate, clipboard transfer, shell drag/drop, Quick Actions, paired RAW/JPEG
  operations, taskbar progress, and supported file-operation undo/redo
- Quick Actions deduplicates favorite and recent destinations, asynchronously
  counts destination images, persists last-used times for row hints, and
  accepts in-app thumbnail-to-destination drag filing.
- F2 renames files inline in thumbnail and details views; the rename dialog
  remains available as a fallback.
- Copy/move conflict handling supports overwrite or automatic numeric suffixes;
  planned target names account for existing destination files and collisions
  within the same operation. Same-folder Duplicate selects the next available
  numeric suffix.
- **Tools > File Associations** selects supported image types HyperBrowse
  should open by default; installer Open With registration follows the selected
  current-user or all-users installation scope.
- Multiple viewer windows, viewer display recovery, slideshow transitions, and
  configurable viewer input behavior
- Full-screen Escape defaults to returning to windowed mode; Escape closes a
  windowed viewer. Settings can select Exit Full Screen, Close, Fit Width, Fit
  Height, or Actual Size as the full-screen Escape action.
- XInput gamepad input for browser selection, viewer navigation, zoom and
  smoothed accelerated panning, fit/actual-size toggling, overlay toggling,
  Escape behavior, and Recycle Bin deletion using the existing confirmation
  policy
- Settings page navigation restores keyboard focus, and accessible controls
  expose their names, roles, and state.
- Per-monitor DPI awareness, asynchronous folder-tree child-presence probing,
  stale-result rejection, persistent thumbnail-cache maintenance, diagnostics,
  and smoke-tested Debug/Release packaging paths
- Adaptive resource profiles (`Conservative`, `Balanced`, `Performance`, and
  `Aggressive`) with persisted cache and prefetch overrides in **Tools >
  Settings > Performance**
- A non-modal **Cache Stats** tab in the details panel for asynchronous
  thumbnail, metadata, and persistent-cache usage statistics
- A custom About dialog with version/build identity, display-adapter vendor,
  and A8 startup timings when they have been recorded
- Muted brand-art watermarks for the browser's no-folder state and the viewer's
  no-image state, without replacing loading or error presentations
- A root-aware browser breadcrumb with clickable parent folders and overflow
  navigation for long drive/UNC paths
- An off-by-default **Performance HUD** for live thumbnail decode/queue state,
  sampled scale/cache statistics, and memory pressure
- Incremental folder-tree child insertion with deferred shell-label and
  icon refinement to keep large branches responsive
- Default-on SDR display color management for browser thumbnails, the viewer,
  and all two-to-four-image compare tiles, with a persisted **View > Color
  Management** opt-out and independent per-window monitor profiles

### Deferred or intentionally out of scope
- Heavy image editing
- Annotations / painting
- Cropping workflows
- Contact sheet export
- Animated GIF/WebP playback
- Multipage TIFF navigation
- Per-image zoom/pan persistence
- Drag-and-drop file operations between separate HyperBrowse instances
- Cross-folder indexed search, duplicate finding, face detection, and a
  library/database back end

WebP, HEIC, and JPEG XL are routed through WIC for static decode and
thumbnails. HEIC and JPEG XL decoding depends on a compatible installed Windows
codec. Tools > Diagnostics > Snapshot refreshes bounded, cached WIC discovery
on a worker; opening the window never waits for discovery. Recognition,
decoder creation/missing/discovery failure, and observed thumbnail/full-image
success/failure are separate. Discovery never gates decoding or installs a
codec. Results update the open window; another Snapshot refreshes installation
changes. Successful evidence requires completed pixels and matching decoder
metadata, not an optional filename extension alone. Reset clears decode
observations but retains discovery; redacted exports omit external decoder
names/errors and image paths. `.heif` remains outside the allowlist. The basic
HEIC and JPEG XL fixtures produced thumbnails and rendered in the full viewer
on 2026-11-17 with installed Microsoft codecs. Support remains
codec-dependent; broader format and machine compatibility are not established
by those samples.
GIF and TIFF browsing presents the available first frame or page. Animated playback remains deferred.
See [FUTURE-ROADMAP.md](FUTURE-ROADMAP.md) for proposed work and explicit
product boundaries.

## 6. Main Window Layout

### Left pane
Explorer-style folder tree.

### Center
Resizable vertical splitter.

### Right pane
Supports two modes:

1. **Thumbnail mode**
   - virtualized grid
   - variable thumbnail size
   - optimized for fast scroll + fast selection

2. **Details/List mode**
   - rows with sortable columns
   - intended for power users and fast scanning

### Bottom
Status bar with folder totals, selection totals, and viewer zoom level.

## 7. Browsing Behavior

### Recursive browsing
- Supported
- Default is off
- Can be toggled at runtime
- Affects right-pane enumeration and slideshow navigation scope

### Folder-tree visibility

- The folder tree omits hidden folders unless Windows Explorer's **Show hidden
  files, folders, and drives** setting is enabled.
- Hidden system folders remain omitted unless **Hide protected operating
  system files** is disabled in Explorer.
- The same visibility policy applies to listed child folders and to the
  expandability check; it does not filter the image browser's file list.

### Sorting
Support custom sort options:
- filename
- modified date
- file size
- image dimensions
- type
- random
- date taken

Sort direction (ascending/descending) is implemented and persisted per session.

### Selection modes
Support:
- single selection
- multi-select
- Ctrl-toggle
- Shift-range selection
- rubber-band selection
- keyboard navigation and selection

### Folder watching
- watch current folder for add/remove/update
- update UI incrementally
- preserve selection where practical
- avoid full reload when a smaller delta update is sufficient

### Breadcrumb navigation and empty states

- When a folder is active, the breadcrumb shows its drive or UNC root and
  ancestor folders above the right-side browser content. Activating a segment
  uses the existing folder-load path and synchronizes the tree and history.
- When the path is too long for the available width, the bar keeps the root and
  current folder visible and exposes hidden ancestors through **More parent
  folders**.
- The browser's no-folder state and viewer's no-image state show muted brand
  art above their prompts. Loading, error, filtered-empty, empty-folder, and
  valid-image presentations remain distinct.

### Performance HUD

- Toggle the HUD from **View > Performance HUD** or with `Ctrl+Shift+P`. It is
  off by default and is not persisted.
- Active thumbnail decodes and queued jobs are instantaneous counts. Scale
  time is the average of recorded `thumbnail.scale` timings; cache hit rate is
  derived from the current in-memory thumbnail-cache hit/miss counters. These
  sampled values can be unavailable before samples exist or after diagnostics
  reset.
- Memory pressure reflects the current adaptive pressure state. Refresh and
  display work stop when the HUD is disabled.

## 8. Viewer Window

### Display color

- **View > Color Management** is checked by default and persists per user.
  Missing or invalid settings enable it. Toggling updates the browser and all
  open viewers; newly opened viewers inherit the preference. No shortcut is
  added.
- Each rendering window resolves its own monitor's current-user or system ICC
  association. Movement between equal-DPI monitors, display/settings changes,
  and asynchronous polling refresh only destination-specific output.
- WIC-exposed valid RGB ICC profiles are transformed to that destination;
  untagged sources are sRGB. Malformed/non-RGB profiles, unavailable monitor
  profiles, and transform failures retain untransformed pixels with diagnostics.
  A codec that exposes neither a profile nor ICC metadata is treated as untagged.
- LibRaw processed output is explicitly sRGB. Embedded RAW JPEG previews keep
  their exposed ICC profile. nvJPEG resolves ICC metadata from its original
  encoded bytes using WIC on a worker; legacy RAW cache entries assume sRGB.
- Orientation and canonical source pixels stay unchanged. Conversion uses
  straight-alpha BGRA, restores alpha, and premultiplies once. Low-alpha 8-bit
  round trips can incur rounding.
- Conversion and profile I/O are asynchronous. Prior valid output remains
  visible during refresh; source, profile, setting, and window generations
  prevent obsolete output from replacing current content. Zoom, pan, selection,
  and compare identity are preserved.
- Display caches are per window, limited to 128 entries and 64 MiB for the
  browser or 512 MiB for a viewer. Over-budget images use canonical output and
  record a diagnostic. ICC payloads are limited to 4 MiB; larger profiles select
  unchanged fallback. Shared memory/disk caches never store display pixels.
- HDR tone mapping, soft proofing, print conversion, exports, UI chrome, icons,
  text, and histograms are outside this SDR display feature. Physical display
  accuracy and scaling review remain separate validation gates.

### RAW HDR

- **Tools > Settings > Viewer > Enable RAW HDR** is
  off by default, stored per user, and unavailable without LibRaw. It applies
  to open and new viewers. It requires active Windows HDR on that viewer's
  display and one of the following: Nikon D500 or D7000 14-bit
  lossless-compressed NEF, camera-native Pentax K-5 14-bit Bayer DNG 1.1,
  Nikon D500 lossless Bayer DNG 1.7 from Adobe DNG Converter 17.1 for Windows,
  Canon EOS 7D full-resolution 14-bit Bayer CR2, Canon EOS R6
  full-resolution 14-bit RAW CR3, or Sony a7S III (ILCE-7SM3)
  full-resolution uncompressed 14-bit Bayer ARW. Pentax uses the DNG default
  crop before orientation; Canon and Sony use the active image without the
  smaller inset crop. For DNG, CR2, CR3, and ARW, the HDR frame must match
  the SDR preview's oriented source dimensions. Canon mRAW, sRAW, C-RAW,
  EOS R6 crop mode, compressed Sony ARW, other Sony bodies, and other
  unqualified RAW variants stay in SDR.
- For the qualified Adobe DNGs, a LibRaw-enabled viewer decodes SDR and HDR
  from the same full-resolution active Bayer image rather than treating an
  embedded JPEG as the full image. The full-resolution SDR decode also
  applies with RAW HDR off. Other DNGs, browser thumbnails, and export
  workflows retain their existing decode behavior.
- The single-image viewer shows its normal SDR rendition first. The HDR
  worker prepares linear RGB independently of the SDR color-management
  setting, honors the out-of-process RAW preference, and rejects stale work.
  LibRaw highlight blending reduces false color near clipping; it cannot
  recover the original color of a clipped sensor channel.
- The viewer submits FP16 scRGB and uses the SDR preview's luminance
  distribution to match shadows and midtones at a 240-nit reference white.
  The match requires an opaque sRGB or untagged preview. Brighter source
  tones blend into a 600-nit reference image. At presentation, peaks below
  600 nits use Direct2D tone mapping. Peaks above 600 nits use a smooth
  highlight expansion toward the peak Windows reports, capped at the
  qualified 1,400-nit ceiling. It leaves luminance at and below 240 nits
  unchanged and applies the same gain to all RGB channels. If expansion
  would exceed the memory budget, the viewer keeps
  reference HDR and logs the reason. Monitor changes reuse the prepared
  image when available. RAW HDR budgets one high-precision
  image at a time and does not store HDR pixels in shared or persistent
  thumbnail caches. Browser thumbnails, compare, and slideshow remain SDR.
- The **Image status** overlay identifies `RAW HDR` or `SDR` when enabled.
  Unsupported inputs, inactive HDR, and decode, memory, or presentation
  failures leave the normal SDR rendition and log the cause. HyperBrowse never
  changes Windows display settings.

### Viewer interactions
- next / previous image
- zoom in / out
- fit to window
- actual size / 100%
- pan
- rotate
- slideshow
- full-screen toggle on the viewer's current display
- keyboard shortcuts
- mouse wheel support

### Viewer information overlays

- Four panes are available: **File information**, **Image status**, **Full
  metadata**, and **Histogram**.
- Each pane has separate enabled state for windowed and full-screen viewing.
  Corner, stack order, and importance are configurable; overlay text size has
  small, medium, and large presets.
- When a window is too small, lower-importance panes can be hidden to fit.
  They return when space allows without changing their saved visibility.
- `Tab` toggles all enabled panes without changing individual pane settings.
- The histogram is computed off the UI thread, before monitor-specific
  processing. It plots decoded RGB in SDR, including the focused compare
  image. During RAW HDR presentation the same pane plots a neutral
  luminance trace and three linear RGB channel traces from the prepared
  frame. All four use 256 bins on the same 0-600 reference scale before
  display peak adaptation. Luminance is in nits; channel values use the
  corresponding scRGB levels, with values above the range in the last
  bin. The 240-nit reference-white marker remains. The chart returns to
  RGB alone with SDR fallback.
  Loading and unavailable-data states are explicit.

### Viewer policies
- double-click toggles full screen
- prefer low latency over animated zoom/pan
- reset zoom/pan state for each image
- prefetch next/previous images in background

## 9. File Format Behavior

### JPEG
- always apply EXIF orientation automatically
- support JPEG orientation adjustment (EXIF metadata-only rotation)

### GIF
- use first frame for thumbnails
- animated playback is not currently supported

### TIFF
- browser and viewer currently present the first page only

### Supported RAW formats (ARW / CR2 / CR3 / DNG / NEF / NRW / RAF / RW2)
- support metadata extraction
- support thumbnail generation from embedded preview when available
- support full-image viewing through RAW decode path when supported
- degrade gracefully for unsupported RAW variants
- RAW decode available in-process or out-of-process (via HyperBrowseRawHelper.exe, default)

## 10. Metadata

Expose EXIF, IPTC, and XMP data where available.

For NEF and NRW, read and write a sibling `.xmp` sidecar for ratings, keywords,
color labels, title, description, creator, and copyright. Sidecar ratings and
keywords take precedence when present, including rating `0` and an explicitly
empty keyword list; app-local values supply missing ratings and keywords.
Descriptive sidecar values take precedence over corresponding embedded
metadata, which remains the fallback when omitted. Reject is represented by
XMP rating `-1`, and Pick remains local-only. Read/write and backfill work runs
asynchronously; sidecars follow supported copy, move, rename, and delete
operations.

### Metadata surfaces
- details/list view columns where practical
- image information dialog/panel
- configurable viewer overlays for file information, image status, full
  metadata, and RGB histogram

## 11. Performance Requirements

### Priority order
1. Thumbnail creation speed
2. Smooth scrolling in large folders
3. Viewer open latency
4. Next/previous navigation latency
5. Memory efficiency across the adaptive in-memory and persistent thumbnail
  cache strategies

### Folder scale target
- optimized for folders with thousands of images

### Caching policy
- runtime-adaptive in-memory thumbnail cache sized to host RAM (default ~`min(totalRam/8, availableRam/5)`, clamped 128 MB–1 GB)
- runtime-adaptive metadata cache (default sized from host RAM, clamped 2,048–65,536 entries)
- optional persistent thumbnail cache under `%LOCALAPPDATA%\HyperBrowse\thumbnail-cache`, maintained by one low-priority worker off the UI thread with bounded legacy migration, batched access journaling, idle compaction, and per-shard inspection

### Adaptive resource controls
- **Tools > Settings > Performance** exposes the persisted
  `Conservative`, `Balanced`, `Performance`, and `Aggressive` resource
  profiles. `Balanced` is the default.
- Automatic thumbnail-cache, metadata-cache, persistent-cache, and prefetch
  settings follow the active profile. The profile also sizes worker pools and
  controls viewer lookahead and folder warm-up behavior.
- Users can override thumbnail-cache capacity in megabytes, metadata-cache
  capacity in entries, persistent-cache capacity in megabytes, and prefetch
  depth from 1 through 16 items. **Follow profile** restores the automatic
  value for each setting.
- Memory pressure is sampled by the shell on a low-frequency background path,
  using recovery hysteresis before normal throughput is restored. When
  `dwMemoryLoad >= 85` or available physical memory is below 1 GB, effective
  viewer and browser prefetch depth is reduced to one item, thumbnail and
  metadata workers are throttled, in-memory thumbnail and viewer caches are
  trimmed toward half capacity, and opportunistic disk-thumbnail writes are
  skipped. Pressure state is surfaced in the performance settings and status
  surfaces.
- The details panel's **Cache Stats** tab reports current in-memory thumbnail
  and metadata usage, hit rates, persistent-cache statistics, live queue and
  in-flight decode pressure, scale timing, and the current memory-pressure
  state through asynchronous refreshes without blocking the UI.
- **Trim persistent cache now** performs asynchronous maintenance that removes
  orphaned persistent thumbnails, repairs stale index entries, and evicts
  entries until the configured persistent-cache budget is satisfied. It does
  not change the configured budget or purge the entire cache.
- Persistent-cache maintenance removes entries only when their source file is
  confirmed missing; access-denied or temporarily unavailable source paths are
  retained and reported separately in the cache inspector.

## 12. Distribution

### Required outputs
- installer build
- portable build

## 13. Product Invariants

Every shipped or proposed change must preserve these invariants:
- feels immediate at startup
- remains responsive during large-folder enumeration
- begins showing visible thumbnails quickly
- allows smooth navigation through thousands of items
- opens the viewer window quickly on double-click
- handles mixed-format folders without blocking the UI
- works on systems with and without NVIDIA GPUs
- keeps decode, metadata, cache, filesystem, and shell work off the UI thread
- rejects stale asynchronous results before they mutate a newer folder, viewer,
  or thumbnail request
- preserves valid viewer content during asynchronous image transitions unless
  an explicit error or empty state is required
- keeps public command and message contracts stable unless the product change
  explicitly requires a new contract

## 14. Related Contracts

- [docs/architecture.md](../docs/architecture.md) defines ownership,
  threading, rendering, and lifetime boundaries.
- [docs/user-guide.html](../docs/user-guide.html) provides the user-facing
  current UI and shortcut reference; source and smoke tests remain authoritative
  for behavior.
- [docs/testing.md](../docs/testing.md) defines build, smoke, benchmark, and
  manual validation expectations.
- [FUTURE-ROADMAP.md](FUTURE-ROADMAP.md) contains deferred ideas and their
  acceptance bars; it is not evidence that those ideas are shipped.
