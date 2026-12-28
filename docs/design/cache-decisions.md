# Cache decisions: shaped run and pipeline

Status: both measured, neither built. Issue #706, [memory-model-v1](../specs/memory-model-v1.md)
sections 5 and 10.

## Why this document exists

The memory-model audit listed six bounded caches and found two missing:

| Cache | In code? |
|---|---|
| Glyph atlas (LRU) | yes, with eviction counter |
| Layout measure (`TextMeasureCache`, capacity 1024) | yes |
| Image/texture (`ImageTextureCache`, `max_bytes`) | yes |
| Path (`PathTextureCache`) | yes |
| Shaped run (font/size/features/script/text) | **not found** |
| Pipeline (refcount + LRU) | **not found** |

The issue's first work item is explicit: *"Measure whether they matter before building... Build only
the cache whose number is large."* This is that measurement and the decision it supports. A cache
built because a table said "not found" is a cache nobody justified.

## Shaped run: not needed, measured

**The finding that decides it: shaping is not reachable outside the measure cache.**
`FontTextMeasurer::measure` is the only caller of `HarfBuzzShaper::shape` in the tree
(`src/ui/text/font_text_measurer.cpp:21`, through the `shaped_advance` callback), and
`TextMeasureCache` wraps `measure`. So every shaping call is already behind a cache keyed on
(text, style, constraints).

`tests/benchmarks/memory/cache_probe.cpp` measures a scrolling list — 200 rows, a 20-row window
moving one row per frame, 60 frames — which is the worst case for a cache: every frame introduces
one new row and retires one.

```
measure_calls_total=79
measure_calls_per_frame=1
measure_cache_hits=1121
measure_cache_misses=79
measure_cache_entries=79
measure_cache_evictions=0
measure_micros_total=142
measure_micros_per_frame=2
shaping_calls_per_frame=1
```

**1 shaping call per frame, 2 µs per frame.** A shaped-run cache would sit between the measure cache
and the shaper, so it could only remove calls that the measure cache already collapses to one per
distinct key. The ceiling on its benefit is that one call: at most 2 µs per frame, and only for keys
that repeat across frames — which the measure cache already handles.

**Decision: not built.** The number is not large. Building it would add a second cache with its own
key, bound, eviction and invalidation rules to save at most 2 µs per frame, and the two caches would
have to be invalidated together or they would disagree about a font change.

The measurement is reproducible: `cache_probe --frames 60 --items 200`.

## Pipeline: not needed, measured

**The finding: pipelines are created once, at device setup, never on the frame path.**
`WindowDevice::ensure_presentation` (`src/app/window_device.cpp:169`) is the only creator of the
frame pipelines, and it runs when the presentation is (re)established — at startup, on a format
change, and on device recovery. `Batched2DRenderer` *receives* its pipelines
(`Batched2DRenderer(rhi::Device&, rhi::Pipeline&, ...)`, `set_texture_array_pipeline`,
`set_lcd_pipeline`); it never creates one.

So the steady-state pipeline creation count is **zero**, and a refcount + LRU pipeline cache would
have nothing to cache. The count is not small; it is zero.

**Decision: not built.** A cache for a resource created once per device generation is a cache that
never hits. The real pipeline cost is startup latency, which is a different problem with a different
fix (pre-warm, or a `VkPipelineCache` blob), and neither is what section 5's table asks for.

## Startup caches: pipeline cache blob and pre-warm (ADR-145)

The owner decision of 2026-12-16 ([ADR-145](../../decisions/ADR-145-startup-caches-across-launches.md))
closes the startup half of the gap above without building the refcount/LRU pipeline cache:

- **Not built, still:** the steady-state pipeline cache (refcount + LRU) stays out because its hit
  count is zero.
- **Built on the startup path:** an opaque driver pipeline cache blob (`VkPipelineCache`,
  `ID3D12PipelineLibrary`) persisted between launches, keyed by device and driver UUID/version plus
  the app and framework versions. A mismatched or corrupt blob is dropped and a fresh cache is used.
  The RHI exposes device identity and load/serialize of the blob; the null backend records it for
  tests.
- **Pre-warm:** the pipelines the first frame needs are created synchronously; the rest compile on
  a worker after the first frame and are written to the blob (landed, issue #1860; see below).

**Wired into the app (issue #1860).** `WindowDevice` creates a `CacheStore` in the platform cache
directory (`pipelines` kind, 16 MiB / 4 entries / 8 MiB blob, inside a 32 MiB store) and starts
`appfw::PipelineCacheHost::start_load()` when the device is created. The read (and the restart
`scan`) run on a dedicated background `WorkerIoExecutor`, never inline: a read that is slow or never
completes cannot delay the first frame, and the frame path has no wait API to call. On completion
the host applies the blob through the device; `load_hit`/`load_miss`/`load_corrupt`/
`load_rejected`/`load_failed` are counters, so every cold-path branch is observable. Teardown
serializes the blob, posts the write on the same lane and lets the executor's bounded shutdown (at
most 0.5 s here) land it (ADR-147); `Device::wait_idle()` is never called, and a pre-warm build still inside
`create_pipeline` at teardown skips that launch's write instead of serializing a driver cache
concurrently. If that deadline passes at exit, the service and the device are given up rather than
freed under the worker. A device replaced while the app runs is never waited for: the old device and
its service are parked (`RetiredDevices`, `src/app/device_retirement.hpp`) and freed from the loop
once the worker is idle. The service keys the default window path on the device/driver identity, the app id
(the window title) and the framework/RHI version; an app with its own release version wires
`appfw::PipelineCacheHost` directly with a full `PipelineCacheContext`.

**Pre-warm scheduler (issue #1860).** `appfw::PipelinePrewarm` queues builds before the first frame
and starts them only after a frame has presented. One build runs at a time on the background lane,
so pipeline creation never contends with the UI thread (or a driver pipeline cache). Results are
collected on the UI thread, by the build's own completion or between frames, so a static scene
installs all of them without another present; `collect()` allocates nothing when nothing is ready, a throwing build is counted `failed`
and the queue continues, and `pending()`/`busy()` expose the outstanding work. The window device
pre-warms the **view-transition composite** and the **shared-element group** pipeline, which no first
frame can need. A transition started before they are installed degrades instead of waiting: a circle
to a cross-fade, shared elements to fading with the root. The optional glass set
(`mask`/`mask-out`/`mask-xor`/`blend`) is built on the first frame that needs each one (issue
#1272), synchronously, so a first frame with `mask-image` or `mix-blend-mode` draws the same pixels
as before. An app that never uses them holds none. The cost is that a mask or blend which first
appears later delays that one frame by the build (8 to 11 ms per pipeline on lavapipe). The LCD text
pipeline is likewise built only when a window's text policy picks LCD.

Remaining: the cold-versus-second-launch measurement on Windows D3D12/Vulkan, the decode-time
numbers, and the build-time GPU textures. The Linux lavapipe numbers are below.

## Build-time glyph page (ADR-145 decision 1, issue #1860)

`tessera_prebake_glyphs(app FONTS ... SIZES ... TEXT_FILE ...)` rasterizes the text the first screen
draws, for the app's font stack, and links the page into the binary; the app passes
`<ns>::glyph_page()` as `WindowOptions::glyph_page`. The character set is declared, never guessed:
it is the text file. The tool takes each scale step's hinting and glyph origins from
`resolve_aa_policy`, the policy a window applies, and bakes grayscale and LCD coverage
(`GRAYSCALE_ONLY` drops LCD, about three quarters of the bytes). `TextRenderer` seeds an atlas
before its first draw. A page for another FreeType, font file, hinting or scale step contributes
nothing ([`glyph_page.hpp`](../../include/tessera/ui/text/glyph_page.hpp)); a cross-compile links
an empty page.

## Startup measurement, Linux lavapipe

`tessera_startup_probe` ([`tools/perf`](../../tools/perf/startup_probe.cpp)), 15 lines of text at
14/16/24 px, scale 1.0, Xvfb, clang `ci-clang` preset, 28 threads with other builds running
(load about 20), Mesa's shader cache warm and held apart from the app's, medians of 25 (minimum in
parentheses), 2026-12-23:

| Launch | Glyph page | Construct ms | To first present ms |
|---|---|---|---|
| cold | no | 267.0 (171.8) | 34.4 (23.9) |
| cold | yes | 267.3 (173.2) | 33.4 (22.5) |
| second | no | 268.0 (206.5) | 34.5 (30.4) |
| second | yes | 267.2 (171.9) | 33.1 (23.1) |

- The first frame rasterizes 254 glyph bitmaps without the page and none with it (atlas
  `misses`), worth about 1 ms here. The page is 584 KB for these three sizes at one scale.
- The pipeline cache shows no difference, and lavapipe cannot show one: its blob is 124 bytes.
  Also, the read is applied when the loop drains its completion, which is after
  `ensure_presentation` has created the first-frame pipelines, so today the blob can only serve
  later pipeline creation. Whether to apply an already finished read just before those pipelines
  needs a measurement on a driver with a real blob.

The related runtime disk caches (decoded images, encoded URL images) use one shared `CacheStore`
with per-kind budgets, deterministic LRU and no encryption; see ADR-145.

## Decoded-image disk tier (ADR-145 decision 2, issue #1860)

The second tier behind `ImageDecodeCache` is built as an **opt-in adapter**, not a default path
change: a host constructs `rendering::image::ImageDecodeDiskTier` over its `CacheStore` and moves it
into the image host (`ImageStack::set_disk_tier`), so an app that does not opt in links and runs
none of it and the rendered goldens are unchanged. The implementation is in
[`image_decode_disk_tier.hpp`](../../include/tessera/rendering/image/image_decode_disk_tier.hpp)
(`tessera_image_disk_tier`), with the envelope in `image_decode_disk_entry.cpp` and the tests in
`image_decode_disk_tier_tests.cpp`.

- **Kind and budget.** The entries live in the `decoded-images` kind of the shared `CacheStore`, with
  its own `CacheKindConfig` (`decoded_image_kind_config`: 64 MiB / 256 entries / 32 MiB entry by
  default) and the store's deterministic LRU. A unit larger than the kind's entry bound is not
  persisted.
- **Key.** Content hash of the encoded bytes, the (already bucketed) decode target, every
  `ImageLimits` field and the entry format version. A changed asset, target bucket, limits or a
  framework version bump is therefore a miss that falls back to the cold decode; disk cache formats
  carry no migration.
- **Envelope.** The RGBA8 raster plus width/height, source size, format, stride, target, content
  hash and a checksum. It is validated against the caller's hash/target/limits before use; a
  corrupt or mismatched entry is removed and the cold decode runs, never an error.
- **Async and opportunistic.** `acquire()`/`prefetch()` post a read and decode cold without
  waiting; the completion inserts through `ImageDecodeCache::store_loaded()` exactly as a decode
  would. Startup never waits. A write is both serialized and stored on the store's background
  lane: the tier takes the shared decode, so the raster copy never happens on the UI thread.
- **Privacy.** `no-store` and app-sensitive images are refused through `DecodeDiskPolicy`, and the
  store enforces the same rule independently; a refusal is a counter, not a write.
- **Observability.** `ImageDecodeDiskTier::Stats` exposes loads/hits/misses/drops, writes/write
  failures, privacy refusals and in-flight reads; a second launch with non-zero hits and zero
  `ImageDecodeCache` decodes is the measurable "decodes less" claim.
- **Enabled only where it wins.** Per ADR-145, the tier stays off on configurations where reading a
  large raw raster is slower than decoding the source (the #1859 measurement); a GPU-compressed or
  fast-to-upload entry form is the follow-up if a measurement asks for it.

## What this leaves

The spec's section 5 table lists the shaped-run and pipeline caches as if they exist. They do not,
and this document is the record of why. The table is not edited to remove them: the spec describes
the target design, and the honest statement is "measured, not needed at the current numbers" rather
than "deleted from the design". If a future change makes shaping reachable outside the measure cache
(a shaped-run reuse across a font-size animation, say), the measurement is the thing to re-run.

## The long-run bound test

Section 10 asks for "long-run scroll/animation: bounded memory, no cache growth". That is
`tests/unit/cache_growth_tests.cpp`: it drives a scrolling list and an animation for many frames and
asserts the measure cache's entry count stays at or below its capacity and that its byte footprint
does not grow monotonically. It is a bound, not a benchmark: it fails on unbounded growth, not on a
slow frame.
