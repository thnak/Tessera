// SPDX-License-Identifier: MIT
//
// Shared fixture for the media component tests (docs/specs/media-components-v1.md; issue #1793):
// ManualClock, FakeMediaProvider, MediaResourceGovernor, a structured MemoryLogSink and an event
// collector. No OS media stack, no decoder, no network.

#pragma once

#include "tessera/diagnostics/log.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/media/media_fake.hpp"
#include "tessera/ui/media/media_governor.hpp"
#include "tessera/ui/media/media_player.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace media_components_test {

using namespace tessera::ui::media;
namespace diag = tessera::diagnostics;
namespace rt = tessera::runtime;

inline int failures = 0;

inline bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: media_components: " << message << "\n";
        ++failures;
    }
    return condition;
}

inline std::size_t count_kind(const std::vector<MediaEvent>& events, MediaEventKind kind) {
    std::size_t count = 0;
    for (const MediaEvent& event : events) {
        if (event.kind == kind) {
            ++count;
        }
    }
    return count;
}

inline bool has_kind(const std::vector<MediaEvent>& events, MediaEventKind kind) {
    return count_kind(events, kind) > 0;
}

inline const MediaEvent* last_of(const std::vector<MediaEvent>& events, MediaEventKind kind) {
    for (auto it = events.rbegin(); it != events.rend(); ++it) {
        if (it->kind == kind) {
            return &*it;
        }
    }
    return nullptr;
}

inline std::size_t count_logs(const diag::MemoryLogSink& sink, std::string_view code) {
    std::size_t count = 0;
    for (const diag::LogRecord& record : sink.records()) {
        if (record.message.find(code) != std::string::npos) {
            ++count;
        }
    }
    return count;
}

inline std::size_t count_downgrade_logs(const diag::MemoryLogSink& sink) {
    return count_logs(sink, "TESSERA_MEDIA_PRELOAD_DOWNGRADED");
}

inline std::string downgrade_message(const diag::MemoryLogSink& sink) {
    for (const diag::LogRecord& record : sink.records()) {
        if (record.message.find("TESSERA_MEDIA_PRELOAD_DOWNGRADED") != std::string::npos) {
            return record.message;
        }
    }
    return {};
}

inline FakeSourceSpec progressive(std::string src = "clips/hero.mp4", double duration = 12.0) {
    FakeSourceSpec spec;
    spec.source = MediaSource{std::move(src), "video/mp4"};
    spec.stream = MediaStreamKind::Progressive;
    spec.duration = duration;
    spec.width = 640;
    spec.height = 360;
    spec.buffered_start = 0.0;
    spec.buffered_rate = 2.0;
    return spec;
}

inline FakeSourceSpec hls(std::string src = "https://cdn.example/live.m3u8", bool live = false) {
    FakeSourceSpec spec;
    spec.source = MediaSource{std::move(src), "application/vnd.apple.mpegurl"};
    spec.stream = MediaStreamKind::Hls;
    spec.duration = live ? kInfiniteDuration : 120.0;
    spec.width = 1280;
    spec.height = 720;
    spec.is_live = live;
    spec.live_edge_start = 1000.0;
    spec.live_window_seconds = 60.0;
    spec.live_latency_seconds = 4.0;
    spec.qualities = {
        QualityVariant{"low", 640, 360, 800000},
        QualityVariant{"high", 1280, 720, 3000000},
    };
    spec.initial_abr_variant = "low";
    spec.audio_tracks = {
        AudioRendition{"en", "en", "English"},
        AudioRendition{"fr", "fr", "French"},
    };
    spec.buffered_start = live ? 2000.0 : 0.0;
    spec.buffered_rate = live ? 0.0 : 2.0;
    return spec;
}

struct Fixture {
    rt::ManualClock clock;
    FakeMediaProvider provider;
    MediaResourceGovernor governor;
    diag::MemoryLogSink sink{64};
    diag::Logger logger{};
    std::vector<MediaEvent> events;
    std::unique_ptr<MediaPlayer> player;

    Fixture(MediaElementKind kind, MediaPlayerConfig config, FakeSourceSpec spec) {
        logger.add_sink(sink);
        const MediaSource declared = spec.source;
        provider.add_source(std::move(spec));
        player = std::make_unique<MediaPlayer>(kind, provider, clock, governor, std::move(config),
                                               &logger);
        player->set_event_handler([this](const MediaEvent& event) { events.push_back(event); });
        (void)player->set_sources({declared});
    }
    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;

    void advance(double seconds) {
        clock.advance(seconds);
        player->tick();
    }
};

inline int finish() {
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "media_components: ok\n";
    return 0;
}

} // namespace media_components_test
