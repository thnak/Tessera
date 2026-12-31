# ADR-154: `<Lottie>` plays through ThorVG's Lottie loader, linked only where it is used

- Status: Proposed
- Date: 2026-12-29
- Area: components
- Issues: #1323
- Evidence: [the window test](../tests/gpu/app_window_lottie_tests.cpp), `lottie` and `codegen_lottie_tsx_runtime`; sizes below measured on Linux x86-64 (GCC, `-O3`).
- Related: [ADR-057](ADR-057-vector-paths-thorvg-default-and-exit.md) (ThorVG), [ADR-019](ADR-019-power-aware-runtime.md) (render on demand), [ADR-024](ADR-024-native-first-boundaries.md) (no script engine); spec [Lottie](../docs/specs/components/Lottie.md).

## Context

The component library lists Lottie (stage 5) and nothing existed. ThorVG v1.1.3 is already a pinned
MIT dependency whose tree carries a Lottie loader that `cmake/ThorVG.cmake` did not compile.

## Decision

1. The decoder is ThorVG's Lottie loader, with the RapidJSON it vendors (MIT). Lottie Expressions
   stay off, so JerryScript is not compiled and a document runs no script.
2. It is its own archive, `tessera_thorvg_lottie`. ThorVG's loader registry names every loader it
   was built with, which would put the Lottie loader in every ThorVG application, so the wrapper
   replaces that one case with a factory pointer that only the Lottie archive sets. An application
   without a `<Lottie>` carries the 8-byte pointer and no loader, decoder or binding.
3. The wrapper also removes the loader's route to the filesystem: an image asset naming an external
   path stays empty.
4. The decoder seam refuses, before ThorVG sees them, documents over the byte, nesting, frame or size
   caps and documents whose precompositions or layer parents form a cycle: ThorVG recurses through
   them without a check and overflows the stack.
5. `<Lottie>` is a compiler intrinsic with a `LottieBinding` behind the behavior seam, as `Video`
   is. The window lends a paint slot, the device and the embedded assets through
   `behavior::ContentHost`, so an application writes no C++ for it.
6. Documents are `*.lottie.json` files under `assets.images`, embedded like images.
7. Frames are rasterized on the CPU at the box's device size into one texture per element.
8. Decoding and rasterization run on the window group's one content thread, never on the UI thread.
   The binding has at most one task in flight; a frame that falls due while one runs replaces the one
   waiting, so a slow document drops frames. A dropped element cancels its task, which owns all the
   data it touches; the thread is joined with the window group.
9. ThorVG's engine is started once and left up for the process. Its last `term` frees every thread's
   raster pool but clears only the calling thread's pointer, so a later raster on the worker would
   read freed memory. A canvas draws with the pool of the thread that made it, hence one thread.

## Cost per frame

Measured on 101 documents of the thorvg.example set (3 more are refused), Linux x86-64, GCC `-O3`,
one core of a loaded 28-core machine, 60 frames each, times in milliseconds (median, 90th
percentile and maximum over documents of each document's median frame):

| Raster side | Median | p90 | Max |
|---|---|---|---|
| 128 | 0.33 | 1.2 | 3.9 |
| 512 | 1.8 | 5.8 | 18 |
| 1024 | 5.6 | 18 | 54 |

Decoding took 1.7 ms (median), 7.4 ms (p90) and 44 ms (max). At 1024 pixels 21 documents have a
95th-percentile frame over the 16.7 ms of a 60 Hz frame, before the application draws anything, so
the work moved off the UI thread (decision 8).

Size: the Lottie archive holds about 300 KB of code and data; an application that plays a
Lottie links about 310 KB of Lottie and RapidJSON symbols; one that does not links 8 bytes.

## Consequences

- Positive: no new pin, the same ThorVG upgrade path, pay-for-use by static linking.
- Negative: two source patches to the pinned ThorVG tree, checked at configure time, to re-check on
  every upgrade. A build with `TESSERA_ENABLE_THORVG=OFF` reports `unsupported` through `onError`.
- Positive: a heavy document costs the UI thread a copy of its bytes once and a texture upload per
  drawn frame.
- Negative: a frame is on screen one worker turn after it is due, and the first paint of an element
  is empty until its document is decoded and rasterized. One thread serves every Lottie of a window
  group, so heavy ones share it.
- Not done: a shared frame cache, embedded raster images and text in a document, dotLottie.

## Alternatives

- A separate C++ Lottie library: a second vector rasterizer, a new pin and new size evidence.
- lottie-web: a JavaScript runtime, excluded by ADR-024.
- Enabling the loader inside `tessera_thorvg`: every application with an icon would link it.
- A package add-on with a custom element: the element contract needs a shader and pipeline, which a
  CPU-rasterized picture does not have.
