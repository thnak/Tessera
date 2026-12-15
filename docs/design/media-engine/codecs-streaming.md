# Media Engine — codecs and streaming

Part of [`README.md`](README.md).

# 5. Codec Provider Architecture

## 5.1. Plugin-based Codec System

Framework does not mandate a codec implementation.

Developers can register:

- Video decoders.
- Video encoders.
- Audio decoders.
- Audio encoders.
- Demuxers.
- Muxers.
- Subtitle decoders.

```cpp
mediaEngine.registerDecoder(
    MyH264Decoder::create()
);

mediaEngine.registerDecoder(
    MyAV1Decoder::create()
);

mediaEngine.registerEncoder(
    MyH264Encoder::create()
);
```

## 5.2. Codec Capability Negotiation

Codec selection must consider:

- Codec identifier.
- Profile and level.
- Resolution.
- Pixel format.
- Frame rate.
- Bit depth.
- Hardware acceleration.
- Zero-copy support.
- Resource requirements.

The engine evaluates candidate implementations and selects the best compatible provider.

Hardware acceleration should be a preference, not an unconditional requirement.

## 5.3. Decoder Contract

```cpp
class IVideoDecoder {
public:
    virtual ~IVideoDecoder() = default;

    virtual DecoderCapabilities capabilities() const = 0;

    virtual Status configure(
        const DecoderConfig& config
    ) = 0;

    virtual Status sendPacket(
        const EncodedPacket& packet
    ) = 0;

    virtual Status receiveFrame(
        VideoFrame& frame
    ) = 0;

    virtual Status flush() = 0;

    virtual void close() = 0;
};
```

The contract must support:

- Asynchronous decoding.
- Internal buffering.
- Frame reordering.
- Decoder delay.
- End-of-stream draining.
- Cancellation.
- Format changes.

## 5.4. Hardware Decoder Adapters

Framework may provide platform adapters without bundling proprietary or third-party software codec implementations.

Potential adapters:

| Platform | Technology |
|---|---|
| Windows | Media Foundation, D3D11/D3D12 |
| Android | MediaCodec, AHardwareBuffer |
| Linux | VA-API, Vulkan, DMA-BUF |
| Apple | VideoToolbox, Metal |

Each adapter exposes a common framework interface.

---

# 6. Streaming Architecture

## 6.1. Supported Sources

Initial source support:

- Local files.
- HTTP/HTTPS.
- Memory buffers.
- Custom application sources.
- HLS.
- MPEG-DASH.

Future extensions:

- RTSP.
- WebRTC.
- Custom live streaming protocols.

## 6.2. Streaming Engine Components

```text
Streaming Engine
    |
    +-- Manifest Parser
    |
    +-- Representation Manager
    |
    +-- Segment Downloader
    |
    +-- Segment Cache
    |
    +-- ABR Controller
    |
    +-- Stream Timeline
    |
    +-- Encryption / Key Provider
    |
    +-- Retry and Recovery Manager
```

HLS and DASH must be treated as streaming protocols, not codecs.

The streaming layer is responsible for:

- Playlist/manifest processing.
- Segment scheduling.
- Bandwidth estimation.
- Adaptive bitrate selection.
- Live window management.
- Discontinuity handling.
- Retry and recovery.
- Audio/video rendition selection.
- Encryption and key integration where supported.

## 6.3. Adaptive Bitrate Controller

The ABR controller should consider:

- Estimated network throughput.
- Current buffer duration.
- Segment download latency.
- Decoder performance.
- Rendering performance.
- Device resource constraints.
- Target playback quality.

A high-bitrate representation should not be selected solely because network bandwidth is sufficient.

If the decoder or processing pipeline cannot maintain real-time playback, the engine should consider a lower representation.

---

