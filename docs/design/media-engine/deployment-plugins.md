# Media Engine — plugins, failures, distribution

Part of [`README.md`](README.md).

# 13. Plugin ABI and Lifecycle

## 13.1. Plugin Registration

Plugins should provide:

- ABI version.
- Plugin identifier.
- Version.
- Capability descriptors.
- License metadata.
- Factory functions.
- Resource declarations.

For independently distributed binary plugins, use a stable C ABI boundary and keep C++ implementation details private.

## 13.2. Plugin Lifecycle

```text
Load
  |
Validate ABI
  |
Register Capabilities
  |
Initialize Provider
  |
Create Instances
  |
Configure Pipeline
  |
Execute
  |
Flush
  |
Destroy Instances
  |
Unload
```

Plugin unloading must be prohibited while any pipeline node, frame buffer, asynchronous task or resource still depends on the plugin.

## 13.3. Error Isolation

A plugin failure must not automatically crash the entire framework.

The engine should support:

- Initialization failure.
- Unsupported format.
- Runtime processing failure.
- Resource exhaustion.
- Cancellation.
- Timeout.
- Provider removal.

For untrusted or unstable third-party plugins, process isolation should be considered.

---

# 14. License and Distribution Model

The framework provides media infrastructure, not a guarantee of codec patent clearance.

The framework does not require a bundled software codec implementation.

Developers may provide their own implementations or use platform-provided capabilities.

Plugin metadata should include:

- Implementation license.
- Copyright information.
- Redistribution permissions.
- Third-party dependencies.
- Relevant licensing notices.

License metadata is informational and does not replace legal verification.

The framework should avoid hard dependencies on any single codec or ML runtime.

---

# 16. Failure Handling and Graceful Degradation

Media Engine must distinguish between unsupported media and temporary resource exhaustion.

| Failure | Expected Behavior |
|---|---|
| Unsupported container | Try another source |
| Unsupported codec | Try another decoder or source |
| Hardware decoder unavailable | Try software fallback |
| Insufficient memory | Reduce optional resource usage |
| GPU unavailable | Use compatible CPU path if available |
| ML runtime unavailable | Disable optional ML processing |
| Network interruption | Retry or enter buffering |
| Enhancement failure | Continue basic playback |
| Renderer failure | Report playback failure or select supported rendering fallback |

The engine should never assume that every failure can be recovered without user-visible interruption.

Fallback must also preserve media correctness, especially timestamps, stream state and decoder flush semantics.

---

# 17. Security Considerations

Media processing involves potentially untrusted files, manifests, network responses, codecs and plugins.

The framework should include:

- Input size limits.
- Manifest parsing limits.
- URL and redirect validation.
- Network timeout policies.
- Segment size limits.
- Decompression and allocation limits.
- Decoder resource limits.
- Plugin ABI validation.
- Model file validation.
- Optional plugin process isolation.
- Protection against unbounded queue growth.

For URL-based media, applications should be able to define network security policies, including allowed schemes, hosts and redirect behavior.

---

# 18. Recommended Module Structure

```text
Framework/
|
+-- Media/
    |
    +-- Core/
    |   +-- MediaEngine
    |   +-- MediaSession
    |   +-- MediaPlayer
    |   +-- MediaClock
    |   +-- PlaybackController
    |
    +-- Source/
    |   +-- SourceManager
    |   +-- FileSource
    |   +-- HttpSource
    |   +-- MemorySource
    |   +-- CustomSource
    |
    +-- Streaming/
    |   +-- HLS
    |   +-- DASH
    |   +-- ManifestParser
    |   +-- SegmentDownloader
    |   +-- ABRController
    |
    +-- Format/
    |   +-- ContainerParser
    |   +-- DemuxerRegistry
    |   +-- MuxerRegistry
    |   +-- FormatNegotiator
    |
    +-- Codec/
    |   +-- DecoderRegistry
    |   +-- EncoderRegistry
    |   +-- CodecNegotiator
    |
    +-- Processing/
    |   +-- ProcessingGraph
    |   +-- ProcessingNode
    |   +-- VideoProcessor
    |   +-- AudioProcessor
    |   +-- FrameConverter
    |   +-- FrameCompositor
    |
    +-- ML/
    |   +-- MLRuntimeProvider
    |   +-- ModelManager
    |   +-- InferenceScheduler
    |
    +-- Rendering/
    |   +-- Renderer
    |   +-- RenderSurface
    |   +-- TextureManager
    |   +-- ColorManager
    |
    +-- Resources/
    |   +-- MediaResourceGovernor
    |   +-- FrameQueue
    |   +-- BackpressureController
    |
    +-- Registry/
    |   +-- CapabilityRegistry
    |   +-- DeploymentProfile
    |   +-- ProviderRegistry
    |
    +-- Plugins/
        +-- PluginLoader
        +-- PluginABI
        +-- PluginLifecycle
```

---

