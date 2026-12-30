# Frame handles and sources: how pixels reach TSX without bytes

Status: **partly implemented** (#1837), part of the [compute and device dataflow](compute-dataflow.md) design and
[ADR-102](../../decisions/ADR-102-compute-and-device-dataflow-services.md) (Accepted). The C++ handle types, the source, the
store and the CPU upload path exist (section 2). `ImageData`, GPU-backed handles, the `<Image>` extension and the
`<video source>` id below do not exist yet.

## 1. The browser analogues

The web gives pixels to a page through opaque objects: a `Blob` plus `URL.createObjectURL`, an `ImageBitmap`, a
`VideoFrame`, a `MediaStream` attached to a `<video>`. In every case script holds a **handle** and the browser
holds the bytes. Tessera adopts the same split with the same guarantee: **TSX holds only scalar handles and ids
(int, string), never bytes.**

| Web | Tessera (proposed C++ type) | Meaning |
|---|---|---|
| `ImageData`, decoded bitmap | `ImageData`: pixels (owned or leased), width, height, stride, format, color space | CPU pixels, move-only, bounded size, immutable once published |
| `ImageBitmap`, GPU-backed `VideoFrame` | `ImageHandle`: refcounted handle to **either** an `ImageData` **or** a GPU texture / imported external image, plus `FrameMeta` (timestamp, rotation) | what a service publishes; cheap to copy (a reference); the last release returns the buffer to its pool |
| `Blob`, `URL.createObjectURL` | `ImageStore` (service): `put(ImageHandle) -> ImageId`, `release(ImageId)`; ids are small ints plus a generation | a TSX-visible name for a handle. TSX passes the id as a prop; the id is never a path or a copy |
| `MediaStream`, track | `FrameSource`: a service-owned producer of `ImageHandle` with `subscribe(sink)`, `pause()`, `resume()`, device state | one producer, many sinks (surface, `<video>`, recorder, analysis stage); drop policy per sink (compute-dataflow.md section 4.3) |
| `<canvas>` drawing | the developer class drawing into a `NativeSurface` through `SurfaceRenderer` | TSX cannot draw ([compute-dataflow.md](compute-dataflow.md) section 7.2) |

Three ways for a frame to reach the screen, fastest first:

1. **Fast path, service to NativeSurface.** The `FrameSource` has the surface's sink subscribed (compute-dataflow.md section 5.1): per new
   frame one coalesced `request_redraw()`, the imported texture sampled directly, idle when nothing arrives. No TSX
   work per frame. This is the path for live video and anything at display rate.
2. **Convenience path, `<Image>` with a service handle.** `Image` takes asset names today and a URL when #1300 lands
   (`include/tessera/ui/paint/image_source.hpp`; load outcome in `image_load.hpp`). Proposal: one more source kind,
   an **image id from an `ImageStore`**, so a service can show a thumbnail, a still capture or a decoded result
   without a surface. Calls are not allowed in render (compute-dataflow.md section 7.2), so the id reaches the prop through an
   **observable field**: the service publishes a record with a string field of the form `tessera-image:<id>.<gen>`
   (like a URL scheme) and `Image src` recognises that scheme:
   ~~~tsx
   const shot = useObservable(cam.lastStill);          // record { src: string }, e.g. "tessera-image:41.3"
   {shot.src != "" ? <Image src={shot.src} /> : null}
   ~~~
   The paint sink resolves it in C++ (lookup, upload through the partial-texel and buffer-to-texture paths of RHI 1.9
   and [ADR-072](../../decisions/ADR-072-rhi-copy-buffer-to-texture.md), draw); a compressed still (JPEG, PNG) is decoded in C++ on a worker, as asset images are
   today. Responsive sources and load outcome apply unchanged: a handle is one more candidate kind. A new
   id or generation is a new image and dirties only that node's paint. Limit: for stills and low-rate updates (a few
   per second); a continuous stream through `Image` would re-resolve and re-upload per frame in the paint pass,
   which path 1 avoids. A rate diagnostic above a configured rate is proposed.
3. **`<video>` from a FrameSource.** `video` and `audio` lower onto the media components (ADR-138,
   [html-aliases.md](../specs/jsx-intrinsics-v1/html-aliases.md) section 3.9); `canvas` is rejected for V1 (a
   `CustomElement`) and `track` is after V1 (#1908). Proposal, not decided by ADR-138: an object-valued `srcObject` is not expressible, so the prop is a **source id** string
   (`<video source="camera0">`) registered by a service in a `FrameSourceRegistry`. The element is path 1 plus
   transport controls and layout; the same source may also feed a recorder or a second view. `MediaStream`
   composition (tracks, constraints) is not reproduced: a service builds the pipeline it wants and exposes one source.

**Lifetime.** A buffer lives while any holder exists: the pool, a ring, a sink, or the `ImageStore` entry.
`release(id)` and the unmount of the last user drop the store reference; a stale id (generation mismatch) resolves to
"no image" and reports through the load-outcome observer, never to freed memory. The store is bounded (entries and
total bytes, oldest unreferenced evicted first, counted). Ids are not secrets and are never saved by state restoration.

**Why not bytes in TSX.** A byte array in an expression would be a blob in the IR, a copy per binding and a
serialization across the ADR-024 boundary; the IR has no blob type and gets none.

## 2. What exists

In [`include/tessera/frames/`](../../include/tessera/frames/image.hpp); the CPU path is one copy into staging, or none
before it when the producer's own buffer is borrowed.

| Type | Behaviour |
|---|---|
| `ImagePool`, `ImageWriter`, `ImageHandle` | fixed slots, atomic reference counts, no allocation per frame; `borrow` wraps producer memory |
| `FrameSource`, `FrameMailbox` | up to 8 sinks, each latest-wins (default) or keep-oldest, drops counted, one wake per waiting frame |
| `ImageStore` | bounded by entries and bytes, evicts the oldest unheld entry; `tessera-image:<id>.<gen>` names (owner answer, #1839) |
| `StreamingUploader` | ring of reused staging buffers (2 by default, one frame each), asynchronous submit, `is_complete()` polling, optional worker for the row copy |
| `FrameConverter` | GPU conversion and debayer of the formats with no byte-for-byte texture ([frame-conversion.md](gpu/frame-conversion.md)) |
| `TextureSink` | the surface sink: source to texture, with drop, queue depth, byte and source-to-present latency counters |

Limits: a frame must fit one texture (tiles: #1835). Copies run on the graphics queue, because the RHI has no transfer queue. Importing host
memory into the API and GPU-backed handles (#1302) are not built. Nothing in the app layer drives a sink yet.

## 3. Open points

The slice S9b of [compute-dataflow.md](compute-dataflow.md) section 11 owns the TSX side.
