# Media Engine — resources and rendering

Part of [`README.md`](README.md).

# 10. Resource Management and Backpressure

Media Engine integrates with the framework-wide Resource Manager.

## 10.1. Resource Categories

- CPU memory.
- GPU memory.
- Decoder buffers.
- Frame queues.
- Network buffers.
- ML model memory.
- ML inference working memory.
- Processing surfaces.
- Thread pools.

## 10.2. Resource Declaration

Each provider declares:

```cpp
struct MediaResourceProfile {
    uint64_t essentialMemory;

    uint64_t reclaimableMemory;

    uint64_t estimatedPeakMemory;

    uint64_t gpuMemory;

    uint32_t maxThreads;
};
```

The Resource Manager uses these estimates for admission control and runtime budgeting.

## 10.3. Backpressure Flow

```text
OS Memory Pressure
        |
        v
Resource Manager
        |
        v
Media Resource Governor
        |
        +--> Reduce Prefetch
        |
        +--> Reduce Queue Capacity
        |
        +--> Disable Optional ML
        |
        +--> Reduce Processing Resolution
        |
        +--> Reduce Concurrent Decoders
        |
        +--> Release Unused Resources
        |
        v
Re-evaluate Resource Usage
```

The engine must not reclaim decoder reference frames arbitrarily.

Each component is responsible for releasing resources that are safe to reclaim.

## 10.4. Queue Management

Every pipeline queue must have:

- Maximum bytes.
- Maximum item count.
- Maximum latency.
- Flow-control behavior.
- Cancellation support.

Queue overflow must propagate backpressure upstream.

For live streaming, configurable frame dropping and buffer policies may be appropriate.

For file playback, the default should preserve content and slow down upstream processing rather than arbitrarily dropping encoded data.

---

# 11. Rendering Architecture

Rendering is owned by the framework.

The Media Engine delivers frames to the framework rendering abstraction.

```text
Media Processing Graph
        |
        v
Frame Output
        |
        v
Rendering Adapter
        |
        +--> Vulkan
        |
        +--> Direct3D
        |
        +--> Metal
        |
        +--> OpenGL
        |
        +--> CPU Renderer
        |
        v
Framework Compositor
        |
        v
Display
```

## 11.1. Frame Memory Model

Support:

- CPU buffers.
- GPU textures.
- Shared GPU resources.
- External memory handles.

The frame abstraction must define:

- Ownership.
- Lifetime.
- Synchronization.
- Format.
- Dimensions.
- Color space.
- Timestamp.

Zero-copy should be preferred whenever compatible with the processing graph.

Format conversion and memory transfer should be inserted only when necessary.

## 11.2. Color Management

The rendering pipeline should preserve and negotiate:

- Color primaries.
- Transfer characteristics.
- Matrix coefficients.
- Full/limited range.
- Bit depth.
- HDR metadata.

Color conversion and tone mapping should be explicit processing stages.

---

