# Media Engine — design

Status: proposed architecture (promoted from `docs/extensible-media-engine.md`; that file is removed).

The normative component contract stays in `../../specs/media-components-v1.md` (`Video`/`AudioPlayer` props, events, ref); this folder is the engine design underneath it.

## Parts

- [`runtime.md`](runtime.md) — the implemented runtime: service, registry, provider and audio seams, A/V sync
- [`windows.md`](windows.md) — playback on Windows: Media Foundation, WASAPI, progressive `https`
- [`linux.md`](linux.md) — playback on Linux: GStreamer loaded at run time
- [`source-selection.md`](source-selection.md) — HTML5-style multi-source selection (`SourceSelectionPolicy`: which source)
- [`deployment-capabilities.md`](deployment-capabilities.md) — deployment profiles and capability discovery
- [`codecs-streaming.md`](codecs-streaming.md) — codec providers, streaming, ABR
- [`processing-ml.md`](processing-ml.md) — processing graph, ML runtime, service-registry compliance
- [`frame-processors.md`](frame-processors.md) — shared still-image/video frame-processor contract (#1791 slice 5)
- [`playback-execution.md`](playback-execution.md) — `PlaybackExecutionPolicy`: decoder, graph, renderer, resources
- [`resources-rendering.md`](resources-rendering.md) — resource governor, rendering, A/V sync
- [`deployment-plugins.md`](deployment-plugins.md) — plugin ABI, licensing, failure handling, security, module structure
- [`public-api.md`](public-api.md) — public API proposal (predates the policy split; see §9 note)

# Media Engine — System Design Proposal

**Version:** 1.0  
**Status:** Proposed Architecture  
**Scope:** Cross-platform C++ Application Framework  
**Design Philosophy:** Capability-driven, Policy-based, Plugin-oriented, Resource-aware

---

# 1. Overview

## 1.1. Purpose

Media Engine là subsystem chịu trách nhiệm quản lý toàn bộ vòng đời media playback, streaming, decoding, processing và rendering trong Application Framework.

Framework cung cấp một media infrastructure độc lập với codec implementation, cho phép developer mở rộng khả năng xử lý media bằng cách đăng ký các provider, codec và processing plugin.

Các mục tiêu chính:

- Hỗ trợ nhiều media sources: local files, remote URLs, network streams.
- Hỗ trợ nhiều container và streaming protocols.
- Cho phép developer tự đăng ký decoder, encoder, demuxer, muxer.
- Không bắt buộc framework bundle các codec có thể phát sinh nghĩa vụ bản quyền.
- Tự động lựa chọn resource và implementation phù hợp với deployment environment.
- Hỗ trợ hardware acceleration và zero-copy processing.
- Hỗ trợ extensible processing pipeline.
- Tạo nền tảng để phát triển ML-based video processing.
- Tích hợp với Resource Manager để kiểm soát memory, GPU, CPU và backpressure.
- Framework chịu trách nhiệm cuối cùng về video rendering và synchronization.

## 1.2. Design Principles

| Principle | Description |
|---|---|
| Capability-driven | Mọi lựa chọn implementation dựa trên capability thực tế |
| Deployment-aware | Khả năng media phụ thuộc vào những plugin được triển khai |
| Policy-based | Developer có thể khai báo mục tiêu playback |
| Extensible | Developer có thể đăng ký và cấu hình các processing node |
| Resource-aware | Pipeline phải hoạt động trong giới hạn resource |
| Zero-copy preferred | Hạn chế chuyển dữ liệu CPU/GPU không cần thiết |
| Graceful degradation | Có thể giảm chất lượng xử lý để duy trì playback |
| Framework-owned rendering | Framework kiểm soát output và rendering lifecycle |
| License-neutral | Không mặc định cung cấp codec implementation có nghĩa vụ cấp phép |

---

# 2. High-Level Architecture

```text
Application
    |
    v
Video Tag / Media API
    |
    v
Media Session
    |
    +--------------------------------+
    |         Media Engine           |
    |                                |
    |  Source Selection              |
    |  Playback Negotiation          |
    |  Pipeline Manager              |
    |  Media Clock                   |
    |  Playback Controller           |
    |  Resource Governor             |
    +--------------------------------+
                   |
          +--------+--------+
          |                 |
          v                 v
    Source Layer       Pipeline Graph
          |                 |
          v                 v
    File / HTTP       Demuxer / Parser
    HLS / DASH              |
    Custom Source           v
                        Decoder
                            |
                            v
                    Processing Graph
                            |
                +-----------+-----------+
                |           |           |
                v           v           v
             Filters       ML       Conversion
                |           |           |
                +-----------+-----------+
                            |
                            v
                      Renderer
                            |
                            v
                        Display

       Audio Pipeline runs independently
       and synchronizes through Media Clock.

       Resource Manager governs all components.
```

## 2.1. Major Subsystems

| Subsystem | Responsibility |
|---|---|
| Media Core | Session, playback lifecycle, synchronization |
| Source Manager | Source discovery and selection |
| Media I/O | File, HTTP, network and custom sources |
| Streaming Engine | HLS, DASH, live streaming |
| Format Layer | Container parsing and format negotiation |
| Codec Registry | Decoder and encoder discovery |
| Processing Engine | Extensible processing graph |
| ML Runtime Integration | ML inference and model execution |
| Rendering Engine | GPU/CPU rendering and compositing |
| Resource Governor | Memory, GPU, CPU and workload management |
| Plugin Manager | Plugin registration and lifecycle |

---

# 19. Implementation Roadmap

The architecture should be implemented incrementally.

| Phase | Scope | Deliverable |
|---|---|---|
| Phase 1 | Core abstractions | Media API, session, source and capability registry |
| Phase 2 | Basic playback | File source, demuxer, decoder, renderer |
| Phase 3 | Plugin architecture | Decoder, encoder, demuxer and processor registration |
| Phase 4 | Source negotiation | HTML5-style source selection and fallback |
| Phase 5 | Streaming | HTTP, HLS, DASH, ABR |
| Phase 6 | Processing graph | Custom filters and format negotiation |
| Phase 7 | Hardware acceleration | Platform adapters and zero-copy |
| Phase 8 | Resource governance | Memory pressure, GPU budget and backpressure |
| Phase 9 | ML integration | Model providers, inference scheduling |
| Phase 10 | Advanced playback | Super resolution, stabilization, frame interpolation |

Basic playback should be stable before implementing expensive ML capabilities.

---

# 20. Architectural Decisions

The following decisions define the intended architecture.

| Decision | Direction |
|---|---|
| Codec implementation | Developer-provided plugins |
| Source selection | HTML5-compatible multi-source model |
| Source fallback | Automatic capability-based selection |
| Streaming | Separate HLS/DASH subsystem |
| Codec discovery | Capability registry |
| Pipeline | Extensible processing graph |
| ML integration | First-class processing plugins |
| Rendering | Framework-owned abstraction |
| Hardware acceleration | Platform adapters |
| Memory management | Shared Resource Manager |
| Backpressure | End-to-end pipeline flow control |
| Deployment | Configurable capability profiles |
| Playback policy | Quality, compatibility, latency and resource priorities |
| Policy split | `SourceSelectionPolicy` (which source) vs `PlaybackExecutionPolicy` (how to run); ML enhancement degrades via the execution policy through the appfw service registry |
| Binary plugin interface | Stable C ABI boundary |
| Fallback | Graceful degradation |

---

# 21. Final Design Philosophy

Media Engine is not a codec library and should not become one.

It is a media orchestration platform that connects independent media capabilities into a functioning playback and processing system.

The framework owns:

- Playback lifecycle.
- Source selection.
- Capability negotiation.
- Pipeline orchestration.
- Resource governance.
- Media synchronization.
- Rendering.

Developers own:

- Codec implementations.
- Protocol providers.
- Demuxers and muxers.
- Video and audio processors.
- ML models and inference implementations.
- Custom processing strategies.

The most important architectural property is that **media capability must be determined by the deployment environment, not hardcoded assumptions inside the framework**.

This allows the same application to run with different media capabilities on different devices without requiring changes to its media API.

It also creates a foundation for future capabilities such as AI video enhancement, stabilization, super-resolution, frame interpolation and real-time media transformation without making any of them mandatory dependencies of basic playback.

**The framework provides the infrastructure. Developers provide the media intelligence.**
