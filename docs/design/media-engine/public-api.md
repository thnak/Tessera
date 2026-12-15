# Media Engine — public API proposal

Part of [`README.md`](README.md).

> Predates the policy split: the sketch passes one policy where two now apply (source policy at selection time, execution policy at pipeline-build time; see `playback-execution.md` §9.0).

# 15. Public API Proposal

## 15.1. Basic Playback

```cpp
auto player = mediaEngine.createPlayer();

player->setSource(
    "https://example.com/video.m3u8"
);

player->play();
```

## 15.2. Multiple Sources

```cpp
auto player = mediaEngine.createPlayer();

player->addSource({
    .uri = "video-av1.mp4",
    .mimeType = "video/mp4"
});

player->addSource({
    .uri = "video-h264.mp4",
    .mimeType = "video/mp4"
});

player->setPlaybackPolicy(
    PlaybackPriority::Balanced
);

player->play();
```

## 15.3. Custom Decoder Registration

```cpp
mediaEngine.registerDecoder(
    MyCustomDecoder::create()
);
```

## 15.4. Custom Processing

```cpp
mediaEngine.registerProcessor(
    MySuperResolution::create()
);
```

## 15.5. Pipeline Customization

```cpp
player->configurePipeline(
    [](PipelineBuilder& pipeline) {

        pipeline.addProcessor(
            "video.denoise"
        );

        pipeline.addProcessor(
            "video.super_resolution"
        );

    }
);
```

## 15.6. Custom Pipeline

```cpp
auto pipeline = mediaEngine.createPipeline();

pipeline
    .source(customSource)
    .demuxer(customDemuxer)
    .decoder(customDecoder)
    .processor(customProcessor)
    .renderer(mediaEngine.defaultRenderer());

auto player = mediaEngine.createPlayer(
    std::move(pipeline)
);
```

The public API should remain independent of internal graph scheduling and backend implementation.

---

