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
- `HyperBrowseViewerHdrProbeSmoke`
- `HyperBrowseD500LinearRawSmoke`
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

### Viewer HDR presentation probe (developer only)

The probe is off by default. It replaces the single-image viewer's client
content with a synthetic chart only on an output with HDR currently active.
It does not decode HDR photos, change the SDR color pipeline, or cover compare
and slideshow. If HDR is inactive or cannot be presented, the viewer stays
on its usual SDR path. Use this isolated launch for a local visual check:

```powershell
$env:HYPERBROWSE_VIEWER_HDR_PROBE = '1'
.\build\Debug\HyperBrowse.exe --test-single-instance-isolated=hdr-probe '.\tests\fixtures\raw\RAW_NIKON_D1.NEF'
Remove-Item Env:HYPERBROWSE_VIEWER_HDR_PROBE
```

`HyperBrowseViewerHdrProbeSmoke` uses WARP and reads actual FP16 swap-chain
pixels before presentation. It checks opaque neutral `1.0`, `5.0`, and `12.5`,
the linearized SDR gray and reference-white swatches, and a resize at a
different DPI. Run `.\build\tests\Debug\HyperBrowseTests.exe --viewer-hdr-hardware`
to repeat the readback on hardware and report each desktop output's active
HDR state and SDR white (when available). With both an active HDR output and
an SDR output, the hardware test also moves a test viewer between them and
checks the SDR slideshow handoff. Neither run tests panel luminance.

On a physical HDR display, verify three distinct brightness levels and normal
SDR UI white, using the white swatch as the comparison. Change Windows' SDR
content brightness and confirm that the swatches and labels change, but the
test patches do not. Check windowed/full-screen transitions, resize, DPI
changes, an equal-DPI move to an SDR display and back, HDR off/on, and
presentation recovery. Check that the retained SDR photo is visible after
fallback and that compare and slideshow still use SDR. Record physical
observations separately from the numeric readback. The app does not change
Windows HDR settings on its own.

With the probe unset and LibRaw enabled, run
`.\build\tests\Debug\HyperBrowseTests.exe --viewer-raw-sdr-baseline` in fresh
processes to measure variation in the first SDR Direct2D paint of the bundled
D1 NEF, navigation to the P7000 NRW, return navigation, and test-process peak
working set. Paint timing is a software proxy for first visibility; memory is
for the smoke process, not the GPU or any child process. These are legacy
controls, not D500 qualification fixtures.

**Phase 0/1 local evidence (2026-12-21).** Windows 11 Pro build 26300 reported
Intel UHD 770 (driver 32.0.101.7085) and GeForce RTX 5080 (32.0.16.2147).
The active monitor inventory included 32R84, BenQ XL2730Z, and LG HDR 4K.
Windows reported two active HDR outputs (`DISPLAY17` and `DISPLAY19`), both
with SDR white at 240 nits, and one SDR output (`DISPLAY18`). WARP and hardware
readback both preserved all three patch values exactly. The hardware test
passed the HDR-to-SDR-to-HDR viewer handoff at 96 DPI on both outputs; a fresh
Debug application process also submitted an FP16 frame at the reported SDR
white. The focused Debug viewer fit, interaction, overlay, color-management,
and HDR probe smoke tests passed.

The five pre-change SDR control runs and ten final disabled-path runs measured:

| Metric | Before range | After range |
|---|---:|---:|
| D1 NEF first paint | 186-232 ms | 190-237 ms |
| P7000 NRW next paint | 236-243 ms | 235-267 ms |
| D1 NEF return paint | 3.3-16.2 ms | 3.7-18.9 ms |
| Peak test-process working set | 393-410 MiB | 382-436 MiB |

The ranges overlap, with some slower post-change samples; this is a baseline,
not a performance qualification. The owner reviewed and accepted the physical
HDR chart after being asked to check patch separation and SDR reference white.
During that review, the Debug instance logged successful HDR-to-SDR fallback
and FP16 presentation on returning to HDR. This closes the Phase 1 presentation
gate; it is not a measurement of panel luminance. Explicit Windows HDR and
SDR-white setting changes and device-loss recovery were not separately verified.
Phase 2 requires the owner-supplied D500 fixtures and a separate goal.

### D500 linear RAW qualification (developer only)

The Nikon path accepts Nikon D500 and D7000 14-bit
lossless-compressed NEFs and returns packed, oriented linear
sRGB with 16 bits per channel. LibRaw uses camera white balance when available
and falls back to daylight. The separate intent does not try WIC. When the
RAW helper is enabled, it uses the typed RGB16 response; it does not switch
to in-process decoding if the helper fails. The normal full-image and
thumbnail decode paths did not change.

`HyperBrowseD500LinearRawSmoke` checks the tone-curve shape, memory limits,
typed helper messages, and rejection of the bundled D1 NEF by the Nikon path. To repeat
the two-fixture qualification, set these variables to the original local
files and run the test executable. The selectors do not copy, modify, or
distribute the inputs. The tile coordinates and expected values apply to
the two qualification images, not arbitrary D500 shots.

```powershell
$env:HYPERBROWSE_D500_HDR_HIGHLIGHTS = '<local highlight NEF path>'
$env:HYPERBROWSE_D500_HDR_CONTROL = '<local control NEF path>'
.\build\tests\Debug\HyperBrowseTests.exe --d500-hdr-fixtures
.\build\tests\Debug\HyperBrowseTests.exe --raw-decoder
```

In the headless test, the lower neutral reference region defines provisional
diffuse white at 240 nits. These are relative source measurements, not
calibrated scene luminance. The software reference curve leaves luminance
linear up to that white and uses a smooth shoulder toward a 600-nit target.
The Direct2D HDR Tone Map effect was evaluated for the later viewer path:
it takes input and output maxima in nits, so using it with RAW still
requires an explicit white reference and exposure before tone mapping.
No custom GPU tone mapper or HDR viewer integration is part of Phase 2.

Both private qualification files were identified locally as 14-bit
lossless-compressed D500 NEFs, 5600 x 3728 active pixels with normal
orientation (LibRaw flip 0), black level 400 and sensor white level 16383.
Their camera white-balance multipliers differed, as expected. In the highlight
file, a linear 16-bit export using LibRaw's default highlight mode put
614,212 of 20,876,800 RGB pixels on the upper rail, compared with 10,348 CFA
samples at sensor white. With maximum-multiplier white-balance scaling
(LibRaw highlight mode 1), no RGB pixels in that file hit the upper rail.
This identifies avoidable processing clipping; it does not recover
sensor-clipped detail. The three measured regions had no sensor-white
samples or upper-rail RGB pixels in the final decode.

| Region | Mean or median linear Y | Result on the 600-nit target |
|---|---:|---:|
| Provisional white (mean) | 0.125976 | 240 nits reference |
| Lower highlight (mean) | 0.187619 | 303.344 nits |
| Higher highlight (mean) | 0.289341 | 404.162 nits |
| Control midtone (median) | 0.021734 | 41.406 nits before and after the shoulder |

These are software measurements, not displayed brightness. The Phase 2
numerical gate passed for this pair.
Local validation passed:

- `cmake --preset vs2026-x64 -DHYPERBROWSE_BUNDLE_CUDA_REDIST=OFF`
- `cmake --build --preset debug --target HyperBrowse HyperBrowseTests -- /m`
- Both Debug executable selectors above.
- `ctest --preset debug-tests -R '^(HyperBrowseD500LinearRawSmoke|HyperBrowseViewerHdrProbeSmoke|HyperBrowseColorManagementSmoke|HyperBrowsePairedRawJpegSmoke)$'` (4/4).

### Viewer RAW HDR

In **Tools > Settings > Viewer**, check **Enable RAW HDR**
and choose **Apply**. The setting is off by default and unavailable in builds
without LibRaw. Leave `HYPERBROWSE_VIEWER_HDR_PROBE` unset to distinguish the
RAW HDR rendition from the synthetic chart. Open one of the qualified D500 files on an
HDR-enabled monitor.
The normal SDR photo appears first. Once the higher-precision frame is ready,
the HDR viewer uses the same zoom, pan, rotation, and window placement. Moving
the image to SDR or starting compare/slideshow returns to SDR. Changing the
output does not require decoding the same image again. Windows HDR is never
enabled automatically. The normal Color Management setting applies to the SDR
fallback. HDR converts from linear sRGB to scRGB independently of that setting.
With the Image status overlay shown, look for `RAW HDR` on the HDR photo and
`SDR` before the HDR frame is ready or when the viewer falls back.

RAW HDR reserves one high-precision image at a time across viewers, with a
budget of at most half the available physical memory and 4 GiB, and a
100-megapixel image limit. It counts RGB16/FP16
processing and upload copies, temporary tone mapping, two FP16 presentation
buffers, and overhead. This is separate from the existing SDR caches and
working set. No RAW HDR pixels are prefetched or stored in the persistent
thumbnail cache. The existing RAW helper uses a temporary typed file that is
removed after processing. Unsupported inputs, memory limits, helper failures,
and inactive outputs leave the SDR photo available and log the reason. The
viewer matches SDR preview shadows and midtones at a 240-nit reference white,
then blends brighter source tones into the RAW highlight curve. It falls
back to SDR if the preview pixels cannot be read or the preview is not opaque
sRGB or untagged. Direct2D maps the result for panels below 600 nits.
Windows SDR content brightness still sets overlay brightness without
remapping the prepared photo.

After setting the two fixture variables above, run:

```powershell
.\build\tests\Debug\HyperBrowseTests.exe --viewer-raw-hdr-pilot
```

This requires an active HDR output. With an active SDR output, it also tests
the monitor handoff and verifies retained pixels and zoom/pan/rotation.
It checks the prepared FP16 highlight and SDR-matched tone levels and exercises rapid navigation,
changing the helper preference, turning RAW HDR off while viewing a photo,
enabling it on an SDR output, and closing with HDR work pending. On a
physical display, verify equal-DPI monitor moves, windowed/full-screen
transitions, Windows HDR off/on, and Windows SDR-content brightness changes.
Check that the SDR brightness control affects the chrome without remapping the
HDR photo. Record the display configuration, highlight separation, and
normal control exposure separately from software readback.

#### Broader camera and memory checks

The viewer now attempts compatible Nikon, Canon, and Sony RAW files beyond
the camera-specific samples below. Those historical qualification sections
describe the limits and observations at the time, not the current allowlist.
Untested cameras, recording modes, converted DNGs, and their color and
highlight rendition remain best-effort.

For the optional expanded regression, put these public raw.pixls.us files in
one local directory under the names shown and verify SHA-256:

| Fixture | Source | SHA-256 |
| --- | --- | --- |
| `Nikon-D7000-12bit-compressed.NEF` | `Nikon/D7000/Compressed 12-bit D7000 NIK_3876.NEF` | `986db2bf9ed08cf095bb94cfbaf02f0e89d123edad28b63c05133e7815749486` |
| `Canon-7D-mraw.CR2` | `Canon/EOS 7D/RAW_CANON_EOS_7D-mraw.CR2` | `25c746a58363e910e6046a96cf2915fff45fe2995676eb2c97842d0c156d03a7` |
| `Canon-R6-craw.CR3` | `Canon/EOS R6/Canon_EOS_R6_CRAW_ISO_100_nocrop_nodual.CR3` | `4775df76433b1e5844bc7a42b95d93efc8438c0a4cd9681e120e23fe3e3007e8` |
| `Sony-a7SIII-compressed.ARW` | `Sony/ILCE-7SM3/DSC01569.ARW` | `17e35d98d448b44164ecf414f980e9248b5829233e83a1adbee396b6c1a1a0c6` |
| `Canon-5D-converted.DNG` | `Adobe DNG Converter/Canon EOS 5D Mark III/5G4A9394-compressed-lossless.DNG` | `3118116735d4f6dd01fd9d6a80ee9aac52a2c2debdc6dcd112bd5e3059044a55` |
| `Sony-a7RIV-61MP.ARW` | `Sony/ILCE-7RM4/DSC00396.ARW` | `3421b919ee81224d59f78872ee099a021bff0e2a47ae5fbbac385b182ac7241e` |

Create a rotated DNG and `Canon-5D-opcodes.DNG` as local fixtures from the
verified converted DNG. The latter adds an opcode-list tag to a copied RAW IFD;
neither fixture modifies the original:

```powershell
$env:HYPERBROWSE_GENERIC_RAW_HDR_FIXTURES = '<local fixture directory>'
@'
import hashlib, os, struct
from pathlib import Path
root = Path(os.environ["HYPERBROWSE_GENERIC_RAW_HDR_FIXTURES"])
b = bytearray((root / "Canon-5D-converted.DNG").read_bytes())
assert hashlib.sha256(b).hexdigest() == "3118116735d4f6dd01fd9d6a80ee9aac52a2c2debdc6dcd112bd5e3059044a55"
assert b[:2] == b"II" and struct.unpack_from("<I", b, 848)[0] == 196558
assert b[126:128] == b"\1\0"
rotated = b[:]
rotated[126] = 6
(root / "Canon-5D-oriented.DNG").write_bytes(rotated)
n = struct.unpack_from("<H", b, 196558)[0]
assert n == 27
start = len(b)
entries = b[196560:196560 + 12*n]
next_ifd = b[196560 + 12*n:196564 + 12*n]
b.extend(struct.pack("<H", n+1) + entries + struct.pack("<HHI4s", 51009, 7, 4, b"\0\0\0\1") + next_ifd)
struct.pack_into("<I", b, 848, start)
(root / "Canon-5D-opcodes.DNG").write_bytes(b)
'@ | python -
ctest --preset release-tests -R '^HyperBrowseD500LinearRawSmoke$'
.\build\tests\Release\HyperBrowseTests.exe --viewer-generic-raw-hdr
```

The first command checks RGB16 helper parity, 61-megapixel decoding,
low-memory rejection, and DNG opcode fallback. The second requires an active
HDR display and checks that all seven files reach HDR presentation. These
checks do not establish physical display or color accuracy.

**Phase 3 local evidence (2026-12-21).** The Debug app and tests built. The
control fixture's helper RGB16 output matched in-process decoding bit-for-bit,
and the legacy `--raw-decoder` selector passed. The seven focused
CTest cases passed (D500 linear RAW, HDR probe, viewer fit, viewer interaction,
viewer overlay, paired RAW/JPEG, and color management).

The two passing local `--viewer-raw-hdr-pilot` runs measured 0.93-0.94 s to
first SDR paint and 7.87-8.16 s to first FP16 photo submission, with
727-753 MiB peak viewer test-process working set. In one run, the linear RAW
helper child's sampled peak working set was 215 MiB. Those are separate
process measurements, not simultaneous totals; neither includes GPU memory.
A separate full Debug app launch submitted an FP16 frame at 240-nit Windows
SDR white; it logged 19.94 s for HDR frame preparation, including time queued
on the viewer worker. The smoke timings do not predict cold app startup time.

Five fresh `--viewer-raw-sdr-baseline` runs with both HDR switches unset
measured 192-221 ms for first NEF paint, 238-249 ms for the NRW, 5.9-8.9 ms for
the NEF return, and 397-449 MiB peak test-process working set. Paint times
were within the Phase 1 disabled-path ranges. One memory sample exceeded the
earlier range (449 vs. 436 MiB); the other four were 397-406 MiB. This small
sample does not settle the memory non-regression check.

The owner accepted the physical checks for distinct highlight texture, normal
control exposure, and retained framing on SDR fallback. This closes the Phase 3
visual gate for the qualification pair; it does not qualify arbitrary D500
exposure or the separate Phase 4 display-settings cases.

**Phase 4 local evidence (2026-12-21).** Release app and test targets built
with `cmake --build --preset release --target HyperBrowse HyperBrowseTests -- /m /p:CL_MPCount=6`.
The nine focused Release CTests passed (the seven Phase 3 cases, Settings,
and MultiViewerSettings). The dedicated `--viewer-settings` policy selector
passed in Debug and Release. The broader Debug runtime case failed twice at
its executor active-count assertion before reaching viewer persistence.

A separate Debug build configured with
`cmake --preset vs2026-x64 -B .\build\libraw-off -DHYPERBROWSE_ENABLE_LIBRAW=OFF -DHYPERBROWSE_BUNDLE_CUDA_REDIST=OFF`
built the app and smoke targets. Its Settings, D500 linear RAW, HDR chart
probe, Color Management, and Viewer Fit cases passed after both fixes
(5/5), including the disabled HDR checkbox and the diagnosed unavailable RAW
decoder.

The initial physical Release check found a pink highlight cast. Local
inspection found 10,348 CFA samples at sensor white in the highlight file.
In the sampled bright region, maximum-multiplier scaling alone produced
54,989 strongly magenta pixels out of 54,989 samples. LibRaw highlight
blending keeps that scaling and reduces false chroma near clipping; the
same sample bounds then contained 0 strongly magenta pixels out of 40,110
bright samples. This does not recover the original color of a clipped
channel. The two unclipped highlight means remained 303.344 and 404.246
nits, and the control median stayed 41.406 nits. The updated Release
`--d500-hdr-fixtures`, `--raw-decoder`, and `--viewer-raw-hdr-pilot` passed,
as did the related D500 linear RAW, Paired RAW/JPEG, Color Management, and
Settings CTests. The pilot run measured 0.74 s to first SDR paint, 2.76 s
to first FP16 photo submission, and 725 MiB peak viewer-process working set.

With the earlier three-output desktop restored (`DISPLAY17` and `DISPLAY19`
HDR at 240-nit SDR white, `DISPLAY18` SDR), eight fresh Debug SDR baseline
runs measured 195-213 ms first paint, 231-238 ms next paint, 3.5-17.7 ms
return paint, and 398-410 MiB peak working set. The earlier high memory
sample did not recur. A single-output run had higher return-paint tails and
is not a like-for-like comparison.

The owner confirmed the pink cast was gone in the rebuilt Release viewer
and reported that F11 moved a windowed viewer back to the browser's monitor.
The Release `--viewer-hdr-hardware` regression reproduced the jump before
the fix and passed afterward at 96 DPI, including exact restoration of the
moved window's bounds when leaving full screen. Release `--viewer-raw-hdr-pilot`
and the viewer fit, interaction, and HDR probe CTests also passed after the
fix.

The owner accepted the opt-in and `RAW HDR`/`SDR` status, verified F11 on
the moved viewer's display, and confirmed retained framing through a
same-scale HDR/SDR monitor move and Windows HDR off/on. They observed that
changing Windows SDR content brightness affected the overlay, not the
photo. The Release hardware check reported 96 DPI on both tested outputs;
the physical observations do not measure emitted luminance. This closes the
Phase 4 pilot gate for the qualified pair; default-on HDR and other cameras
were outside that gate.

### D7000 RAW HDR qualification (Phase 5)

The pilot also accepts Nikon D7000 14-bit lossless-compressed NEFs. It uses
the same preview-based exposure matching, highlight blending, and memory
limit as the D500.

Download these CC0 files from [raw.pixls.us](https://raw.pixls.us/) into a
local directory outside the repository. Rename them as shown and verify
their SHA-256 checksums before running the qualification.

| Source filename | Local filename | SHA-256 |
| --- | --- | --- |
| `Lossless compressed 14-bit D7000 NIK_3874.NEF` (record 958) | `Nikon-D7000-14bit-lossless.NEF` | `639945753240005d80488c0462c01e73a7ab82c96d3d1cdb6661f02e1b3c1319` |
| `Lossless compressed 12-bit D7000 NIK_3877.NEF` | `Nikon-D7000-12bit-lossless.NEF` | `65d8d063de99befa2f8463c3b1114cb5bf71e35aed6466d36fca39e83d0353bc` |
| `Compressed 14-bit D7000 NIK_3875.NEF` | `Nikon-D7000-14bit-lossy.NEF` | `b8953c3e0ff4e4ca7668f4ea8eef0532b04503162d53e31bfcd7946c05a2cbfe` |
| Nikon D90 `00001.NEF` (record 1325) | `Nikon-D90-12bit-compressed.NEF` | `9eb3daa4e3d1c1614bccc4c6d136c4166960f936f17c437cc4d11a5786b2df06` |

Make a metadata-only rotation fixture from the verified 14-bit lossless
D7000 sample. Its big-endian IFD0 Orientation value is `00 01` at byte
offset `0x7e`; set the low byte to `06` in the copy, not the original.

```powershell
$env:HYPERBROWSE_D7000_HDR_FIXTURES = '<local fixture directory>'
$root = $env:HYPERBROWSE_D7000_HDR_FIXTURES
$bytes = [IO.File]::ReadAllBytes((Join-Path $root 'Nikon-D7000-14bit-lossless.NEF'))
$bytes[0x7f] = 6
[IO.File]::WriteAllBytes((Join-Path $root 'Nikon-D7000-orientation6.NEF'), $bytes)
Get-FileHash (Join-Path $root 'Nikon-D7000-orientation6.NEF')
.\build\tests\Release\HyperBrowseTests.exe --d7000-hdr-fixtures
.\build\tests\Release\HyperBrowseTests.exe --viewer-d7000-raw-hdr-pilot
```

The orientation copy's SHA-256 is
`ccfa4af47f08a6a55f0302cb56bdebd0a669d159f07673ebfbc43145b591aef9`.
It verifies rotation plumbing, not a second capture. The fixture check
passed with exact RGB16 helper parity, clockwise pixel rotation from
4948 x 3280 to 3280 x 4948, portrait SDR fallback, and rejection of the
12-bit lossless D7000, 14-bit lossy D7000, and D90 variants.

The source measurement found no CFA or RGB16 clipping in two painted-wood
highlight tiles, with mean linear Y of 0.141 and 0.233. The Release hardware
test measured 258 and 359 nits in the prepared FP16 frame, and 100 nits in
shaded wood. These are encoded luminances, not measurements of emitted
light. The active HDR-to-SDR-to-HDR handoff retained the prepared frame and
view geometry; navigating to the lossy variant on HDR kept it in SDR.
One run measured 590 ms to first SDR paint, 2,264 ms to first HDR present,
and 539 MiB peak test-process working set, excluding the RAW helper and GPU.
Both original D500 qualification checks and the focused Release viewer,
color-management, and paired RAW/JPEG regressions passed. The separate
LibRaw-disabled Release build passed the viewer settings test and all four
focused CTests (linear RAW, HDR chart, viewer fit, and viewer interaction).

These results cover one source scene, not all D7000 exposures or other
camera bodies.

#### SDR-to-HDR tone continuity

Owner feedback on both camera models found that the original fixed exposure
lifted the image when the HDR frame arrived. On the D7000, shaded wood went
from an estimated 32 nits in SDR to 101 nits in the original HDR frame.
With preview matching, the same wood was 32 nits, while the two brighter
wood tiles reached 147 and 329 nits. The two D500 highlight tiles remained
distinct at 280 and 405 nits. The D500 control's median was 22.7 nits in SDR
and 22.6 nits in HDR. These are source estimates at the 240-nit reference,
not emitted light measurements.

Release `--viewer-d7000-raw-hdr-pilot` and `--viewer-raw-hdr-pilot` passed
with the corrected curve: shadow and midtone percentiles (10th, 50th, and
75th) were within 0.1 nit of SDR for all three fixtures. First SDR/HDR times
were 560/2,264 ms (D7000) and 912/3,077 ms (D500); peak test-process working
sets were 480/737 MiB, excluding the RAW helper and GPU. Only one HDR output
was active in these runs, so the cross-monitor handoff was not rerun. The
fixture, settings, and seven focused Release CTests also passed. The owner
reported that the corrected transition looked good in the Release retest.

### Pentax K-5 mosaiced DNG qualification (Phase 5)

The pilot accepts the camera-native Pentax K-5 14-bit Bayer DNG 1.1 variant,
not linear DNG or other Pentax models. LibRaw applies the default crop to
the mosaic before rendering and orientation. If the SDR decoder gives the
viewer a different oriented source size, the viewer stays in SDR.

Download these CC0 files from [raw.pixls.us](https://raw.pixls.us/) into a
local directory outside the repository. Rename them as shown and verify
their SHA-256 checksums.

| Source filename | Local filename | SHA-256 |
| --- | --- | --- |
| `Pentax - K-5 - 14bit (3:2).DNG` (record 1479) | `Pentax-K-5.DNG` | `6f6419209340d07d597ccca66dc367d64cff3308ef2694c8f90c6259f3a5c431` |
| `Pentax - K-5 II - 14bit (3:2).DNG` (record 873) | `Pentax-K-5-II.DNG` | `aa41f0d9ab8d3e21e468b4c61d4d1ddae6a4fbe37f629b78159246cbb94dd56b` |

Make a metadata-only rotation fixture from the verified K-5 original, just
like the Nikon D7000 fixture: change the big-endian IFD0 Orientation value
at offset `0x7e` from `00 01` to `00 06` in the copy.

```powershell
$env:HYPERBROWSE_PENTAX_K5_HDR_FIXTURES = '<local fixture directory>'
$root = $env:HYPERBROWSE_PENTAX_K5_HDR_FIXTURES
$bytes = [IO.File]::ReadAllBytes((Join-Path $root 'Pentax-K-5.DNG'))
$bytes[0x7f] = 6
[IO.File]::WriteAllBytes((Join-Path $root 'Pentax-K-5-orientation6.DNG'), $bytes)
Get-FileHash (Join-Path $root 'Pentax-K-5-orientation6.DNG')
.\build\tests\Release\HyperBrowseTests.exe --pentax-k5-hdr-fixtures
.\build\tests\Release\HyperBrowseTests.exe --viewer-pentax-k5-raw-hdr-pilot
```

The rotation copy's SHA-256 is
`ff619ec8d6a57d6d3ac74894e2b00dca32c76afd92fc6d22fcfb487beb0aaec4`.
The 4992 x 3284 mosaic decoded to the same 4928 x 3264 default crop as WIC.
The Release fixture check verified exact RGB16 helper parity, clockwise
rotation to 3264 x 4928, matching SDR portrait dimensions, and rejection of
the K-5 II. In the cropped source, 4,608 of 16,084,992 CFA samples reached
sensor white and no RGB16 output pixel reached a channel rail.

The Release viewer check submitted distinct fabric highlights at 152 and
290 nits, with shaded fabric at 49 nits. At the 240-nit reference the 10th,
50th, and 75th percentiles stayed within 0.7 nit of SDR. These are encoded
values, not measurements of emitted light. The hardware pass covered HDR
to SDR and back without losing the frame or view geometry, and the K-5 II
stayed in SDR on the HDR display. One run measured 189 ms to first SDR
paint, 1,835 ms to first HDR present, and 532 MiB peak test-process working
set, excluding the RAW helper and GPU.

The original Nikon fixture and viewer checks, the settings and RAW decoder
checks, and seven focused Release CTests passed. The LibRaw-disabled Release
build passed the viewer settings check and three focused CTests. The owner
reported that the K-5 visual retest looked good. The Ricoh GR III candidate
was above the existing 24-million-source-pixel limit and was not downloaded
or enabled.

### Canon EOS 7D full-resolution CR2 qualification (Phase 5)

For CR2, the pilot accepts full-resolution 14-bit Bayer RAW from the Canon
EOS 7D, not the camera's mRAW or sRAW modes or other bodies. Both full RAW
captures had no CFA samples at sensor white and no RGB16 channel rails.
The 5202 x 3464 active image matches WIC; the smaller 5184 x 3456 inset
does not and is not applied. An oriented size mismatch leaves the viewer
in SDR.

Download these CC0 files from [raw.pixls.us](https://raw.pixls.us/) by
record number. Rename them as shown and verify their SHA-256 checksums.

| Record | Local filename | SHA-256 |
| --- | --- | --- |
| 131 | `Canon-7D-full.CR2` | `b5e47c5fcf7332ac03e0134926f17a338a42e68c1fd7f83e16f45f4b767544e8` |
| 1183 | `Canon-7D-second.CR2` | `b303a596a7d8888b56a265d3b9ec78ae4f3fa3dd68c20c8276a50250393fdb39` |
| 130 | `Canon-7D-mraw.CR2` | `25c746a58363e910e6046a96cf2915fff45fe2995676eb2c97842d0c156d03a7` |
| 129 | `Canon-7D-sraw.CR2` | `3789b1ba5d880613104637c40a06619cd9f3b54b0cf62d2d95b9f9e885edcf6e` |

Make a rotation fixture from verified record 131 by changing only the
little-endian IFD0 Orientation value at offset `0x6e` from `01 00` to
`06 00`. Its SHA-256 is
`3275ed591045806ddbcbb71cf64bf63ec3b1033e74f8f24492f806beb2aaef89`.

```powershell
$env:HYPERBROWSE_CANON_7D_HDR_FIXTURES = '<local fixture directory>'
$root = $env:HYPERBROWSE_CANON_7D_HDR_FIXTURES
$bytes = [IO.File]::ReadAllBytes((Join-Path $root 'Canon-7D-full.CR2'))
$bytes[0x6e] = 6
[IO.File]::WriteAllBytes((Join-Path $root 'Canon-7D-full-orientation6.CR2'), $bytes)
Get-FileHash (Join-Path $root 'Canon-7D-full-orientation6.CR2')
.\build\tests\Release\HyperBrowseTests.exe --canon-7d-hdr-fixtures
.\build\tests\Release\HyperBrowseTests.exe --viewer-canon-7d-raw-hdr-pilot
```

Both Release checks passed. The fixture check verified exact RGB16 helper
parity, exact clockwise rotation to 3464 x 5202, matching SDR portrait
dimensions, and rejection of mRAW and sRAW. The viewer check measured
bottle reflections at 205 and 387 encoded nits and a table midtone at
70 nits. The independent color-chart capture's white patch stayed near
its SDR estimate (206 nits versus 205). Across both captures, the 10th,
50th, and 75th percentiles stayed within 0.5 nit of SDR at the 240-nit
reference. These are source values, not measurements of emitted light.

The hardware run preserved view geometry and the retained frame on an
HDR-to-SDR-to-HDR handoff. The mRAW control stayed in SDR on the HDR display.
The first full RAW capture painted in SDR in 847 ms and reached HDR in
3,116 ms. Peak test-process working set was 1,328 MiB across the
three-file navigation and presentation test, including SDR state but
excluding the RAW helper and GPU. The HDR memory allowance was unchanged.

Release regression checks passed: all three Nikon and Pentax fixture
selectors, their three viewer scenarios, `--raw-decoder`, and
`--viewer-hdr-hardware`. The focused CTests passed in both builds:

```powershell
cmake --build --preset release --target HyperBrowse HyperBrowseTests
ctest --preset release-tests -R '^(HyperBrowseD500LinearRawSmoke|HyperBrowseViewerHdrProbeSmoke|HyperBrowseViewerFitSmoke|HyperBrowseViewerInteractionSmoke|HyperBrowseViewerOverlaySmoke|HyperBrowseColorManagementSmoke|HyperBrowsePairedRawJpegSmoke|HyperBrowseSettingsSmoke)$'
cmake --build .\build\libraw-off --config Release --target HyperBrowse HyperBrowseTests
ctest --test-dir .\build\libraw-off -C Release --output-on-failure -R '^(HyperBrowseSettingsSmoke|HyperBrowseD500LinearRawSmoke|HyperBrowseViewerHdrProbeSmoke|HyperBrowseViewerFitSmoke|HyperBrowseViewerInteractionSmoke)$'
```

Both builds succeeded, with 8/8 CTests in the Release preset and 5/5 in
the existing LibRaw-disabled build.

The owner reported that the Canon 7D visual retest looked good.

### Canon EOS R6 full-resolution CR3 qualification (Phase 5)

For CR3, the pilot accepts only full-resolution, single-image 14-bit Bayer
RAW from the original EOS R6. C-RAW also reports 14-bit Bayer at the same
dimensions; the Canon quality tag distinguishes RAW (`4`) from C-RAW (`7`).
The full RAW readout is 5568 x 3708, with a 5496 x 3670 active image that
matches WIC. The smaller 5472 x 3648 inset is not applied. The 1.6x crop
recording, other bodies, and unmatched SDR preview dimensions stay in SDR.

Download these CC0 files from [raw.pixls.us](https://raw.pixls.us/) by
record number and verify their SHA-256 checksums.

| Record | Local filename | SHA-256 |
| --- | --- | --- |
| 4662 | `Canon-R6-full.CR3` | `81fab349ae9080fd0172583b7fd5ea36806e95ffa434909d2ccc6527dde34ee6` |
| 4660 | `Canon-R6-craw.CR3` | `4775df76433b1e5844bc7a42b95d93efc8438c0a4cd9681e120e23fe3e3007e8` |
| 4661 | `Canon-R6-crop.CR3` | `6156ee9cfd1a61e08719a8309095d05162891fd2adb8dd1505b31d4716dcee05` |

Make a rotation fixture from verified record 4662 by changing only the
little-endian IFD0 Orientation value in `CMT1` at offset `0x19a` from
`01 00` to `06 00`. Its SHA-256 is
`061b2c914e2c639a9c86b32b0aee0dd51819d1b8e3fc879a01809b394ad0f08c`.

```powershell
$env:HYPERBROWSE_CANON_R6_HDR_FIXTURES = '<local fixture directory>'
$root = $env:HYPERBROWSE_CANON_R6_HDR_FIXTURES
$bytes = [IO.File]::ReadAllBytes((Join-Path $root 'Canon-R6-full.CR3'))
$bytes[0x19a] = 6
[IO.File]::WriteAllBytes((Join-Path $root 'Canon-R6-orientation6.CR3'), $bytes)
Get-FileHash (Join-Path $root 'Canon-R6-orientation6.CR3')
.\build\tests\Release\HyperBrowseTests.exe --canon-r6-hdr-fixtures
.\build\tests\Release\HyperBrowseTests.exe --viewer-canon-r6-raw-hdr-pilot
```

Both Release checks passed. The fixture check verified exact RGB16 helper
parity, exact clockwise rotation to 3670 x 5496, matching SDR portrait
dimensions, and rejection of C-RAW and 1.6x crop RAW. None of the
20,170,320 active CFA samples reached sensor white, and no RGB16 channel
hit the upper rail. Two wet stone patches reached 226 and 373 encoded
nits in the FP16 frame (about 161 and 240 in SDR); a figurine midtone
stayed near 23 nits. At the 240-nit reference the 10th, 50th, and 75th
percentiles stayed within 0.13 nit of SDR. These are source values, not
measurements of emitted light.

HDR-to-SDR-to-HDR handoff preserved the frame and view geometry, and
the C-RAW control stayed SDR on the HDR display. The first SDR paint
was at 615 ms and the first HDR present at 2,646 ms. Peak test-process
working set was 704 MiB, excluding the RAW helper and GPU. These results
cover one full RAW scene and a metadata-only rotation derivative.

The CR2 fixture and viewer checks, D7000 and K-5 fixture checks, and
`--raw-decoder` passed. The two build commands and focused CTest selections
from the CR2 qualification also passed again (8/8 Release, 5/5 LibRaw-off).
The owner reported that the Canon R6 visual retest looked good.

### Sony a7S III full-resolution ARW qualification (Phase 5)

The pilot accepts full-resolution, single-image, uncompressed 14-bit Bayer
ARW from the Sony a7S III (`ILCE-7SM3`). The native readout is 4288 x 2848.
LibRaw's 4256 x 2848 active image matches WIC; do not apply the smaller
4240 x 2832 inset. Both a7S III samples report 14-bit data and the same
dimensions. LibRaw's `SonyRawFileType` distinguishes uncompressed (`0`)
from lossy compressed (`2`); its `Quality` field is `6` for both.

Download these CC0 files from [raw.pixls.us](https://raw.pixls.us/) by
record number and verify their SHA-256 checksums.

| Record | Local filename | SHA-256 |
| --- | --- | --- |
| 5417 | `Sony-a7SIII-uncompressed.ARW` | `876c7b74c957b6d8c7f9a1c285806d4a3f62269c1a3af070965bcc02fcf903f1` |
| 5418 | `Sony-a7SIII-compressed.ARW` | `17e35d98d448b44164ecf414f980e9248b5829233e83a1adbee396b6c1a1a0c6` |
| 7366 | `Sony-a9III-crop.ARW` | `07ac73fb5a2a3aacf741f06678975f8fbe9c42a981db21449a7517ef812d1221` |

Record 5417 is used unchanged to check native RAW decoding. It does not
reach the pilot's HDR shoulder. Two local derivatives from the verified
original check orientation and highlight rendering separately. The
portrait changes only IFD0 Orientation at `0x4e`. The bracket applies
synthetic +2 EV to the active Bayer samples above code 512, leaving
metadata, previews, and the 32 columns outside the active image unchanged.
It is not a second camera capture.

```powershell
$env:HYPERBROWSE_SONY_A7S3_HDR_FIXTURES = '<local fixture directory>'
@'
import hashlib, os, sys
from pathlib import Path

root = Path(os.environ["HYPERBROWSE_SONY_A7S3_HDR_FIXTURES"])
raw = (root / "Sony-a7SIII-uncompressed.ARW").read_bytes()
assert hashlib.sha256(raw).hexdigest() == "876c7b74c957b6d8c7f9a1c285806d4a3f62269c1a3af070965bcc02fcf903f1"
assert raw[0x4e:0x50] == b"\x01\0"
(root / "Sony-a7SIII-orientation6.ARW").write_bytes(raw[:0x4e] + b"\x06\0" + raw[0x50:])

assert sys.byteorder == "little"
bracket = bytearray(raw)
strip = memoryview(bracket)[2109440:2109440 + 24424448].cast("H")
for row in range(2848):
    start = row * 4288
    for i in range(start, start + 4256):
        if strip[i] > 512:
            strip[i] = 512 + 4 * (strip[i] - 512)
assert max(strip) < 16383
(root / "Sony-a7SIII-highlights.ARW").write_bytes(bracket)
'@ | python -
```

| Derived file | SHA-256 |
| --- | --- |
| `Sony-a7SIII-orientation6.ARW` | `ad55b84acb777055ca030ce97a361141a28eb5efed4bc4f6913d9114c914eb73` |
| `Sony-a7SIII-highlights.ARW` | `6d60bb6634a2ade58a17ee95fe308fbdd255aa4a028d8577f0fb021ed6b61679` |

```powershell
cmake --build --preset release --target HyperBrowse HyperBrowseTests
.\build\tests\Release\HyperBrowseTests.exe --sony-a7s3-hdr-fixtures
.\build\tests\Release\HyperBrowseTests.exe --viewer-sony-a7s3-raw-hdr-pilot
ctest --preset release-tests -R '^(HyperBrowseViewerFitSmoke|HyperBrowseViewerHdrProbeSmoke|HyperBrowseD500LinearRawSmoke|HyperBrowseViewerOverlaySmoke|HyperBrowseViewerInteractionSmoke|HyperBrowseColorManagementSmoke|HyperBrowseSettingsSmoke)$'
cmake --build .\build\libraw-off --config Release --target HyperBrowse HyperBrowseTests
ctest --test-dir .\build\libraw-off -C Release --output-on-failure -R '^(HyperBrowseViewerHdrProbeSmoke|HyperBrowseD500LinearRawSmoke|HyperBrowseViewerOverlaySmoke|HyperBrowseSettingsSmoke)$'
```

Both builds, both Sony scenarios, all seven Release CTests, and all four
LibRaw-disabled CTests passed. The native fixture matched the helper
RGB16 output exactly, and the portrait matched the expected clockwise
rotation and SDR dimensions. The compressed ARW and uncompressed a9 III
crop were rejected for HDR. The R6 fixture and live viewer scenarios, 7D,
K-5 and D7000 fixture scenarios, and `--raw-decoder` also passed.

The bracket's highest CFA code was 15,976 of 16,383, and no RGB16 channel
hit the upper rail. Two sky patches in the prepared FP16 frame reached
200 and 281 encoded nits; a tree midtone stayed at 12 nits. The 10th,
50th, and 75th percentiles stayed within 0.19 nit of the SDR preview.
These are source values, not measurements of emitted light. The live
viewer retained the prepared frame and view geometry on HDR-to-SDR-to-HDR
handoff, and kept the compressed control in SDR on the HDR display. First
SDR paint was at 558 ms, first HDR present at 2,518 ms, and peak test-process
working set was 737 MiB, excluding the RAW helper and GPU.

The owner reported that the Sony a7S III visual retest looked good.

### Initial viewer HDR luminance histogram

The first HDR chart kept the Histogram pane's placement and visibility
settings while switching from SDR RGB to RAW HDR luminance. The bins
counted all prepared image pixels before display-specific tone mapping,
with a 240-nit reference-white marker on the 0-600 nit axis.

```powershell
cmake --build --preset release --target HyperBrowse HyperBrowseTests
ctest --preset release-tests -R '^(HyperBrowseViewerOverlaySmoke|HyperBrowseViewerHdrProbeSmoke|HyperBrowseViewerFitSmoke|HyperBrowseViewerInteractionSmoke|HyperBrowseColorManagementSmoke|HyperBrowseSettingsSmoke)$'
.\build\tests\Release\HyperBrowseTests.exe --viewer-canon-r6-raw-hdr-pilot
```

The Release build and all six CTests passed. The overlay smoke test drew
the HDR pane offscreen and verified both the luminance trace and the
reference-white line. The R6 scenario verified that all 20,170,320 pixels
were counted, that the graph captured highlights above reference white,
and that moving to SDR restored the RGB histogram in the same pane.
The LibRaw-disabled Release build also passed the overlay, HDR probe, and
settings smoke tests.

Three runs of the R6 scenario before and after the change measured median
time to first SDR paint of 588 ms and 595 ms, respectively. Median time
to first HDR present was 2,522 ms before and 2,623 ms after. These are
end-to-end timings, not an isolated histogram benchmark. Binning runs
in the existing HDR worker pass and adds 1 KiB of counts to the frame;
it needs no extra image allocation or GPU readback.

### Combined viewer HDR RGB and luminance histogram

The HDR pane now draws three linear RGB distributions alongside the neutral
luminance trace. All four use the same reference scale and pixel-count
axis. The offscreen overlay test checks all four traces and the reference
marker. The live R6 test verifies that each channel counts every pixel and
matches its FP16 channel distribution within bin-edge rounding. It also
verifies that moving to SDR restores the RGB-only pane.

```powershell
cmake --build --preset release --target HyperBrowseTests
cmake --build --preset release --target HyperBrowse
ctest --preset release-tests -R '^(HyperBrowseViewerOverlaySmoke|HyperBrowseViewerHdrProbeSmoke|HyperBrowseD500LinearRawSmoke|HyperBrowseViewerFitSmoke|HyperBrowseViewerInteractionSmoke|HyperBrowseSettingsSmoke)$'
.\build\tests\Release\HyperBrowseTests.exe --viewer-canon-r6-raw-hdr-pilot
```

Both builds and all six CTests passed. The LibRaw-disabled build and the
four focused tests listed below also passed. Over three R6 runs before
and after, median time to first SDR paint was 579 ms versus 639 ms, and
first HDR present was 2,539 ms versus 2,859 ms. These are end-to-end
timings, not isolated histogram costs. The three channel distributions
add 3 KiB of counts per HDR frame and are collected in the existing worker
pass with no extra decode or readback.

The owner reported that the combined histogram and display-aware
highlights looked good on their HDR1400 display. This was a visual check,
not a luminance measurement.

### Display-aware RAW HDR highlights

The viewer expands highlights above the fixed 240-nit reference white
on outputs reporting more than 600 nits, with a 1,400-nit ceiling.
Changing displays reuses the prepared RAW frame. The histogram still
shows its 0-600 nit reference values before display adaptation.

With the RAW fixture variables set as above, these Release checks passed:

```powershell
cmake --build --preset release --target HyperBrowse HyperBrowseTests
.\build\tests\Release\HyperBrowseTests.exe --viewer-hdr-hardware
.\build\tests\Release\HyperBrowseTests.exe --viewer-canon-r6-raw-hdr-pilot
.\build\tests\Release\HyperBrowseTests.exe --viewer-canon-7d-raw-hdr-pilot
.\build\tests\Release\HyperBrowseTests.exe --viewer-raw-hdr-pilot
ctest --preset release-tests -R '^(HyperBrowseViewerFitSmoke|HyperBrowseViewerHdrProbeSmoke|HyperBrowseD500LinearRawSmoke|HyperBrowseViewerOverlaySmoke|HyperBrowseViewerInteractionSmoke|HyperBrowseSettingsSmoke)$'
```

GPU readback of synthetic patches verified unchanged 80- and 240-nit
values and preserved RGB ratios. The 600-nit reference peak reached
1,000 or 1,400 encoded nits at the corresponding reported peak. A
reported 4,900 nits stayed at the 1,400-nit ceiling within FP16 rounding.
Windows reported two HDR outputs (4,900 and 340 nits) and one SDR output.
The R6, 7D, and D500 scenarios started on the higher-reported output,
reused their frames across both HDR outputs, then fell back to SDR and
returned to HDR without losing the prepared frame or view geometry.
These checks do not measure light emitted by the display.

All six Release CTests passed. The LibRaw-disabled build also succeeded,
and all four focused tests passed:

```powershell
cmake --build .\build\libraw-off --config Release --target HyperBrowse HyperBrowseTests
ctest --test-dir .\build\libraw-off -C Release --output-on-failure -R '^(HyperBrowseViewerHdrProbeSmoke|HyperBrowseD500LinearRawSmoke|HyperBrowseViewerOverlaySmoke|HyperBrowseSettingsSmoke)$'
```

### Adobe-converted Nikon D500 Bayer DNG evidence (Phase 5)

The local Adobe DNG Converter 17.1 exports used a 5600 x 3728, single-sample
Bayer main image with lossless JPEG compression and 16-bit storage. The
default crop starts at (16, 8) and measures 5568 x 3712. These DNG 1.7 files
also contain smaller linear fast-load images; the selected main RAW is
the Bayer one. In two locally tested NEF/DNG pairs all 20,876,800 CFA
samples matched exactly. The source photos are not distributed.

On the tested Windows installation, WIC opened a 1024 x 683 embedded
preview as the first frame of the supplied DNGs. The viewer now routes
the qualified layout through LibRaw for full-resolution SDR, regardless
of whether HDR is enabled. Both viewer renditions use the 5600 x 3728
active Bayer image rather than the smaller default crop. The Raw helper
preference is honored, and if full-resolution SDR decoding fails the
viewer can still use the embedded preview. Unqualified files, thumbnails,
and export paths keep their existing decode behavior.

For comparison, Adobe DNG Converter 17.1 produced DNG 1.4 exports from
the CC0 Nikon D500 14-bit lossless NEF ([raw.pixls.us record 2512](https://raw.pixls.us/),
SHA-256 `90995baaad6eb2f8c0257b8a38ff6c25557fa8d411f29b84630759d9563e35fd`).
With `-c -p0`, WIC opened a 256 x 171 thumbnail. With `-c -p2` (full-size
JPEG preview), it opened a 5568 x 3712 image, the size of the default
crop. Both exports still had the same full-resolution Bayer source. A
full-size JPEG preview is not required by the qualified viewer path.

To reproduce the qualified medium-preview fixture, save record 2512 as
`Nikon-D500-public.NEF` and run Adobe DNG Converter 17.1 for Windows:

```powershell
$env:HYPERBROWSE_ADOBE_D500_HDR_FIXTURES = '<local fixture directory>'
$root = $env:HYPERBROWSE_ADOBE_D500_HDR_FIXTURES
$converter = Join-Path $env:ProgramFiles 'Adobe\Adobe DNG Converter\Adobe DNG Converter.exe'
$options = '-c -p1 -fl -dng1.7.1 -d "{0}" -o Nikon-D500-adobe.DNG "{0}\Nikon-D500-public.NEF"' -f $root
Start-Process -FilePath $converter -ArgumentList $options -Wait
$options = '-c -p0 -d "{0}" -o Nikon-D500-public-no-preview.dng "{0}\Nikon-D500-public.NEF"' -f $root
Start-Process -FilePath $converter -ArgumentList $options -Wait
$bytes = [IO.File]::ReadAllBytes((Join-Path $root 'Nikon-D500-adobe.DNG'))
# For this conversion, the little-endian IFD0 Orientation value is at 0x7e.
if ($bytes[0x7e] -ne 1 -or $bytes[0x7f] -ne 0) { throw 'Unexpected orientation field' }
$bytes[0x7e] = 6
[IO.File]::WriteAllBytes((Join-Path $root 'Nikon-D500-adobe-orientation6.DNG'), $bytes)
```

The fixture test verifies full-resolution SDR output and exact RGB16
helper parity, clockwise orientation, matching SDR/HDR portrait dimensions,
and rejection of the unqualified DNG 1.4 control. The live test uses a
local higher-headroom conversion from the same layout:

```powershell
$env:HYPERBROWSE_ADOBE_D500_HDR_HIGHLIGHTS = '<local qualified DNG with highlight headroom>'
cmake --build --preset release --target HyperBrowseTests
.\build\tests\Release\HyperBrowseTests.exe --adobe-d500-hdr-fixtures
.\build\tests\Release\HyperBrowseTests.exe --viewer-adobe-d500-raw-hdr-pilot
cmake --build --preset release --target HyperBrowse
ctest --preset release-tests -R '^(HyperBrowseViewerFitSmoke|HyperBrowseViewerHdrProbeSmoke|HyperBrowseD500LinearRawSmoke|HyperBrowseViewerOverlaySmoke|HyperBrowseViewerInteractionSmoke|HyperBrowseColorManagementSmoke|HyperBrowseSettingsSmoke)$'
```

Both builds and both Adobe checks passed, as did the Pentax K-5 fixture and
live viewer checks, `--raw-decoder`, and all seven focused Release CTests.
The Adobe live check retained the frame and view geometry across HDR and
SDR displays. The prepared histogram counted 367,749 pixels above
reference white, including 342,164 above 281 encoded nits. At the 10th,
50th, and 75th percentiles, SDR and HDR differed by at most 0.061 nit.
These are source values, not measurements of emitted light. The first
full-resolution SDR paint was at 2,109 ms, first HDR present at 4,459 ms,
and peak test-process working set was 578 MiB, excluding the RAW helper
and GPU.

The owner visually approved the qualified Adobe DNGs in the Release viewer.

```powershell
cmake --build .\build\libraw-off --config Release --target HyperBrowse HyperBrowseTests
ctest --test-dir .\build\libraw-off -C Release --output-on-failure -R '^(HyperBrowseViewerHdrProbeSmoke|HyperBrowseD500LinearRawSmoke|HyperBrowseViewerOverlaySmoke|HyperBrowseSettingsSmoke)$'
ctest --test-dir .\build\libraw-off -C Release --output-on-failure --timeout 40 -R '^HyperBrowseSettingsSmoke$'
ctest --test-dir .\build\libraw-off -C Release --output-on-failure --timeout 20 -R '^HyperBrowseDialogGeometrySmoke$'
```

The LibRaw-disabled build passed. Its HDR probe, linear RAW, viewer
overlay, and dialog geometry tests passed. The full LibRaw-disabled
Settings test previously timed out; the LibRaw-enabled Release Settings
test passed. After all open HyperBrowse instances were closed, the
LibRaw-disabled Settings test passed an initial retry, five consecutive
runs with `--repeat until-fail:5`, and the focused five-test run below.
Each Settings run took about 4 seconds. The earlier timeout did not
recur; its cause was not confirmed.

```powershell
ctest --test-dir .\build\libraw-off -C Release --output-on-failure --timeout 40 --repeat until-fail:5 -R '^HyperBrowseSettingsSmoke$'
ctest --test-dir .\build\libraw-off -C Release --output-on-failure --timeout 40 -R '^(HyperBrowseViewerHdrProbeSmoke|HyperBrowseD500LinearRawSmoke|HyperBrowseViewerOverlaySmoke|HyperBrowseSettingsSmoke|HyperBrowseDialogGeometrySmoke)$'
```

### Linear DNG evidence (Phase 5)

The linear case is separate from Bayer DNG. The CC0 iPhone 12 Pro sample
`IMG_1361.DNG` ([raw.pixls.us record 4264](https://raw.pixls.us/)) has
SHA-256 `e91e77a4533ed7cce551d83330676ea5c47dd5e55fb38adda7819366afdbdfc2`.
Although the archive download label says 8-bit, the full-resolution raw
IFD has three 12-bit samples per pixel and `PhotometricInterpretation=34892`
(`LinearRaw`). The 8-bit image is the preview. The source also carries
a linearization table, a spatial `ProfileGainTableMap`, a profile tone
curve, and a semantic-mask subimage.

Vendored LibRaw decoded the 4032 x 3024 source to 3024 x 4032 linear RGB16
after applying the file's orientation, with no RGB16 channel rails. This
did not qualify the rendering: at 240-nit reference white, a local
comparison using the pilot's global tone match estimated the blue sky
would shift from 112 to 135 nits and the foreground from 36 to 21 nits
when HDR arrived. A global tone match does not reproduce the file's
spatial profile. This is source analysis, not a physical display check.

The Release helper rejected the sample in `linear-rgb16` mode (exit code 1,
no output) and returned an oriented 3024 x 4032 BGRA response in `full`
mode. ProRAW and other linear DNGs remain SDR; this sample is not a
qualification for simpler linear DNGs or a request to render gain-map
exports as HDR.

#### Plain 16-bit LinearRaw reference fixture

A separate reference fixture was derived from the verified CC0 Pentax
K-5 scene (record 1479), not from ProRAW and not from a new camera capture.
The Release helper's `linear-rgb16` output was wrapped in an uncompressed
DNG 1.4 with three unsigned 16-bit channels, `LinearRaw` photometric
interpretation, linear sRGB colorimetry, and no spatial gain map,
tone profile, or opcodes. Only the pixel values were carried over from
the camera source. This fixture describes one controlled layout, not
outputs from a commercial converter.

| Derived file | SHA-256 |
| --- | --- |
| `Pentax-scene-linear-reference.DNG` | `5684392fae59175b3a18d947dc5aae6c040e408d42b1ae3c81d251d7a63a78c0` |
| `Pentax-scene-linear-reference-orientation6.DNG` | `1a8ee7b126a0f45ffdbe45a41f07623b84a31dc5db81b22a520b31d93b94aa0c` |

With the pilot's decode settings, vendored LibRaw produced 4928 x 3264
RGB16 with no clipped channel rails. The result differed from the
input by at most one RGB16 code across 112,860 sampled pixels. The
Orientation=6 copy decoded to 3264 x 4928, with exact clockwise rotation
of those pixels. WIC recognized both orientation values, and the Release
SDR helper produced the matching oriented dimensions.

At 240-nit reference white, the plain fixture's shaded fabric matched
27.3 nits in SDR to 27.4 nits under the pilot tone curve. Two lit patches
mapped from 79.6 and 110.7 nits in SDR to 111.0 and 271.7 nits with the
curve. These are local pixel estimates, not live viewer or monitor
readbacks. No HDR allowlist change was made. A product rule would need
to positively distinguish this plain layout from linear files with
unsupported rendering metadata, not just check bit depth and CFA absence.

### Other smoke coverage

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
