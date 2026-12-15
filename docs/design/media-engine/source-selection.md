# Media Engine — source selection

Part of [`README.md`](README.md). Answers only *which source*.

# 3. HTML5-compatible Source Selection

## 3.1. Design Goals

Media Engine should support a source selection model similar to HTML5 video.

A video element can declare multiple candidate sources. Media Engine evaluates available candidates and selects the most suitable one.

The source declaration must not force a specific decoder or processing implementation.

Example:

```html
<video controls>
    <source
        src="movie-av1.mp4"
        type="video/mp4; codecs=\"av01\""
    />

    <source
        src="movie-vp9.webm"
        type="video/webm; codecs=\"vp09\""
    />

    <source
        src="movie-h264.mp4"
        type="video/mp4; codecs=\"avc1\""
    />
</video>
```

The engine evaluates candidates against:

- Supported protocols.
- Container compatibility.
- Codec availability.
- Codec profiles and levels.
- Decoder availability.
- Resolution constraints.
- Deployment configuration.
- Resource availability.
- Playback policy.

The engine should not simply select the first source.

## 3.2. Source Candidate Model

```cpp
struct MediaSourceCandidate {
    std::string uri;
    std::string mimeType;

    std::vector<std::string> codecs;

    std::optional<MediaType> mediaType;

    SourceAttributes attributes;
};
```

The framework should also support source-level metadata:

```cpp
struct SourceAttributes {
    bool isLive;
    bool isAdaptive;

    std::optional<uint64_t> estimatedBitrate;

    std::optional<VideoResolution> resolution;

    std::optional<MediaRange> mediaRange;
};
```

These attributes are hints, not guaranteed facts. Actual format and stream properties must be verified when opening the resource.

## 3.3. Source Selection Flow

```text
Video Element
     |
     v
Collect Source Candidates
     |
     v
Resolve Source Metadata
     |
     v
Evaluate Protocol Support
     |
     v
Evaluate Container Support
     |
     v
Evaluate Codec Availability
     |
     v
Evaluate Playback Policy
     |
     v
Rank Candidates
     |
     v
Record Selection Rationale
     |
     v
Attempt Source Initialization
     |
     +---- Success ---> Start Playback
     |
     +---- Failure ---> Try Next Candidate
     |
     +---- No Candidate ---> Report Unsupported Source
```

## 3.4. Source Selection Policy

Source selection should support multiple policies.

| Policy | Behavior |
|---|---|
| First Supported | Select first playable candidate |
| Best Quality | Prefer highest supported quality |
| Best Compatibility | Prefer candidates with the most reliable playback path |
| Lowest Resource | Prefer candidates with lower CPU/GPU/memory requirements |
| Custom | Developer supplies a selection policy |

Important distinction:

A source may be technically supported but not suitable under the current resource constraints.

For example, a 4K AV1 source may be supported by a software decoder but too expensive for the current device.

The engine should be able to select a 1080p H.264 alternative.

## 3.5. Source Selection vs. Adaptive Streaming

Source selection and adaptive bitrate selection are separate mechanisms.

Source selection chooses the media resource.

Adaptive bitrate selection chooses a representation inside a streaming resource.

For HLS:

```text
Master Playlist
      |
      v
Available Representations
      |
      v
ABR Controller
      |
      v
Selected Variant
      |
      v
Segment Downloader
      |
      v
Demuxer
```

For DASH, the equivalent mechanism operates on MPD representations and adaptation sets.

---

> **Policy split (adopted):** source selection answers only *which source* — protocol,
> container, codec availability, deployment profile. It never judges resource fitness;
> a 4K AV1 source can be selected for quality while the execution policy still declines
> ML enhancement for lack of GPU (see `playback-execution.md`). The rationale recorded
> here (chosen candidate + why the others lost) is the input the execution policy reads.

