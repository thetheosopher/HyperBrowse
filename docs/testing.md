# HyperBrowse Testing Guide

## Test layers

### Build validation

The normal development configuration is the `vs2026-x64` CMake preset. It uses the Visual Studio 2026 generator, x64 architecture, and builds tests by default.

```powershell
cmake --preset vs2026-x64 -DHYPERBROWSE_BUNDLE_CUDA_REDIST=OFF
cmake --build --preset debug --target HyperBrowse
cmake --build --preset debug --target HyperBrowseTests HyperBrowsePerformanceBenchmark
```

Use the Release preset for release-sensitive changes:

```powershell
cmake --build --preset release --target HyperBrowse
cmake --build --preset release --target HyperBrowseTests HyperBrowsePerformanceBenchmark
```

Cloud GitHub Actions are currently held by user choice and the workflow is
manually disabled. Do not enable, dispatch, push, or open a PR to run validation
without fresh authorization. The workflow's configured matrix describes
Debug/Release and optional-nvJPEG fallback coverage, not evidence of a current
cloud run. Validate locally. The VS Code build task configures with `--fresh`;
keep CUDA bundling off for normal development and avoid the packaging target.

### Local quality gate (`tools\Check.ps1`)

`tools\Check.ps1` is the supported no-cloud gate. It never calls a hosted
service, streams each step's output, prints a PASS/FAIL summary, and exits 1 on
any failure. It runs under Windows PowerShell 5.1 or PowerShell 7.

| Command | What it runs |
|---|---|
| `.\tools\Check.ps1` | Configure, build Debug (`HyperBrowse`, `HyperBrowseTests`), full Debug CTest |
| `.\tools\Check.ps1 -Quick` | Debug build plus the focused subset `Policy\|ThemeTokens\|Thumbnail\|JpegOrientation\|ItemNumberNavigation` (seconds, no desktop needed) |
| `.\tools\Check.ps1 -Release` | Release build and full Release CTest |
| `.\tools\Check.ps1 -Asan` | AddressSanitizer boundary-fuzz build in `build-asan` and the two fuzz tests (see "Sanitizer and fuzz policy") |
| `.\tools\Check.ps1 -Tidy` | clang-tidy over `.cpp` files changed since `-Since HEAD`; add `-All` for every source |
| `.\tools\Check.ps1 -Perf` | Advisory local benchmark comparison (`tools\CheckPerf.ps1`) |

`-Filter <regex>` replaces the CTest `-R` pattern; a pattern that matches no
test fails the gate. `-Asan`, `-Tidy` and `-Perf` run on their own; combine
them with `-Quick` or `-Release` to also run a build gate.

The full and Release gates drive the UI smokes, so they preflight the desktop
and stop when `LogonUI` is running (locked session) or the primary display is
below 1920x1080 (for example a KVM fallback). `-Quick` skips the check, and
`-SkipDesktopCheck` bypasses it deliberately. Run the full gates on an unlocked
session with the large display attached.

`-Tidy` configures a separate Ninja build in `build-tidy` (the Visual Studio
generator cannot export a compile database), imports the Visual Studio x64
environment, and runs clang-tidy in parallel (`-TidyJobs`) with the repository
`.clang-tidy`. Per-file logs and `tidy-summary.txt` are written to
`build-tidy`. Header-only changes are not seen in the changed-files mode; use
`-All` after editing headers.

**Tidy baseline (2026-10-24, `-Tidy -All`): 199 findings in 142 files.** The
noisy `bugprone-easily-swappable-parameters` and `performance-no-int-to-ptr`
(Win32 handle and `MAKEINTRESOURCE` idioms) checks are disabled in
`.clang-tidy`. The largest remaining groups are `narrowing-conversions` (33),
`unnecessary-value-param` (22), `suspicious-stringview-data-usage` (21),
`exception-escape` (17), `unused-return-value` (15), `implicit-widening` (13)
and `integer-division` (13). Triage so far:

- All 15 `unused-return-value` findings are intentional `unique_ptr::release()`
  ownership hand-offs to Win32 message parameters.
- The `not-null-terminated-result` in `ClipboardFileTransfer.cpp` is a false
  positive (the length is carried explicitly).
- All 7 `unchecked-optional-access` findings are in `tests/smoke_policy.cpp` and
  follow explicit presence checks.
- The `empty-catch` in `WicCodecReadinessService.cpp` is a classified
  `catch (...)` (see the code-quality plan, Phase 1).
- `MainWindowFileOps.cpp` has one genuinely unused local (`undoDestination`).

Treat the baseline as the bar: new work should not add findings in the files it
touches. Fix the rest opportunistically rather than in a sweep.

An opt-in pre-push hook that runs `Check.ps1 -Quick` is provided at
`tools\hooks\pre-push.sample`. It is not installed automatically; the file
header explains how to copy it into `.git\hooks`.

### Smoke and integration tests

Run the CTest presets:

```powershell
ctest --preset debug-tests
ctest --preset release-tests
```

The current test target registers:

- `HyperBrowseSmoke`
- `HyperBrowseSingleInstanceSmoke`
- `HyperBrowsePerformanceBenchmark`
- `HyperBrowseJpegOrientationSmoke`
- `HyperBrowseFolderHistorySmoke`
- `HyperBrowseFolderWatchSmoke`
- `HyperBrowseFileOperationMediaCacheSmoke`
- `HyperBrowseViewerFitSmoke`
- `HyperBrowseViewerOverlaySmoke`
- `HyperBrowseViewerInteractionSmoke`
- `HyperBrowseViewerDeleteFocusSmoke`
- `HyperBrowseRuntimePolicySmoke`
- `HyperBrowseGamepadPolicySmoke`
- `HyperBrowseCompareSessionPolicySmoke`
- `HyperBrowseColorManagementSmoke`
- `HyperBrowseCodecReadinessSmoke`
- `HyperBrowseCodecReadinessWindowSmoke`
- `HyperBrowseSavedSearchSmoke`
- `HyperBrowseThumbnailPersistenceSmoke`
- `HyperBrowseThumbnailPathSafetySmoke`
- `HyperBrowseThumbnailMaintenanceSmoke`
- `HyperBrowseThumbnailStaleCompletionSmoke`
- `HyperBrowseThumbnailFailureSmoke`
- `HyperBrowseFileRenameSmoke`
- `HyperBrowseInlineRenameSmoke`
- `HyperBrowseWindowChromeSmoke`
- `HyperBrowseQuickSendSmoke`
- `HyperBrowseFileOperationSmoke`
- `HyperBrowseAppTextSizeSmoke`
- `HyperBrowseFolderTreeRestoreSmoke`
- `HyperBrowseFolderTreeLargeSmoke`
- `HyperBrowseAccessibilitySmoke`
- `HyperBrowseDialogGeometrySmoke`
- `HyperBrowseSettingsSmoke`
- `HyperBrowseMultiViewerSettingsSmoke`
- `HyperBrowseItemNumberNavigationSmoke`
- `HyperBrowseUserMetadataSmoke`
- `HyperBrowseExternalDropTargetSmoke`
- `HyperBrowseMenuMetricsSmoke`
- `HyperBrowseResponsivePanelSmoke`
- `HyperBrowseThemeTokensSmoke`

`HyperBrowsePerformanceBenchmark` writes a JSON snapshot but does not enforce hosted-runner budgets by itself. When `HYPERBROWSE_BUILD_FUZZ_TESTS=ON`, CMake also registers `HyperBrowsePersistentCacheFuzz` and `HyperBrowseRawHelperProtocolFuzz`; these optional boundary tests are absent from normal builds rather than registered as disabled tests.

`HyperBrowseSettingsSmoke` inspects the Settings `IAccessible` tree and exercises
accessible focus, tab selection, page-focus restoration, and the automatic
thumbnail-cache checked/unavailable state transition. `HyperBrowseAccessibilitySmoke`
covers the main-window provider. These tests provide the recorded automated accessibility coverage. A separate
manual screen-reader and Inspect/UI Automation sign-off is not a release
requirement per the owner (2026-11-21).

`HyperBrowseInlineRenameSmoke` exercises F2 editing in both browser views,
filename-stem selection, Enter and Tab commits, focus-loss commit, Escape
cancellation, modal fallback, and asynchronous browser-model refresh.

`HyperBrowseWindowChromeSmoke` verifies the full-path title and its accessible
name remain stable across view, recursive-browsing, and theme changes. It also
checks the status strip's accessible state summary, independent titles for
multiple windows, narrow-window geometry, and the preparation-to-completion
status of Duplicate.

`HyperBrowseFolderWatchSmoke` holds an old watcher inside a simulated slow
directory open. Stopping and replacing the watch must take under 250 ms, and
only the latest request may open its folder and deliver updates.

`HyperBrowseViewerOverlaySmoke` holds a replacement decode to verify that the
250 ms notice repaints over the existing image without flashing for fast work.
It also checks file-operation feedback updates and cleanup.

`HyperBrowseQuickSendSmoke` verifies favorite/recent row deduplication,
background image counts, per-destination last-use persistence, tooltip and
accessible-description text, and a real thumbnail-to-row file operation.

`HyperBrowseSmoke` also verifies that compare rating/tag owner requests identify
the focused viewer and that the associated per-file updates survive the
`UserMetadataStore` flush/reopen lifecycle without changing the other tile.

Smoke processes isolate registry settings, the default persistent cache, and
saved searches.
`HYPERBROWSE_SETTINGS_REGISTRY_PATH` selects the per-process registry key;
`HYPERBROWSE_THUMBNAIL_CACHE_DIRECTORY` selects a generated temporary cache root
inherited by child applications. Explicit cache-directory constructor arguments
still take precedence. `HYPERBROWSE_SAVED_SEARCH_DIRECTORY` selects a generated
saved-search profile under the same temporary root; explicit store directories
still win. The harness checks cache precedence and removes only its own
key and cache root on normal completion. It never purges the user's live cache.
The shared message pumps process at most 64 messages per deadline check so
continuous repaint cannot indefinitely postpone assertions or timed steps.
Combined smoke, viewer interaction, single-instance, and color smoke have
120-second CTest timeouts. `HyperBrowseSingleInstanceSmoke` runs the existing
idle-client and resident-mode scenarios through `--single-instance`, retaining
the five-second application-exit assertion.

The `vs2026-x64` development preset explicitly sets `HYPERBROWSE_BUILD_FUZZ_TESTS=OFF`. An opt-in configuration may set it to `ON`; building `HyperBrowseTests` then builds `HyperBrowseBoundaryFuzz` before the two boundary tests are run.

On a machine with a supported NVIDIA GPU, prove that the configured runtime performs an actual decode, rather than only compiling the nvJPEG path, with:

```powershell
.\build-release-package\tests\Release\HyperBrowseTests.exe --nvjpeg-hardware C:\path\to\fixture.jpg
```

Run this command from a CUDA-bundled build tree so `cudart64_12.dll` and `nvjpeg64_12.dll` are beside the test executable. A successful exit means an nvJPEG decode completed on the available CUDA device; the normal CTest matrix continues to allow WIC fallback on hosts without suitable hardware.

The tests cover model/service behavior and selected application/viewer state without requiring every workflow to be driven through a live desktop session. The full smoke also exercises persistent-cache sharding, atomic entry replacement, bounded legacy flat-layout migration, restart loading, malformed index paths, corruption cleanup, source-missing maintenance, asynchronous statistics/compact/purge callbacks, per-shard statistics, adjacent invalidation coalescing, and pressure-mode store suppression. Add focused coverage to the matching `tests/smoke_*.cpp` area file (shared helpers live in `tests/smoke_support.h`, exported scenarios are declared in `tests/smoke_scenarios.h`, and `tests/smoke.cpp` holds the command-line dispatcher) when a change can be exercised deterministically there.

### Saved-search checks

`HyperBrowseSavedSearchSmoke` runs `smoke_saved_search.cpp` through `--saved-searches`,
with a 120-second timeout. It covers RAW-family and exact-extension predicates,
mixed rating/tag/name terms, case/dot normalization, conjunction, literal
unsupported tokens, filter clearing, and thumbnail/details presentation.
Store checks cover missing files, Unicode/escaped UTF-8 round trips, stable
order, restart, blank/oversized values, duplicate names, rename/update/delete,
stale store instances, record/file bounds, invalid UTF-8/version/escapes/rows,
exclusive-lock contention, failed atomic replacement, and temporary cleanup.
Controller checks cover bounded requests, worker errors, late active-identity
rejection, explicit refresh, restart, and shutdown. The native-window check
drives Save/Rename/Update/Delete through bounded dialog response timers,
reopens after restart, and verifies that reload never overwrites a manual
filter. These checks use only the generated saved-search namespace and do not
modify the user's profile or require an optional codec.

The first integrated Debug saved-search gate passed on 2026-09-30 (3.26 s).
Final B5 core-menu validation on the same date built the Debug/Release app,
tests, and benchmark targets with tests on, fuzz off, and CUDA bundling off:

| Preset | Result | Total Time | Saved-Search Smoke |
| --- | --- | --- | --- |
| `debug-tests` | 28/28 passed | 75.26 s | 1.73 s |
| `release-tests` | 28/28 passed | 50.40 s | 1.69 s |

All six exact application/test/benchmark binaries were confirmed newer than
the touched implementation/test sources. An editor-save timestamp mismatch
required one final Debug rebuild before recording these results. Initial
combined/viewer timeouts exposed a native exception-teardown lifetime defect:
window destruction could refresh the display profile after its borrowed
executor was released. Explicit display-service shutdown now precedes that
release; color smoke covers late requests after executor retirement. Temporary
probes and timeout overrides were removed, and the original viewer pixel
assertions were unchanged at that core-menu checkpoint;
the B4 results below remain historical pre-B5 evidence. No cloud, packaging,
commit, or push operation ran for this checkpoint.

The subsequent B5 inline-Save/C5 checkpoint passed all 28 tests in Debug
(55.04 s; saved-search smoke 1.71 s) and Release (50.63 s; saved-search smoke
1.65 s). `HyperBrowseTests --command-bar` directly exercises view-command
routing, log-directory resolution, and toolbar layout/state; `--runtime` is
not a substitute for those cases. Policy checks cover narrow/wide layouts at
96/144/192 DPI metrics and all text sizes. Saved-search smoke verifies a
nonblank Save bitmap, accessible name/role/default action, empty/busy states,
and the existing dialog/restart workflow. Its native fixture explicitly
restores a maximized startup window before requesting wide geometry.

Open Log Folder tests inject the launch callback and cover the logger's actual
parent plus Unicode, relative, and UNC paths without opening Explorer. The
viewer metadata pixel check now samples the fixed top-right panel interior,
away from content-height variation and the centered transient toast; the
strict visibility comparisons remain. Rendered checks failed intermittently
while the user was KVM-away and passed on return, including both final full
presets. This is live-session software evidence, not physical color/DPI sign-off.

### HEIC/JPEG XL readiness checks

`HyperBrowseCodecReadinessSmoke` uses an injected provider for missing, both
ready states, discovery failure/recovery, cached reads, bounded Unicode text,
busy rejection, concurrent decode observations, shutdown, and late-result
rejection. `HyperBrowseCodecReadinessWindowSmoke` drives the native diagnostics
window through pending/ready/missing/failure/refresh and close-while-busy states.
Both have 30-second CTest timeouts and reuse existing bounded test pumps.

Generated fixtures use the original `kColorFixturePixels` and WIC PNG encoder
in `smoke_decode.cpp`, deliberately saved under `.heic`/`.jxl` filenames to
reject false optional-codec evidence. Malformed fixtures contain original
ASCII text and verify both WIC failure/error contracts. Neither fixture is a
real HEIC or JPEG XL image. Injected export checks ensure path-bearing decoder
names/errors are excluded while state/outcome rows remain. Color and RAW/WIC/
nvJPEG fallback gates remain unchanged.

For real installed discovery, run `HyperBrowseTests --codec-inventory` from
the normal Debug or Release test directory. This is an explicit worker-backed
inventory, not a standard deterministic CTest or a successful image-decode gate.
The 2026-09-30 inventory recorded Microsoft HEIF and JPEG XL decoders, but
thumbnail/full-image outcomes were `Not observed`. On 2026-11-17, the Debug
application was manually opened on one real fixture of each format. The
CC0 1.0 ([license](https://heic.fyi/samples/LICENSE.txt))
[`basic-8bit-srgb.heic`](https://heic.fyi/samples/basic-8bit-srgb.heic)
(1600 x 1200 HEVC Main Still Picture, 8-bit 4:2:0; SHA-256
`3fe7d32e5568f8bfd6b5d3290e61ac9b964d08464d388fa064f69cddddfee82c`) and
OpenPrinting's Apache-2.0 ([license](https://github.com/OpenPrinting/sample-files/blob/main/LICENSE))
[`4x6-landscape-photo-srgb.jxl`](https://github.com/OpenPrinting/sample-files/blob/main/jxl/4x6-landscape-photo-srgb.jxl)
(234,933 bytes; SHA-256
`CE10D94C01A690227EE5CC5DE7B261A4CB27FAE90950390A691767242E9F8F8E`) both
produced browser thumbnails and rendered in the full viewer. The installed
packages were Microsoft HEIF Image Extension 1.2.62.0, HEVC Video Extension
2.5.48.0, and JPEG XL Image Extension 1.2.68.0 (WIC decoder
10.0.26100.1). This closes the manual fixture gate for these files on this
codec configuration only; broader compatibility and `.heif` support remain
unverified/excluded. The downloaded samples were kept outside `tests`, so the
automated CTest suite still does not bundle real optional-codec fixtures.

At codec-readiness delivery, normal Debug/Release app, smoke, and benchmark
targets built; full presets passed 30/30 (56.05 s / 52.66 s). The initial Debug
full run passed 29/30 and failed the existing startup viewer Escape/Fit Height
assertion. The unchanged combined smoke then passed (22.22 s), followed by the
exact full Debug pass. No viewer/keyboard fix, skipped assertion, or timeout
increase was used. The latest full Debug and Release CTest suites passed 40/40
on 2026-11-17. Native display/focus sensitivity remains a test risk, not a
codec issue proven by this observation. Tests remained on, fuzz/CUDA bundling
off; no cloud, packaging, commit, or dependency installation ran.

### SDR display-color checks

`HyperBrowseColorManagementSmoke` reuses `smoke_decode.cpp` and `smoke_settings.cpp`.
It generates original RGB matrix/TRC ICC profiles and WIC PNG/TIFF fixtures;
no downloaded assets, installed monitor association, GPU, optional codec, or
network is required. Expected 8-bit RGB tolerances are 3 levels (4 for the
oriented alpha fixture), with exact alpha and unchanged canonical pixels.

Coverage includes embedded/untagged source contexts, malformed/non-RGB TIFF
ICC metadata, unavailable/invalid destinations, transform failure diagnostics,
LibRaw helper/disk source-context round trips and legacy RAW/nvJPEG sRGB rules,
GPU-independent encoded-byte ICC extraction, double-conversion rejection,
independent destination pixels, equal-DPI identity changes, stationary profile
replacement, toggle generations, source invalidation, bounded memory and source
lifetime, browser/single-viewer/all compare paint paths, rapid navigation and
index reuse, display recovery,
nonblocking close during lookup, persisted opt-out startup, propagation to all
viewers, late requests after a borrowed executor is retired, and the native
popup's accessible name/role/checked state. Native WIC
PNG encoders may omit malformed ICC contexts; TIFF fixtures explicitly write
the ICC metadata tag so those tests do not accidentally exercise untagged data.
The color smoke has a 120-second CTest timeout; its message pump checks deadlines
between bounded batches rather than draining an unbounded repaint stream.

B4 final local validation on 2026-09-30: Debug and Release application, tests,
and benchmark targets built successfully with CUDA bundling off and tests on.
Both exact full presets passed all 27 tests:

| Preset | Result | Total Time | Color Smoke |
| --- | --- | --- | --- |
| `debug-tests --timeout 120` | 27/27 passed | 50.77 s | 1.59 s |
| `release-tests --timeout 120` | 27/27 passed | 47.03 s | 1.43 s |

These results supersede the earlier 25/26 status and intermittent settings
failures. Native shutdown stacks identified two independent waits: replay of
the user's persistent-cache journal and generic WCS profile lookup entering
printer-spooler RPC. Isolating the test cache and resolving the effective
profile through the exact display DC fixed those waits; no IPC cancellation
change or increased exit timeout was needed. Bounded shared message pumping
also resolved combined-smoke and viewer-interaction timeouts. The application
and test binaries were confirmed newer than their respective source changes.
No cloud workflow, packaging target, commit, or push ran.

The accessible Windows session exposed one 1024x768 display at 100% scaling,
with the system `sRGB Color Space Profile.icm` association. Automated native
lookup and pixel checks passed; they are not physical color-accuracy evidence.
Physical sRGB/wide-gamut multi-monitor review and 100/150/200% visual scaling
review remain unverified. A second display and 150%/200% configurations were
not available in this session; no display setting or profile association was
changed to manufacture a passing hardware gate.

For manual review, use a known tagged image and untagged copy on an sRGB display
and a calibrated or wide-gamut display with distinct assigned profiles. Compare
enabled/disabled output, move the main window and each of two viewers across
equal-DPI displays, replace a profile without moving a window, and exercise
100%, 150%, and 200% scaling, resize, display recovery, all compare counts,
rapid navigation, and missing/invalid profile fallback. Confirm no blanking,
blocked input, geometry reset, or cross-window color contamination. Verify the
exact executable path and timestamp against edited sources. Record unavailable
hardware/scaling gates as unverified; automated pixel checks do not certify
physical color accuracy.

### Startup and performance checks

The standard datasets are defined in `tests/benchmark-datasets/manifest.json`.
Generate and verify the synthetic datasets with:

```powershell
.\tools\GenerateBenchmarkDatasets.ps1 -ProjectRoot $PWD -DatasetId A,B,C,E
.\tools\GenerateBenchmarkDatasets.ps1 -ProjectRoot $PWD -DatasetId A,B,C,E -VerifyOnly
```

Generated image files are placed under `build/benchmark-datasets/` and are not
checked in. Dataset D is intentionally local: copy
`tests/benchmark-datasets/raw-manifest.template.json` beside legitimate NEF/NRW
inputs, fill in the camera, dimensions, case ID, and thumbnail path, then pass
that directory through `-RawSourceDirectory` when generating Dataset D. Verify
it separately with `-DatasetId D -VerifyOnly -RawSourceDirectory <path>`. Without
local RAW inputs D is reported as unavailable, not as a passing decode test.

Run the repeatable startup and persistent-cache scenarios with five samples:

```powershell
.\tools\RunBenchmarks.ps1 -ProjectRoot $PWD -BuildDir .\build `
    -Configuration Release -Scenario All -DatasetId A -Runs 5
```

`RunBenchmarks.ps1` calls the existing focused scripts rather than duplicating
their timing logic. Each run retains the child snapshot, a metadata envelope,
the per-run application-log delta, and runner output under
`build/bench/<git-sha>/<run-id>/`; `report.json` includes all
successful raw samples, median, nearest-rank p95 when at least five samples
exist, min/max/mean, source/build identity, environment, and dataset inventory
checksums. `docs/perf/latest.md` is the generated Markdown summary. Process
state is recorded explicitly; OS file-cache state is uncontrolled, so the
runner does not claim a cold-disk result. `-CacheState repeat-process` performs
one unmeasured launch before measured launches, while each sample still uses a
new process.

#### Local perf gate (`tools\CheckPerf.ps1`)

`tools\CheckPerf.ps1` (also `Check.ps1 -Perf`) builds Release, ensures dataset
A, runs `RunBenchmarks.ps1`, and compares each metric median against
`docs/perf/local-baseline.json`. It needs the interactive desktop because the
startup scenario launches the application.

- The baseline is keyed by computer name. Relative thresholds are
  machine-specific, so a machine without an entry only reports its numbers.
- Nothing is recorded implicitly. Record or refresh the entry for this machine
  with `.\tools\CheckPerf.ps1 -UpdateBaseline` (or `Check.ps1 -Perf
  -UpdatePerfBaseline`) after a run you trust, and commit the JSON deliberately.
- A metric regresses when it is worse than baseline by more than
  `-TolerancePercent` (default 30) and by more than `-MillisecondNoiseFloor`
  (default 2 ms) for time metrics. Direction (lower or higher is better) comes
  from the report.
- The result is advisory: regressions are listed and the script exits 0 unless
  `-Strict` is given. The Markdown summary goes to `build\bench\local-latest.md`
  so `docs/perf/latest.md` and the CI calibration file `docs/perf/baseline.json`
  are left alone.
- `-ReportPath <report.json>` compares an existing report without running
  anything; `-NoBuild` skips the Release build; `-Runs` defaults to 5.
- If dataset generation fails with "Generated directory marker does not match
  this generator", `build\benchmark-datasets` was produced by an older manifest.
  It is git-ignored generated output; delete it and rerun.
- The startup scenario closes the app through its `HyperBrowseMainWindow`
  window (found by class), not `Process.MainWindowHandle`, which can resolve to
  a tooltip while the mouse is over the window.

### A6 GPU scaling evidence

`RunBenchmarks.ps1` does not currently measure WIC-versus-GPU thumbnail scaling.
Its startup and persistent-cache results are not evidence for A6. The paired
scenario, hardware requirements, and go/no-go criteria are defined in
[the A6 execution prompt](../specs/FUTURE-ROADMAP-PROMPT-03-A6-GPU-THUMBNAIL-SCALING.md).
Do not enable a production GPU path until the D3/A8 baselines are reviewed and
the paired benchmark has run through completed output on a verified hardware
GPU; WARP results are correctness evidence only, not GPU performance evidence.

The current Release CI absolute guardrails remain 2500 ms to first-window
visibility, 2500 ms from visibility to first thumbnail, 5000 ms process to
first thumbnail, 10 ms average disk hit, 100 stores/second, 5 seconds for
compaction, 500 ms maximum cache-worker queue delay, and 250 synthetic scroll
messages/second. These are safety ceilings/floors, not calibrated claims about
all machines. The hidden-window scroll measure is scheduling/presentation
overhead, not physical input-device smoothness.

CI invokes the aggregate runner on both Release decode paths with five
repetitions and uploads raw JSON, aggregate reports, summaries, logs, and the
Dataset A inputs as 90-day artifacts, including on failure. Relative baseline
comparison is fail-closed once calibrated. The checked-in
`docs/perf/baseline.json` profiles are currently collecting hosted-runner
evidence; during this bootstrap, CI uses `-AllowProvisionalBaseline` and
continues enforcing the absolute limits above. Do not remove that flag until
each profile has at least ten successful independent workflow artifacts.

To collect or compare results locally:

```powershell
.\tools\RunBenchmarks.ps1 -ProjectRoot $PWD -BuildDir .\build `
    -Configuration Release -Scenario All -DatasetId A -Runs 5
```

This produces a baseline candidate but does not compare it automatically. For
a calibrated compatible profile, add `-CompareBaseline` and set the same
`-RunnerImage`, `-DecodePath`, and `-ProfileId` used during calibration. The
current hosted profiles are still collecting and local runs are not compatible
with them. `-AllowProvisionalBaseline` is reserved for the CI calibration
period; it does not disable the absolute safety limits.

The supported runner scenarios and currently unmeasured archived-plan cases are
listed in [the performance scenario matrix](perf/scenario-matrix.md). To
promote a profile in `docs/perf/baseline.json`, combine the per-workflow
candidate distributions from at least ten successful artifacts for the same
runner image, decode path, Release configuration, and dataset inventory. Choose
median-based tolerances above the measured noise floor, record the source
artifact IDs and rationale, and submit the change for review. The runner never
updates the checked-in baseline automatically. If a profile is absent,
incompatible, or exceeds its calibrated threshold, baseline comparison fails.

The checked-in `assets` folder remains a small startup fixture for unrelated
manual checks; the performance runner uses generated Dataset A. Large-folder,
RAW, viewer-interaction, physical-scroll, and GPU/resource measurements remain
manual or uninstrumented as documented in the scenario matrix.

Do not use the release packaging target as a routine performance or correctness check. It can stage package contents and optional CUDA redistributables.

## Manual validation

For a UI change, build the exact configuration that will be launched and verify the executable timestamp before testing. The repository has multiple build trees, including `build` and `build-release-package`; stale-binary testing can make a correct source fix appear ineffective.

Use an isolated registry location for manual runs:

```powershell
$env:HYPERBROWSE_SETTINGS_REGISTRY_PATH = 'Software\HyperBrowse\ManualTest'
.\build\Debug\HyperBrowse.exe
```

Check the affected workflow and its neighboring state transitions. Depending on the change, include:

- folder navigation, early loading feedback, large-folder enumeration, and folder-watch changes;
- thumbnail priority, cache hits/misses, persistent cache maintenance, and shutdown;
- browser selection, drag/drop, copy/move/delete, undo/redo, paste, and focus restoration;
- viewer open, next/previous navigation, async decode, delete, zoom, fullscreen, comparison, and keyboard focus;
- settings Apply/OK/Cancel and persistence across restart;
- multi-monitor and high-DPI behavior for geometry or rendering changes;
- keyboard-only focus, Inspect/MSAA names and states, a screen reader, and both Windows high-contrast schemes for accessibility changes;
- RAW, WIC (including WebP, HEIC, and JPEG XL when compatible Windows codecs are available), and optional nvJPEG fallback paths for decoder changes.

## Diagnostics

Use the existing logging and timing utilities for timing-sensitive issues. The debug log is written to the process temp area; CI uploads it when available. Instrument the immediate action, worker completion, UI completion, and any delayed folder-watch or cache path before drawing conclusions about a perceived delay.

When investigating a failure:

1. Reproduce with the intended build directory.
2. Confirm the binary timestamp.
3. Capture the smallest useful log or diagnostic snapshot.
4. Identify whether the delay is on the UI thread or in a delayed worker completion.
5. Add a focused regression assertion or test when the behavior can be made deterministic.

### Sanitizer and fuzz policy

Run the sanitizer gate locally with `.\tools\Check.ps1 -Asan`. It builds
`HyperBrowseBoundaryFuzz` in `build-asan` (about two to three minutes on a clean
tree), puts the MSVC ASan runtime on `PATH`, and runs the two fuzz tests below.
The hosted workflow in `.github/workflows/ci.yml` still carries the original
job, but hosted CI is currently held, so the local script is the supported
path. The sanitizer configuration uses the dynamic MSVC runtime. The opt-in `HYPERBROWSE_BUILD_FUZZ_TESTS` target uses fixed seeds
and bounded mutations, so it is deterministic and does not require a separate
fuzzing engine. `HyperBrowsePersistentCacheFuzz` mutates persistent-cache headers, version and
journal records, legacy and sharded index rows, orphan files, and
traversal-shaped paths, while `HyperBrowseRawHelperProtocolFuzz` mutates RAW
helper payload sizes, headers, and bytes. The job disables optional LibRaw and
nvJPEG dependencies because these tests exercise the protocol and cache
boundaries, not codec implementations.

The sanitizer build is intentionally separate from the shipping matrix: it uses
`HYPERBROWSE_STATIC_MSVC_RUNTIME=OFF` and `/fsanitize=address`, and does not replace the normal Debug,
Release, startup, or package gates. New binary input boundaries should add a
bounded seed mutation to this target as well as a focused deterministic smoke
assertion when a user-visible failure mode is involved.

## Test isolation and safety

Smoke tests use a dedicated registry subkey. Manual runs should use a different subkey when testing settings or destructive file workflows. Do not point test runs at a user's important image folder when a fixture or temporary directory is sufficient.

The single-instance smoke scenarios use a per-test-process mutex and named-pipe namespace, so they do not depend on or interfere with an installed or separately running HyperBrowse instance.

Keep generated test output and build trees out of source control. The repository `.gitignore` excludes the standard build, test, and log locations.
