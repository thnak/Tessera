# Media Engine — playback execution policy

Part of [`README.md`](README.md). Answers *how to run* the selected source.

# 9. Playback Execution Policy (independent of Source Selection)

## 9.0. Two independent policies

Source selection (`source-selection.md`) and playback execution are separate decisions
that must not be merged: `SourceSelectionPolicy` picks *which source* (candidates,
protocol, codec availability, deployment profile); `PlaybackExecutionPolicy` picks *how
to run it* (decoder, processing graph, renderer, resource strategy). A 4K source can win
selection on quality while the engine still refuses ML enhancement when GPU is scarce —
each decision degrades on its own axis without interrupting the session. The §15 API
sketch (`public-api.md`) predates this split: it takes one policy where two now apply
(source policy at `addSource`/selection time, execution policy at pipeline-build time).

## 9.1. Policy Model

Developer should be able to describe playback priorities without specifying every internal implementation.

```cpp
enum class PlaybackPriority {
    Quality,
    Balanced,
    Compatibility,
    LowLatency,
    LowResource
};
```

Example:

```cpp
PlaybackPolicy policy;

policy.priority = PlaybackPriority::Quality;

policy.allowHardwareAcceleration = true;

policy.allowSoftwareFallback = true;

policy.allowMLProcessing = true;

policy.allowFrameDropping = true;

policy.maxLatency = 100_ms;

video.setPlaybackPolicy(policy);
```

## 9.2. Policy Dimensions

| Dimension | Description |
|---|---|
| Quality | Prefer higher resolution and enhancement |
| Compatibility | Prefer reliable playback paths |
| Latency | Minimize buffering and processing delay |
| Resource | Minimize CPU, GPU and memory consumption |
| Smoothness | Prioritize stable frame presentation |
| Battery | Prefer energy-efficient implementations |

## 9.3. Policy-based Pipeline Selection

The engine evaluates multiple candidate pipelines.

Example:

| Candidate | Decoder | Processing | Expected Result |
|---|---|---|---|
| A | Hardware AV1 | ML Super Resolution | Highest quality |
| B | Hardware H.264 | GPU Enhancement | Balanced |
| C | Software H.264 | Basic processing | Compatibility |
| D | Hardware H.264 | No enhancement | Low resource |

The engine assigns scores based on:

- Capability compatibility.
- Resource estimates.
- Developer preference.
- Runtime performance.
- Processing latency.
- Availability.

The highest scoring valid pipeline is selected.

Quality and resource estimates must not be treated as guaranteed performance.

## 9.4. Runtime Adaptation

Playback policy is not necessarily static.

The engine may dynamically:

- Change streaming representation.
- Disable expensive enhancement.
- Reduce processing resolution.
- Reduce concurrent workloads.
- Switch decoder implementation where safe.
- Reduce buffering.
- Drop presentation frames according to policy.

The goal is to preserve playback continuity while degrading optional quality progressively.

---

# 12. Audio and Video Synchronization

Media Engine owns the playback clock.

```text
                  Media Clock
                       |
              +--------+--------+
              |                 |
              v                 v
         Audio Pipeline     Video Pipeline
              |                 |
              v                 v
         Audio Output      Frame Scheduler
              |                 |
              +--------+--------+
                       |
                       v
                    Playback
```

Responsibilities:

- PTS/DTS processing.
- Audio master clock.
- Video presentation scheduling.
- Frame dropping when required.
- Audio resampling.
- Seek synchronization.
- Discontinuity handling.
- Playback speed changes.

Processing nodes must preserve or explicitly transform timestamps.

Temporal processing nodes must declare their additional latency.

---

