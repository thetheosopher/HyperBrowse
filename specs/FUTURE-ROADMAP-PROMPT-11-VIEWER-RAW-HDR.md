# Long-Horizon Prompt 11: Viewer-Only RAW HDR

Status: Proposed implementation plan. No HDR capability or validation is
claimed yet.

## Goal

Show captured highlight detail above SDR white in HyperBrowse's single-image
viewer on an HDR-enabled Windows display. Validate **Nikon D500, 14-bit
lossless-compressed NEF** first. When HDR is off or unavailable, the same
file should still open through today's SDR path. Keep the browser,
thumbnails, and persistent caches unchanged.

The pilot should produce a neutral RAW rendition: use camera white balance
where available, keep midtones at a normal brightness, and roll off highlights
to fit the display. A RAW file supplies relative sensor values, not a
finished HDR image or absolute luminance in nits. Fourteen bits of source
precision do not prove that a shot contains usable highlight headroom.
Do not aim to recover sensor-clipped detail or reproduce an Adobe edit.

## Run With Goal

Use **High reasoning effort** for implementation. This is a multi-phase
feature, not a single renderer change. Use **Extra High (`xhigh`)** if
investigating where RAW highlights clip, or diagnosing a swap-chain,
monitor-switch, or device-loss issue that a focused High-effort slice did not
resolve. Medium is enough for straightforward follow-up tests and docs once
the behavior is settled. Effort levels depend on the selected model.

Start with this [Copilot CLI goal](https://docs.github.com/copilot/reference/copilot-cli-reference/cli-command-reference):

```text
/goal Read specs\FUTURE-ROADMAP-PROMPT-11-VIEWER-RAW-HDR.md and execute Phases 0 and 1 only. Prove a viewer-only HDR presentation path with a known luminance ramp and verify that normal SDR viewing is unchanged. Report automated and physical-display results separately. Stop at the Phase 1 gate; do not start RAW decoding or ship a setting.
```

In a session without `/goal`, paste the objective without the command prefix.
Start a new goal for each subsequent phase using the recorded gate evidence.
If a required fixture, physical display, or agreed design decision is
missing, report the blocker rather than treating an unverified gate as passed.

## Scope and Starting Points

- Pilot: single-image viewing, windowed and full screen, behind an opt-in
  developer switch until the release gate. Compare and slideshow keep working
  in SDR. Do not add a shortcut, auto-enable Windows HDR, or require new GPU
  hardware for existing SDR viewing.
- Out of scope: RAW editing or export, bracket merging, new file associations,
  new codec dependencies, forced updates to LibRaw, and HDR in the browser,
  thumbnails, histograms, or other shell surfaces.
- The [existing color-management contract](PRODUCT_SPEC.md#display-color)
  remains unchanged for SDR. Do not reuse its monitor-transformed pixels as
  input to HDR composition. Convert HDR content from its source/working space
  and let Windows handle the display output transform.
- The [vendored LibRaw camera list](../external/libraw/src/tables/cameralist.cpp)
  already lists the D500. That is a starting point, not validation of the
  selected recording mode. In [ImageDecoder.cpp](../src/decode/ImageDecoder.cpp),
  the current full-size RAW path tries WIC first and LibRaw's postprocess
  targets 8-bit RGB treated as sRGB. An HDR request needs a separate decode
  intent before that reduction, not expansion of an existing SDR bitmap or
  embedded JPEG preview.
- The viewer owns its target lifecycle in
  [ViewerWindowRendering.cpp](../src/viewer/ViewerWindowRendering.cpp) and
  handles painting and display notifications in
  [ViewerWindowMessages.cpp](../src/viewer/ViewerWindowMessages.cpp).
  Prefer a viewer-local HDR presentation path that reuses the existing
  geometry, input, and overlay code. Do not migrate the shared browser
  renderer or rewrite the viewer window procedure to prove the feature.

## Phase 0: Establish the Baseline

1. Read the [contribution guidance](../.github/copilot-instructions.md),
   [C++ instructions](../.github/instructions/cpp.instructions.md),
   [architecture](../docs/architecture.md), and [testing guide](../docs/testing.md).
   Confirm the decoder, helper, renderer, and worker-lifetime seams in the
   current tree before editing.
2. Record the tested OS build, GPU/driver, display(s), Windows HDR state, and
   SDR white setting. Capture how the existing viewer opens and navigates
   local RAW files, including time to first visible image and memory use.
   Record baseline variation so the disabled-path regression check has a
   measured comparison.
3. Use two owner-supplied D500 files in the selected recording mode: one
   scene with intact bright detail (for example a window or textured clouds)
   and one ordinary, evenly lit control. Record the camera, recording mode,
   orientation, and input identity. If appropriate, use the existing
   [RAW fixture manifest](../tests/benchmark-datasets/raw-manifest.template.json)
   for local staging. Do not check in or distribute personal photos by default.
   A synthetic chart is enough to start Phase 1 if NEFs are not yet available.

**Gate:** The SDR baseline and hardware availability are recorded. The
physical-display test and RAW fixture requirements are explicit.

## Phase 1: Prove HDR Presentation Without RAW

1. Prototype D3D11-backed Direct2D with a viewer-local DXGI flip-model swap
   chain using `DXGI_FORMAT_R16G16B16A16_FLOAT` and linear scRGB. Follow
   [Microsoft's Advanced Color guidance](https://learn.microsoft.com/en-us/windows/win32/direct3darticles/high-dynamic-range).
   Check for active HDR on the output associated with the viewer, not just
   whether the monitor supports HDR. Keep the existing Direct2D/GDI path for
   SDR and for failures; do not interleave legacy painting and flip-model
   presentation on the same window.
2. Feed opaque neutral test patches of **80, 400, and 1000 nits** into the
   HDR path. Before any display-specific rolloff, their scRGB RGB values
   should be **1.0, 5.0, and 12.5**, respectively. Check the actual FP16
   target with readback or equivalent numeric instrumentation, not merely
   swap-chain creation. When SDR chrome is drawn on that same HDR surface,
   linearize it and scale it to Windows' SDR white level rather than applying
   the HDR image's brightness policy to the UI.
3. Keep the probe off by default. Assess resource handoff on resize, DPI
   change, movement to an equal-DPI SDR monitor, Windows HDR toggles, and
   device loss. Reuse monitor/display notifications where appropriate.
   Recheck output capabilities after display changes; don't rely on a stale
   cached DXGI output or the primary monitor. Start with full HDR paints
   rather than assuming legacy partial-overlay repaints retain prior pixels.

**Gate:** Numeric evidence shows the FP16 target preserves all three patch
values. Physical HDR review confirms visible highlight separation and normal
UI white, with a working SDR fallback. Ordinary screenshots and virtual
displays do not pass the physical gate; report it as pending if necessary.

## Phase 2: Prove D500 Highlight Headroom Without the Display

1. Add an explicit high-precision LibRaw decode intent for the pilot, without
   changing the existing WIC-first SDR path or RAW thumbnail/preview paths.
   Evaluate linear 16-bit LibRaw output before introducing lower-level
   processing. Verify black/white levels, white balance, color-space mapping,
   and orientation against the actual fixture. Establish whether a LibRaw
   processing stage clips highlights before export; increasing output bit
   depth alone is not a fix.
2. Keep the decoded result scene-linear, with an explicit working space and
   orientation applied once. Keep exposure normalization and display
   adaptation separate from source decode. Define diffuse white for the
   neutral rendition and test a smooth luminance rolloff for the available
   HDR headroom. Evaluate the existing
   [Direct2D tone-map effect](https://learn.microsoft.com/en-us/windows/win32/direct2d/hdr-tone-map-effect)
   before writing bespoke GPU math. Do not scale unrelated midtones just to
   make the output qualify as HDR.
3. Measure two distinct, unclipped highlight regions and a diffuse-white
   reference in the controlled NEF. Verify that both bright regions retain
   their order and separate levels above that reference after the neutral
   rendition, with a known HDR target. Check the ordinary shot for stable
   midtones. Record where precision is lost if the test fails; stop before
   proposing a larger decoder change or a new dependency.

**Gate:** A real D500 NEF in the selected recording mode demonstrably
retains useful headroom. The fixture and numerical measurements are recorded;
the SDR decode and thumbnails remain unchanged.

## Phase 3: Integrate the Opt-In Viewer Pilot

1. Hook the decode intent into the existing worker/result path in
   [ViewerWindowNavigation.cpp](../src/viewer/ViewerWindowNavigation.cpp).
   Keep decode, helper I/O, and full-size conversions off the UI thread.
   Reject stale work by source identity, request, and the relevant
   output/settings generation. Preserve zoom, pan, orientation, focus, and
   the last valid frame until its replacement is ready. Test rapid
   navigation, monitor changes, preference changes, and close during decode.
2. Honor the existing out-of-process RAW preference. If a separate HDR
   helper response is required, extend the versioned
   [RAW helper protocol](../src/decode/RawHelperProtocol.cpp) with a typed,
   size-checked pixel payload; keep SDR messages compatible. Do not silently
   replace configured helper decoding with in-process HDR decoding.
3. Keep high-precision source pixels monitor-independent. Account for CPU,
   GPU, and helper copies against an explicit byte budget before allocating.
   An RGBA16F surface costs eight bytes per pixel before overhead. Begin
   with the active image; skip speculative HDR prefetch and persistent HDR
   cache writes. Reuse retained source pixels where possible so moving an
   open image to a different display does not require decoding it again.
4. On unsupported inputs, missing display support, or decode, allocation,
   or presentation failure, use the current SDR rendition with a diagnostic
   reason. Do not silently return washed-out pixels or a permanent blank
   frame. Keep the existing Color Management control for the SDR path; HDR's
   required color conversion is not optional.

**Gate:** On a physical HDR monitor, the selected NEF shows distinct
captured highlights, the ordinary shot still looks normally exposed, and
the same file falls back on SDR without losing viewer state. Focused tests
cover stale work, out-of-budget fallback, and helper behavior where changed.
Measure first-visible time, time to HDR-ready, and peak memory. The disabled
path should show no regression beyond the recorded baseline variation.

## Phase 4: Qualify and Release the Pilot

- Get owner review on physical HDR and SDR displays, including an equal-DPI
  cross-monitor move, Windows HDR on/off, an SDR white level change, and
  windowed/full-screen transitions. Record the exact tested configuration;
  software readback is not a claim about a panel's emitted luminance.
- Keep the feature opt-in for the pilot. Use the existing viewer settings
  and diagnostics conventions. Clarify active HDR versus diagnosed SDR
  fallback without a per-file dialog. Verify that SDR-only and LibRaw-off
  builds still behave as documented. Do not advertise all NEF variants.
- Update the shipped product spec, README, user guide, and validation
  documentation only when the corresponding behavior is ready to ship.

**Gate:** Owner accepts the defined D500 scope, UI, and physical display
behavior, and local regressions are cleared. Default-on HDR is a later,
separate decision.

## Phase 5: Expand Only With Evidence

Qualify additional NEF variants and camera bodies, then representative Adobe
DNG, Canon CR2/CR3, and Sony ARW files. Treat mosaiced and linear DNG as
separate fixture cases. Each expansion should establish source headroom,
orientation, memory behavior, and fallback before claiming support.

Evaluate HDR slideshow and mixed HDR/SDR compare separately. Compare should
use a common output target and keep SDR tiles at the reference white; do not
put an independent swap chain behind every tile. Rendering authored HDR
exports or gain-map photos is a separate decode project. Leave browser HDR
out unless a concrete workflow benefit outweighs thumbnail and scroll cost.

## Local Validation and Handoff

- Follow the repository's existing build and test presets. For viewer/SDR
  baseline checks, use the relevant subset of the following; include new
  focused HDR tests as they are registered:

  ```powershell
  cmake --preset vs2026-x64
  cmake --build --preset debug --target HyperBrowse HyperBrowseTests
  ctest --preset debug-tests -R '^(HyperBrowseColorManagementSmoke|HyperBrowseViewerFitSmoke|HyperBrowseViewerInteractionSmoke)$'
  ```

- At release qualification, build the equivalent Release targets and run
  the focused `release-tests` selection. Escalate to broader coverage as
  needed. Verify the exact executable launched and that it is newer than
  the changed source. Keep CUDA bundling off and do not use packaging for
  routine validation. Do not enable or dispatch hosted GitHub Actions
  without fresh explicit authorization.
- End each goal with the completed gate, exact commands and results,
  observed hardware/fixture evidence, and remaining blockers. Keep
  unrelated worktree changes intact; do not commit or push without a
  separate request.
