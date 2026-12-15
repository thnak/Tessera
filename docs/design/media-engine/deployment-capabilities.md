# Media Engine — deployment and capabilities

Part of [`README.md`](README.md).

# 4. Deployment Profiles and Capability Discovery

## 4.1. Core Concept

Media Engine must support flexible deployment.

Different applications may bundle different combinations of:

- Software codecs.
- Hardware codec adapters.
- Demuxers.
- Streaming providers.
- ML runtimes.
- Video processors.
- GPU backends.

The engine must discover available capabilities at runtime.

A media feature must not be assumed available simply because the operating system supports it.

Availability depends on:

1. OS support.
2. Hardware support.
3. Installed runtime.
4. Registered provider.
5. Plugin compatibility.
6. Resource availability.
7. Application deployment policy.

## 4.2. Capability Registry

Every plugin registers its capabilities.

```cpp
struct MediaCapability {
    MediaCategory category;

    std::string implementationId;

    std::vector<std::string> supportedFormats;

    std::vector<std::string> supportedProfiles;

    HardwareCapabilities hardware;

    ResourceProfile resources;
};
```

Example registry:

```text
MediaCapabilityRegistry
    |
    +-- Demuxers
    |     +-- MP4
    |     +-- MKV
    |     +-- WebM
    |
    +-- Decoders
    |     +-- H264 Software
    |     +-- AV1 Software
    |     +-- H264 Hardware
    |
    +-- Streaming
    |     +-- HLS
    |     +-- DASH
    |
    +-- Processing
    |     +-- Video Denoise
    |     +-- Super Resolution
    |     +-- Frame Interpolation
    |
    +-- Rendering
          +-- Vulkan
          +-- Direct3D
          +-- Metal
```

The registry must distinguish between:

- Installed capability.
- Available capability.
- Currently usable capability.

A hardware decoder can be installed but unavailable because its device resources are exhausted.

## 4.3. Deployment Profiles

Applications should be able to define deployment profiles.

Example:

```cpp
MediaDeploymentProfile profile;

profile.enableSoftwareCodecs = true;
profile.enableHardwareCodecs = true;

profile.enableHLS = true;
profile.enableDASH = false;

profile.enableMLProcessing = true;

profile.maxConcurrentDecoders = 2;
profile.maxConcurrentMLSessions = 1;

mediaEngine.setDeploymentProfile(profile);
```

Possible deployment configurations:

| Deployment | Typical configuration |
|---|---|
| Lightweight | Basic source support, minimal codecs |
| Desktop | Software and hardware decoding |
| Mobile | Hardware decoding, limited processing |
| Streaming Client | HLS/DASH and adaptive playback |
| ML-enabled | GPU processing and ML runtime |
| Custom | Developer-selected providers |

The deployment profile defines what the application is allowed to use. It does not guarantee that every configured capability will be available at runtime.

---

