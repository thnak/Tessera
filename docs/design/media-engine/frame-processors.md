# Media Engine — shared frame-processor contract

Part of [`README.md`](README.md). Status: design note for issue #1791 slice 5; no runtime code in
this slice and no ML runtime in-tree.

## 1. One contract for still images and video frames

ADR-138 section 8.4 requires one frame-processor contract usable for a still image and for a video
frame. ADR-138 section 7 fixes its properties; this note records the shape both paths share so the
image stages and the media graph do not diverge.

```cpp
struct FrameFormat {
    PixelFormat format;          // RGBA8 straight alpha baseline; HDR formats declared explicitly
    MemoryKind memory;           // cpu_buffer | gpu_texture | external_handle
    std::uint32_t width;
    std::uint32_t height;
    std::uint32_t stride_bytes;  // 0 for tightly packed / GPU
};

struct ProcessingNodeCapabilities {
    std::span<const FrameFormat> input_formats;
    std::span<const FrameFormat> output_formats;
    std::uint32_t min_input_frames;       // 1 for spatial/still nodes
    std::uint32_t min_output_frames;      // 1 for spatial/still nodes
    bool temporal;                        // needs a frame sequence (interpolation, denoise history)
    bool optional;                        // bypassable at a frame boundary
    std::uint32_t added_latency_frames;   // scheduler compensation for temporal nodes
    bool preserves_timestamps;            // false means timestamps are transformed explicitly
};

class IFrameProcessor {
public:
    virtual ~IFrameProcessor() = default;
    [[nodiscard]] virtual ProcessingNodeCapabilities capabilities() const = 0;
    // Called once per graph/photo pipeline; output format may be chosen or rejected as a value.
    [[nodiscard]] virtual std::expected<void, FrameProcessorError>
    configure(const FrameFormat& input, FrameFormat& output) = 0;
    // Asynchronous N-to-M frame transform; cancellation, flush and release are explicit.
    [[nodiscard]] virtual std::expected<void, FrameProcessorError>
    submit(std::span<const Frame> input, std::vector<Frame>& output,
           runtime::CancellationToken cancel) = 0;
    [[nodiscard]] virtual std::expected<void, FrameProcessorError> flush() = 0;
    virtual void release() noexcept = 0;
};
```

The one-in-one-out synchronous helper stays a convenience for simple spatial nodes, not the base
contract (ADR-138 section 7). `Frame` carries its presentation timestamp (or a sequence index for a
still animation frame), format, memory kind and a bounded buffer lifetime; processors preserve
timestamps unless `preserves_timestamps` is false, in which case they transform them explicitly.

## 2. Still images and animations

- A still image through `IImageDecoder` is an N=1 sequence of one frame. Spatial processors (for
  example orientation, ICC -> sRGB, tone mapping, super resolution) accept it unchanged.
- A temporal node (`temporal == true`, for example frame interpolation or temporal denoise)
  declares that it requires a sequence. It is **rejected for a still image** with a named,
  recoverable error rather than silently repeating the frame. On an animated sequence it runs on
  `FrameSequence` through the shared `runtime::FrameScheduler` and the same graph rules; no media
  session is created for images (ADR-138 section 8.3).
- Images use the explicit metadata stages already implemented
  ([`../image-decoders.md`](../image-decoders.md) section 3): EXIF orientation, ICC colour
  conversion and later HDR gain-map tone mapping are processing stages, not hidden decoder
  behaviour.

## 3. Optional nodes, bypass and the resource path

- `optional == true` nodes are bypassable at a frame boundary (pass-through) without interrupting
  the session; a bypassed temporal node is flushed and presentation re-bases onto source
  timestamps.
- Nodes declare their memory (CPU/GPU/external, working memory, model memory) through
  `MemoryDeclaration`s for the heavy-memory registry (ADR-138 section 9); ML nodes are always
  optional and the framework never reclaims reference frames.
- ML nodes (`MLProcessingRequirements` in [`processing-ml.md`](processing-ml.md) section 8.3) are
  processing nodes backed by a developer service (ADR-102, ADR-137). The framework defines the node
  contract and never names, includes or links an ML runtime (ONNX Runtime, TensorRT, DirectML,
  Core ML, NNAPI). They are the lowest V1 priority and basic image/video playback never depends on
  them.

## 4. Relationship to the image registry

`IImageDecoder` produces frames; `IFrameProcessor` consumes and transforms them. The image registry
applies the built-in metadata stages at decode time so a still caller sees oriented/sRGB pixels;
a future graph can instead expose them as explicit processor nodes with the same contract. The
contract is documented here and shares `runtime::FrameScheduler` with animated images; no processor
runtime or ML runtime is added to the tree by #1791.
