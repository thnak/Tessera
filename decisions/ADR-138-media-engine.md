# ADR-138: Media engine: framework-owned orchestration over two levels of providers (platform media providers and fine-grained codec providers), build-time extension, open image decoders, and the pressure recovery path for optional heavy services

- Status: Accepted
- Date: 2026-12-15
- Area: media
- Issues: #1299, #1301, #1302, #1303, #1359, #1787, #1788, #1789, #1790, #1791, #1793
- Amends: ADR-050
- Evidence: Accepted (owner, 2026-12-15); steps 1, 2 and 4 of section 11 are implemented ([runtime.md](../docs/design/media-engine/runtime.md), [windows.md](../docs/design/media-engine/windows.md), [linux.md](../docs/design/media-engine/linux.md); Linux has no audio output yet), the other sections are not yet; the reused pieces are [media-engine design](../docs/design/media-engine/README.md), [image-decoders.md](../docs/design/image-decoders.md) and the media components in `src/ui/media/`.
- Related: issue #1303 (video engine per platform; this ADR is its deliverable and widens it),
  #1301 (source lists and `can_decode`), #1302 (external texture import), #1299 and #1359 (image
  sources and per-target formats), #1787, #1788, #1789, #1790, #1791 (the decisions of sections 8
  and 9), #1793 (component props, events and controls),
  [ADR-012](ADR-012-static-linking.md) (static linking; item 7 no plugin ABI in V1),
  [ADR-024](ADR-024-native-first-boundaries.md) (item 5 no dynamic plugin ABI),
  [ADR-050](ADR-050/README.md) (services; section 4 is amended by section 9.2 below),
  [ADR-082](ADR-082-add-on-packages-and-extension-api.md) (build-time add-ons),
  [ADR-092](ADR-092-structured-image-sources.md) (structured image sources),
  [ADR-102](ADR-102-compute-and-device-dataflow-services.md) (device and compute services),
  [ADR-119](ADR-119-platform-and-hardware-capabilities.md) (platform capability registry),
  [ADR-137](ADR-137-gpu-external-memory-interop.md) (vendor compute stays in developer services),
  [media-components-v1.md](../docs/specs/media-components-v1.md),
  [media-and-export.md](../docs/design/media-and-export.md),
  [heavy-memory-v1.md](../docs/specs/heavy-memory-v1.md),
  [network-images.md](../docs/design/network-images.md)
- Terms: **platform media provider** = one object that opens a source and delivers decoded,
  timestamped frames and audio blocks, doing demux and decode inside (Media Foundation
  `IMFSourceReader`, GStreamer, AVFoundation, MediaCodec, `HTMLVideoElement`). **Fine-grained
  provider** = a demuxer, decoder, encoder, muxer or subtitle decoder registered on its own.
  **Processing node** = a stage between decode and render (filter, conversion, ML). **Optional
  node** = a node playback must survive without. **Pipeline candidate** = one complete path from a
  source to the renderer that the engine can score and open.
- History: Accepted (owner, 2026-12-15). Previously proposed (owner decisions recorded 2026-12-15; owner review pending). Nothing in sections 2 to 10 is implemented; what exists today is named where it is reused.

## Context

A media engine design was proposed to the owner on 2026-12-15 (capability-driven, policy-based,
plugin-oriented, resource-aware; HTML5-style source selection, HLS/DASH, an extensible processing
graph, ML processing, a resource governor). Three things already in the repository constrain it:

1. **#1303 (owner, 2026-12-04)** chose the per-platform engines: Windows `IMFSourceReader` (not
   `IMFMediaEngine`) with Tessera owning everything above the reader; Linux GStreamer loaded with
   `dlopen`, never linked; the audio clock as master. The proposal instead treats demuxers and
   decoders as independent plugins. Both are wanted; neither replaces the other.
2. **ADR-012 item 7 and ADR-024 item 5** forbid a dynamic plugin ABI in V1. The proposal's "stable C
   ABI boundary for binary plugins" cannot be the V1 extension mechanism. ADR-082 already gives the
   V1 one: build-time add-ons with a versioned Extension API.
3. **The heavy-memory machinery** (`PressureRegistry`, `ResourceAdmission`, `PressureDetector`,
   `HeavyBudgetTracker`) already lets an optional heavy service be told to trim or pause. A review
   of the code found that nothing brings a paused service back, that `Unload` cannot be executed
   (`ServiceRunner` has no per-service stop), that an OS hint is always `Advisory`, and that GPU
   memory pressure does not reach the detector. ML enhancement in a media pipeline depends on all
   four.

Images share most of the problem (codec licensing, capability discovery, processors such as super
resolution) but none of the playback machinery (clock, session, A/V sync).

## Decision

### 1. The framework orchestrates; providers do the media work

The engine owns, and no provider may take over: the media session and its lifecycle, source
selection, capability negotiation, pipeline construction and scheduling, the media clock and A/V
sync, resource governance (sections 8 and 9), and rendering (frames reach the renderer through the
external texture import of #1302; the provider never presents). Providers own codec work, protocol
work, demux/mux, processing and inference. This is the proposal's split and the #1303 split ("Tessera
owns the pipeline above the reader") stated once.

### 2. Two levels of providers in one capability registry (owner decision 1)

- **Platform media providers** are the default path. Each is a coarse provider: it opens a source
  and yields decoded frames and audio blocks. V1 set: Windows `IMFSourceReader` (DXVA, NV12 in
  shared D3D11 textures, as #1303 decides), Linux GStreamer through `dlopen` (#1303), and the web
  target's `HTMLVideoElement` imported as a WebGPU external texture (media-components-v1 decision 5).
  macOS, iOS and Android keep the direction of `media-and-export.md` section 4 and are detailed when
  those platforms land.
- **Fine-grained providers** (demuxer, decoder, encoder, muxer, subtitle decoder) register into the
  same registry. A pipeline candidate may be a platform provider alone, or an assembled chain
  (demuxer + decoder), or a mix where the platform provider is used as a decoder behind a Tessera or
  add-on demuxer (needed for streaming, section 5).
- **Capability states** are three, as the proposal says: installed (registered in this build),
  available (the platform and hardware answer yes), usable now (resources admit it, section 9).
  `MediaService::can_decode` (#1301) answers from the registry, aggregating every provider that
  could take the source; its `no`/`maybe`/`probably` values are unchanged.
- The media registry is a sibling of the ADR-119 platform capability registry and reads from it
  (hardware decode support is a platform fact); it does not extend it.
- **Codec licensing:** the framework bundles no codec that carries licence or patent obligations.
  The guaranteed set of media-components-v1 decision 1 comes from the platform decoders. An add-on
  may bundle and statically link a software codec; that choice and its obligations are the app
  developer's (provider metadata carries the licence, informational only).

### 3. Extension is build time in V1 (owner decision 2)

Codecs, demuxers, processors and ML nodes from app developers are **ADR-082 add-ons** (tiers 1 and
2): compiled into the app, registered at startup through the versioned Extension API, statically
linked. There is no runtime plugin ABI in V1 (ADR-012 item 7, ADR-024 item 5); the proposal's C ABI
and plugin unload lifecycle are deferred to the ADR-082 tier-3 spike and its own ADR.

The one runtime-loaded case is the #1303 rule, stated generally here: **an optional service may load
a user-installed system library with `dlopen`/`LoadLibrary`** when (a) the library is never shipped
by the app, (b) its absence turns the capability into `no` with one diagnostic, never a crash or a
retry loop, and (c) `dependencies.md` lists it as optional runtime-loaded with the packages the
app's packaging must declare. GStreamer is the first instance. This is the ADR-012 exception for
optional system libraries; it is not a plugin ABI.

### 4. Source selection follows #1301; ranking policies are opt-in

The #1301 rule stays the default: sources are tried in document order, a source known to be
unplayable (`can_decode == no`) is skipped without an open, and an open failure falls back to the
next; `onError` fires once after all fail. This is the default `FirstSupported` policy and matches
HTML.

The proposal's other policies are opt-in per player: `BestQuality`, `Compatibility`,
`LowestResource`, `Custom`. They rank the playable candidates instead of taking the first. Any
policy also skips a candidate that is playable but not **usable** under current resources (a 4K
software-decoded source on a device that cannot hold real time), with a diagnostic naming the
reason. Source attributes declared by the app are hints; the opened stream is the truth.

### 5. Streaming: HLS and DASH with ABR in V1 (owner decision 3)

This supersedes media-components-v1 decision 2 (no adaptive streaming in the first release).

- A **Tessera streaming engine** owns manifest parsing (HLS playlists, DASH MPD), representation
  management, segment scheduling and download over `NetClient` (TLS, redirect and size rules stay
  networking-v1's; the platform's own HTTP stack is not used, as #1303 decides for progressive
  sources), a bounded segment cache, live-window and discontinuity handling, and retry/recovery.
- Segments feed the selected demux/decode path: a fine-grained fMP4/TS demuxer plus the platform
  decoder, or the platform provider over a byte stream where it accepts one.
- **ABR** considers throughput, buffer level and segment latency, and also decoder and render
  performance and resource state: a representation the pipeline cannot hold in real time is not
  chosen because the network could carry it.
- Source selection (section 4) picks the resource; ABR picks a representation inside it. They stay
  separate mechanisms.
- Content protection (EME-style key systems) is not decided here; the key-provider seam is named
  in the streaming engine and left empty in V1.

### 6. Clock and sync are #1303's

The audio clock is the master; the video frame is chosen at each pacer tick by the
latency-corrected audio position, late frames dropped, early ones held; a source without audio uses
the pacer clock; a paused or hidden player stops clock and decode and the app idles at zero
presents. Every processing node preserves timestamps or transforms them explicitly; a temporal node
declares its added latency, which the scheduler compensates.

### 7. Processing graph in V1; ML is a processing node, lowest V1 priority (owner decision 3)

- The graph between decode and render is extensible at the proposal's four levels (register a node,
  order nodes, replace a default node, build a custom graph). The framework keeps the session,
  clock, rendering, resource governance and scheduling contracts at every level.
- **Node contract:** asynchronous, N input frames to M output frames, declared input/output formats
  and memory kinds (CPU buffer, GPU texture, external handle), declared latency and timestamp
  behaviour, flush and cancellation, and `optional` or `required`. The one-in-one-out synchronous
  `process()` of the proposal is not the contract; it is a helper for simple nodes.
- **Optional nodes are bypassable at a frame boundary** (pass-through) without interrupting the
  session. A temporal optional node (frame interpolation) is flushed on bypass, and the scheduler
  re-bases presentation onto source timestamps. This is how a paused node (section 9) leaves the
  picture.
- Format conversion and CPU/GPU transfers are inserted only where adjacent nodes disagree; zero
  copy is preferred; colour conversion and tone mapping are explicit nodes.
- **ML nodes** are processing nodes backed by a developer service (ADR-102, ADR-137): the framework
  defines the node contract and the resource declaration, and never names, includes or links an ML
  runtime (ONNX Runtime, TensorRT, DirectML, Core ML, NNAPI). ML nodes are always optional; basic
  playback never depends on them. **They are the lowest V1 priority**: last in section 11's order,
  and they may slip from V1 without blocking anything else in this ADR.

### 8. Images share registry and processors, not the engine (decisions of #1791)

1. **Open decoder registry.** An `IImageDecoder` add-on contract replaces the closed
   `rendering::image::ImageFormat` enum. Decoders claim inputs by signature (never `Content-Type`,
   the current rule). stb_image stays the built-in PNG/JPEG/WebP provider.
2. **Framework-enforced limits.** The framework calls `probe()` first and applies `ImageLimits`
   to the declared dimensions, then again to the decoded raster. A provider is never trusted to
   enforce them.
3. **Animated images** (GIF, APNG, animated WebP, AVIF sequences where a provider exists) decode to a
   frame sequence and play through a frame scheduler shared with media, deterministic under
   `ManualClock`. No media session is created for them.
4. **Shared frame processors.** One processor contract (section 7) serves a still image and a video
   frame; a temporal node declares that it needs a sequence and is rejected for a still.
5. **Pixel-changing metadata:** EXIF orientation, ICC profile, HDR gain map (Ultra HDR JPEG), applied
   as explicit stages.
6. **Licensing:** no AVIF/HEIC/JXL decoder is bundled by the framework. They come from platform
   decoders (WIC, ImageIO, Android `ImageDecoder`) or add-ons; bundling or statically linking such an
   add-on is the app developer's decision.
7. The runtime registry is what the per-target table of #1359 reports at build time.

### 9. Resource governance and the recovery path (decisions of #1787 to #1790)

The engine uses the heavy-memory machinery as it is; media components declare
`MemoryDeclaration`s and register `PressureSink`s. Typical declarations: decoder reference frames
and the minimal frame queue are **essential**; prefetch, segment cache and extra queue depth are
**reclaimable** (P2); an ML node's model, session and arena are **reclaimable** at **P3**, or P4
with `restartable`; inference scratch is **transient**. The proposal's backpressure ladder (reduce
prefetch, reduce queues, disable optional ML, reduce processing resolution, reduce concurrent
decoders) is that matrix applied in order; reference frames are never reclaimed.

**9.1 Recovery (#1787).** `PressureSink` gains an optional `resume(ReclaimRung previous)` callback.
The registry calls it when the detector's committed level steps down past the level that paused the
sink, one sink per tick, in reverse relieve order. **Resume requires re-admission**: the sink asks
`ResourceAdmission` again before reloading; a refusal leaves it paused (counted, one diagnostic)
and it is offered again after the next quiet interval, with a growing backoff after a failed resume
or a re-pause soon after one. An empty `resume` keeps today's app-explicit behaviour
(`CapturePressureHost::resume()`).

**9.2 Per-service stop and restart (#1788); amends ADR-050 section 4.** `ServiceRunner` gains
`stop_service(ServiceId)` and `restart_service(ServiceId)` for services with `required == false`
and `restartable == true` only. **The app restarts**; nothing restarts automatically. A service may
declare P4 only if **no other service depends on it**; P4 with a dependent is a `prepare()` error.
Restart re-runs admission; a refusal is that service's `Failed` start, not an app failure. The
`Unload` rung reaches `stop_service` through the composition root; the registry still stops
nothing itself.

**9.3 OS hint level (#1789).** `hal::OsEventType::MemoryPressure` carries a level, mapped per
platform (Android `onTrimMemory`, Linux PSI, Windows low-memory notification, Apple dispatch memory
pressure); a source that cannot tell reports `Advisory`. The detector maps the level directly, so
an OS-reported severe shortage can pause a P3 node.

**9.4 GPU memory signal (#1790).** Thresholds key on the services' **declared** GPU budgets plus
RHI `DeviceMemoryStats`. Driver budgets (`QueryVideoMemoryInfo`, `VK_EXT_memory_budget`) only lower
the effective ceiling when they shrink below it; they never escalate on their own. An RHI
allocation failure after evict-and-retry-once reaches `note_allocation_failure()` through a layer-0
failure value the host forwards; rendering still does not name appfw.

**9.5 Vendor runtimes release themselves.** The framework never frees vendor memory
(heavy-memory-v1 section 4.2). A sink's `PauseAndRelease` for an inference runtime stops accepting
frames (its node is bypassed), waits for in-flight GPU work to complete (completion is the release,
section 3 of that spec), destroys the session or execution context, and reports `vendor_bytes` and
`gpu_bytes` back down. The runtime-specific traps (for example an ONNX Runtime CUDA arena that keeps
VRAM unless shrinkage is configured or the session is destroyed) go into the heavy-services guide.

### 10. Security limits

Input, manifest, segment, decompression and allocation limits are framework-enforced at every
provider boundary, like `ImageLimits`; URL, scheme, host and redirect policy is networking-v1's;
every queue is bounded in bytes, items and latency; provider failures are error values at the
boundary and never crash the app (ADR-025). Process isolation for untrusted providers is out of V1,
because V1 has no runtime-loaded providers (section 3).

### 11. Implementation order

1. Registry and capability states; fake platform provider and fake decoders (deterministic under
   `ManualClock`); `can_decode` from the registry (#1301).
2. Progressive playback: Windows `IMFSourceReader` provider over #1302, audio master clock (#1303).
3. Source selection policies and resource-usable filtering (section 4).
4. Linux GStreamer provider through `dlopen` (#1303).
5. Resource path: #1787, #1788, #1789, #1790.
6. Processing graph and optional-node bypass (section 7).
7. Image registry, limits, metadata, animated sequences (#1791).
8. Streaming engine: HLS, then DASH, then ABR with pipeline-performance input (section 5).
9. ML nodes (lowest priority; may slip from V1).

## Consequences

- Positive: one engine serves platform decoders and developer codecs; apps get the guaranteed set
  with no bundled codec; add-ons extend media and images through one registry; an ML node can be
  paused and resumed without stopping playback; OS and GPU pressure finally reach the services
  that can act on them.
- Negative: V1 scope grows. `Video`/`AudioPlayer` move from post-V1 into V1 (media-components-v1's
  status line changes), and HLS/DASH come with them. The streaming engine is Tessera-owned code
  with a large test surface (manifests, live windows, discontinuities). Build-time-only extension
  means a codec cannot be added without rebuilding the app.
- Risk: the fine-grained and platform paths overlap. Scoring must be deterministic and explained by
  diagnostics, or apps will see different paths on similar machines without knowing why.

## Alternatives considered

- **`IMFMediaEngine` on Windows**: lost in #1303. It owns clock, rendering and network, which this
  ADR keeps in the framework.
- **FFmpeg with VA-API on Linux, statically linked**: LGPL/GPL components and patent exposure in the
  app binary (ADR-012 item 3); an add-on may still do it at the developer's choice.
- **Fine-grained providers only**: splits Media Foundation and GStreamer into separate demux and
  decode adapters. It fights their designs, loses their tuned pipelines and costs the most work for
  the guaranteed set.
- **Platform providers only in V1**: the smallest V1, but no developer codecs, no streaming
  through a Tessera demuxer, and no processing graph. Rejected by owner decision 3.
- **Runtime C-ABI plugins in V1**: contradicts ADR-012 item 7 and ADR-024 item 5; kept as the
  ADR-082 tier-3 spike.
- **Platform HLS (where the OS has one)**: not available through `IMFSourceReader` or GStreamer
  uniformly, and it hides ABR from the resource governor.
- **System clock as master**: lost in #1303; audio glitches are more visible than dropped frames.
- **Automatic restart after `Unload`, and P4 with dependents**: rejected (section 9.2); an
  automatic reload under recovering pressure is the flap the backoff exists to avoid, and a
  dependency hole at runtime has no safe meaning.

## Follow-up

- `media-components-v1.md` is updated with this ADR (#1793): `sources`, `preload` semantics,
  streaming controls (live, quality, audio renditions, rate), new events and the HTML attribute
  mapping; decision 2 superseded by section 5. Still to update: `media-and-export.md` sections 4
  and 6.1, and `component-library.md` section 9 (Linux question closed by section 3's rule).
- Update `heavy-memory-v1.md` sections 7 and 10 as #1787 to #1790 land; ADR-050 section 4 points
  to section 9.2.
- `dependencies.md`: GStreamer as an optional runtime-loaded library with its plugin set.
- New issues: media capability registry (11.1), source-selection policies (11.3), processing graph
  and bypass (11.6), streaming engine HLS/DASH/ABR (11.8), ML processing nodes (11.9). #1303 is
  closed by this ADR once Accepted.
- Owner items left open: content protection (section 5); default ranking weights for the opt-in
  policies (section 4).
