# Optimization: measurements

Apple M3 Max, 48 GB, macOS 27.2. `uv run scripts/benchmark.py --seconds 5 --threads none|default|all`
(sources not paced, headless). Pipeline fps; higher is better.

## Threading (2026-12-21)

| Pipeline                     | none | default | all |
|------------------------------|-----:|--------:|----:|
| HDR10 1080p tone map         | 1129 |    1150 | 176 |
| 1080p gaussian blur          | 1153 |    1149 | 177 |
| 1080p face detect + mesh     |   53 |      68 |  71 |
| 1080p face paint             |   46 |      55 |  62 |
| 1080p face swap (inswapper)  |   14 |      20 |  20 |
| Super resolution (preset)    |  146 |     156 | 164 |

- default: FaceDetector, the face analysis / tracker / effect bases and SuperResolution on their own
  thread; light filters and sources in the main loop.
- all: light pipelines collapse because a threaded source is only polled when the main loop passes.
  Tried: a threaded source polling itself every ~1 ms. Light pipelines 600-770 fps (still below
  default: hand-offs between threads), super resolution 164 -> 117, real-time video 36 -> 43 % CPU.
  Reverted.
- Decision: keep the defaults. They match "none" on light pipelines and are within ~10 % of "all"
  on heavy ones.

## Per-module defaults (2026-12-21)

Every module was timed in every preset (ms per frame, real-time playback). Over ~5 ms or blocking
and in the main loop: FingerTipFinder 39 ms, ProxyComposite 6.4 ms, Camera (read waits for the next
frame). All model modules were already threaded via their bases. GUI latency is `/pipeline/stats`
while playing:

| Module (preset)                       | Main loop          | Own thread         | Default  |
|---------------------------------------|-------------------:|-------------------:|----------|
| FingerTipFinder (tracking-fingertips) | 28 ms, 22.2 fps    | 1.1 ms, 19.8 fps   | thread   |
| Camera (camera -> blur)               | 26 ms              | 5 ms, 24 fps       | thread   |
| ProxyComposite (bench-swap-8k-proxy)  | 1.3 ms, 7.6 fps    | 1.3 ms, 7.9 fps    | main     |
| Tuio (0 ms a frame)                   | -                  | -                  | main     |

Throughput of a single chain does not change: it runs at its slowest module either way. The thread
keeps that module from delaying the API and windows. Threading FingerTipFinder exposed a race (its
output list was refilled without the stream lock); fixed.

Video decode at 8K software (6 ms, bench-decode-8k) stays in the main loop: that preset measures it,
and threaded sources were slower (above).

## Main loop and filters (2026-12-21)

| Change                                            | Before  | After   |
|---------------------------------------------------|--------:|--------:|
| Main loop wakes on input (was every 5 ms): blur   | 122 fps | 978 fps |
| Same: HDR tone map                                | 129 fps | 886 fps |
| Box blur via sepFilter2D: 4K, 4 filters in a row  |  27 fps | 178 fps |
| Filters share their input (no clone), 4K          | 11.9 ms | 11.2 ms per blur (before sepFilter2D) |
| ImageDisplay shrinks to window pixels: 8K window  | 8.9 fps |  35 fps |

## Left

- Pipeline thread: modules without `use_thread` still run on the main thread, between API calls and
  window updates (a heavy one delays both: status 208 ms with a 4K median blur).
- Input copies in other modules (SuperResolution, face modules); more producers marked immutable.
- Later: ML quantization (CoreML fp16/int8, palettized weights), pruning, distillation.
