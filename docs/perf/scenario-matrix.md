# Performance Scenario Matrix

The automated runner currently measures the scenarios below. Metrics not
listed here are not inferred from these measurements.

| Scenario | Dataset/workload | Current measurements | Execution class |
| --- | --- | --- | --- |
| Process startup and first visible thumbnail | A, small mixed folder | First-window visibility, visibility-to-first-thumbnail, process-to-first-thumbnail | Automated in Release CI |
| Persistent thumbnail-cache microbenchmark | `cache-micro-v1`, fixed synthetic workload | Disk-hit latency, store throughput, compaction, cache-worker queue delay, hidden-window scroll dispatch | Automated in Release CI |
| Large-folder enumeration, time to 50 thumbnails, metadata throughput | B/C | No stable measurement producer yet | Not instrumented; manual investigation only |
| Physical scroll hitches and selection responsiveness | B/C | No physical input or dropped-frame instrumentation | Manual/hardware-dependent |
| Viewer open, full decode, navigation, and prefetch effectiveness | A/D/E | No repeatable runner scenario yet | Not instrumented; manual investigation only |
| WIC versus nvJPEG format throughput | B/C | CI compiles both decode configurations; current benchmark does not decode the dataset | Not measured by the current runner |
| A6 WIC versus GPU thumbnail scaling | B/C/E, 256 px and largest thumbnail preset | No paired producer; decode, scale, upload, completion/readback, and cache-ready costs are not compared | Not implemented; blocked on reviewed D3/A8 baselines and verified hardware-GPU execution |
| RAW embedded-preview/full-decode behavior | D, locally staged manifest-backed NEF/NRW | Dataset staging and identity only; no automated decode measurement | Hardware/codec-dependent manual investigation |
| Peak/steady memory and CPU/GPU utilization | C/E | No stable sampling producer in the current suite | Manual/profiler-dependent |

Dataset A-E generation is reproducible. A dataset's `dataset.json` contains its
file inventory and SHA-256 values; generated binaries live under `build/` and
are not committed. Dataset D is available only when valid local inputs and a
completed `raw-manifest.json` are supplied. The template does not contain RAW
media.

## UI responsiveness audit

Distinguish a busy worker from a blocked message loop. The UI can repaint a
delayed, nonmodal notice while work is pending on a worker; a Win32 timer
cannot show one if the UI thread is already stuck in a filesystem, shell, or
rendering call. Prefer moving that work off the UI thread or bounding each
presentation batch. Use a percentage only when a service reports a total.

| Workflow | Feedback and remaining risks |
| --- | --- |
| Folder navigation and tree expansion | Folder scanning and tree placeholders already indicate work. Switching folders no longer joins the old watcher on the UI thread. History traversal and some tree-root and drag-target probes still perform synchronous filesystem lookups; prioritize these for disconnected drives. |
| Quick Actions, copy, move, and Duplicate | Menu and row interaction no longer checks saved paths. Destination validation and filename planning run on the file worker. File status is visible in the browser, taskbar, and originating viewer. Large undo/redo identity checks and completion reconciliation can still take time on the UI thread. |
| Viewer open, navigation, and compare | Initial loads and compare tiles have placeholders. Replacement decodes show a notice after 250 ms without blanking the previous image. Very large bitmap uploads and paints still run on the UI thread; measure these separately from decode time. |
| Browser filters, sorting, and thumbnails | Thumbnails and metadata have local loading states and do not warrant a global wait indicator. Changing a filter or presenting a large or recursively enumerated collection can still spend time ordering items on the UI thread. |
| Batch conversion, image commands, and cache maintenance | Conversion reports counts; image commands show status in the browser; explicit cache maintenance has a progress dialog. Packing large clipboard bitmaps still runs on the UI thread after decode. |
| Native shell dialogs and shutdown | Native dialogs own their own prompts. Shell extensions can still delay context menus and Properties. Closing during an active file operation reports cancellation and waits for Windows; there is no safe forced timeout. |

Focused smokes verify that a blocked watch can be replaced in under 250 ms and
that a delayed decode repaints after the 250 ms threshold while retaining the
displayed image. These are controlled local scenarios, not measurements of
SMB timeouts, shell extensions, or GPU driver stalls.

## Baseline State

`baseline.json` currently preserves the existing absolute CI guardrails and
defines separate profiles for the two Release decode paths. Relative baselines
are deliberately marked `collecting`: this workspace cannot produce the ten
independent hosted workflow samples required for calibration. CI retains five
repetitions per scenario per workflow run for 90 days. Once ten successful
artifacts exist for each profile, review their distributions, update the
profile metrics and tolerances, mark it calibrated, and remove
`-AllowProvisionalBaseline` from the workflow invocation. Until then, the
absolute startup and cache limits remain active and no local measurement is
claimed as a hosted-runner baseline.

## A5/A6 Decision

The current reports do not measure WIC scale-path allocation pressure or a
paired CPU/WIC versus GPU scale comparison. That is missing evidence, not
evidence of either benefit or lack of benefit. Keep further A5 WIC pooling and
A6 GPU scaling deferred until those measurements are added and reviewed. The
A6 execution and go/no-go contract is in
[Prompt 03](../../specs/FUTURE-ROADMAP-PROMPT-03-A6-GPU-THUMBNAIL-SCALING.md).
The hosted collection and paired hardware run sequence is in
[Prompt 04](../../specs/FUTURE-ROADMAP-PROMPT-04-HOSTED-EVIDENCE-AND-A6-PAIRED-BENCHMARK.md).
