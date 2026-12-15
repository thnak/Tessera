# Media Engine — processing and ML

Part of [`README.md`](README.md).

# 7. Extensible Processing Pipeline

## 7.1. Processing Graph

The engine uses a graph-based processing architecture.

Default playback:

```text
Source
  |
Demuxer
  |
Decoder
  |
Frame
  |
Renderer
```

Extended playback:

```text
Source
  |
Demuxer
  |
Decoder
  |
Video Enhancement
  |
Color Correction
  |
Frame Conversion
  |
Renderer
```

The engine supports both automatically constructed pipelines and developer-defined graphs.

## 7.2. Processing Node Interface

```cpp
class IVideoProcessor {
public:
    virtual ~IVideoProcessor() = default;

    virtual ProcessingCapabilities capabilities() const = 0;

    virtual Status configure(
        const VideoFormat& input,
        VideoFormat& output
    ) = 0;

    virtual Status process(
        const VideoFrame& input,
        VideoFrame& output
    ) = 0;

    virtual Status flush() = 0;

    virtual void close() = 0;
};
```

Processing nodes may support:

- CPU processing.
- GPU processing.
- Asynchronous execution.
- In-place modification.
- Multiple input frames.
- Multiple output frames.
- Dynamic format changes.

The interface should eventually support asynchronous frame processing and explicit input/output synchronization rather than assuming one synchronous input frame produces one output frame.

## 7.3. Extension Levels

| Level | Capability |
|---|---|
| Level 1 | Register a processor |
| Level 2 | Configure processor order |
| Level 3 | Replace default nodes |
| Level 4 | Construct custom processing graph |

Framework retains ownership of:

- Media session.
- Playback clock.
- Rendering lifecycle.
- Resource governance.
- Pipeline scheduling contracts.

Developers control the extensions within the supported contracts.

---

# 8. ML-based Video Processing

## 8.1. Design Objective

ML must be a first-class processing capability.

The framework should not be coupled to a particular ML runtime or model implementation.

ML plugins may use:

- ONNX Runtime.
- TensorRT.
- DirectML.
- Core ML.
- Android NNAPI or other available execution providers.
- Custom inference engines.

Runtime availability is determined by the deployment profile and registered plugins.

## 8.2. ML Processing Use Cases

| Feature | Processing Category | Characteristics |
|---|---|---|
| Super Resolution | Spatial enhancement | High GPU and memory usage |
| Video Denoising | Spatial/temporal filtering | May require neighboring frames |
| Frame Interpolation | Temporal enhancement | Requires multiple frames and additional latency |
| Stabilization | Motion estimation | Requires frame history and possibly frame transformation |
| HDR Enhancement | Color processing | GPU intensive |
| Detail Enhancement | Spatial enhancement | Potentially low-latency |
| Background Processing | Semantic segmentation | ML inference |

## 8.3. ML Processor Contract

ML processors should expose additional requirements:

```cpp
struct MLProcessingRequirements {
    uint64_t modelMemory;

    uint64_t workingMemory;

    uint64_t gpuMemory;

    uint32_t requiredInputFrames;

    uint32_t expectedOutputFrames;

    Duration minimumLatency;

    bool requiresGPU;

    bool supportsDynamicResolution;
};
```

These values are estimates or constraints, not guaranteed actual consumption.

The ML processor should also expose:

- Model identifier.
- Model version.
- Supported input dimensions.
- Input/output tensor format.
- Supported precision.
- Execution provider.
- Resource requirements.
- Initialization status.

## 8.4. Example: Super Resolution

```text
Decoder
   |
   v
Decoded Frame: 1080p
   |
   v
ML Super Resolution
   |
   v
Enhanced Frame: 4K
   |
   v
Renderer
```

## 8.5. Example: Frame Interpolation

```text
Decoder
   |
   v
Frame N
   |
   +------+
   |      |
Frame N+1 |
   |      |
   v      v
Motion Estimation
   |
   v
Intermediate Frame Generation
   |
   v
Frame Scheduling
   |
   v
Renderer
```

Frame interpolation requires special treatment because it changes the temporal behavior of the playback pipeline.

The engine must manage:

- Presentation timestamps.
- Generated frame timestamps.
- Frame scheduling.
- Additional buffering.
- Seek and discontinuity behavior.
- Latency constraints.

## 8.6. ML Graceful Degradation

ML processing must never become a mandatory dependency for basic playback.

Example:

```text
ML Enhancement Available?
       |
       +--- Yes
       |      |
       |      v
       |  Resource Available?
       |      |
       |      +--- Yes ---> Enable Enhancement
       |      |
       |      +--- No ----> Disable Enhancement
       |
       +--- No ------------> Standard Playback
```

The engine should be able to disable optional ML processing without interrupting the underlying playback session.

---

## 8.7. Service-registry compliance (appfw)

ML enhancement is an appfw service, not a framework built-in. An ML processor registers
through `ServiceContext` like every other appfw capability (the `MutationPort` /
`SensorBackend` pattern: a narrow seam, a deterministic fake, a contract suite). The
engine looks the service up at pipeline-build time and re-checks on governor signals:
lookup miss means standard playback from the start, and a mid-session revoke disables
enhancement without touching the underlying playback session (§8.6). No service means
no enhancement — never an error, never a silent missing frame.

