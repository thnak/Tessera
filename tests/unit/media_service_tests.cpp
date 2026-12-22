// SPDX-License-Identifier: MIT
//
// The capability registry and `MediaService` (ADR-138 step 1, issue #1301): capability states,
// `can_decode` over every provider, the fallback between providers and between sources, and a
// pending open. No OS media stack.

#include "media_components_test_support.hpp"
#include "tessera/ui/media/media_service.hpp"

#include <string>

using namespace media_components_test;

namespace {

// A provider a test can make unavailable, and that counts its capability queries.
class ScriptedProvider final : public MediaProvider {
public:
    explicit ScriptedProvider(DecodeSupport support, MediaAvailability availability = {})
        : support_(support),
          availability_(std::move(availability)) {}

    [[nodiscard]] MediaAvailability availability() const override {
        return availability_;
    }
    [[nodiscard]] DecodeSupport can_decode(const MediaSource&) const override {
        ++queries;
        return support_;
    }
    [[nodiscard]] std::expected<MediaOpenOutcome, MediaError> open(const MediaSource&, PreloadMode,
                                                                   double) override {
        ++opens;
        return std::unexpected(MediaError{MediaErrorCode::UnsupportedFormat, "scripted"});
    }
    [[nodiscard]] std::expected<void, MediaError> start_decoding(MediaHandle) override {
        return {};
    }
    void trim_prefetch(MediaHandle) override {}
    void close(MediaHandle) override {}
    [[nodiscard]] std::expected<void, MediaError> select_audio_track(MediaHandle,
                                                                     std::string_view) override {
        return {};
    }
    [[nodiscard]] std::expected<void, MediaError> seek(MediaHandle, double, MediaEpoch) override {
        return {};
    }
    [[nodiscard]] MediaSample sample(MediaHandle, double) const override {
        return {};
    }

    mutable std::size_t queries = 0;
    std::size_t opens = 0;

private:
    DecodeSupport support_;
    MediaAvailability availability_;
};

struct ServiceFixture {
    rt::ManualClock clock;
    diag::MemoryLogSink sink{64};
    diag::Logger logger{};
    std::unique_ptr<MediaService> service;
    std::vector<MediaEvent> events;
    std::unique_ptr<MediaPlayer> player;

    ServiceFixture() {
        logger.add_sink(sink);
        service = std::make_unique<MediaService>(MediaServiceConfig{nullptr, &logger});
    }
    template<class T, class... Args> T* add(std::string id, Args&&... args) {
        auto owned = std::make_unique<T>(std::forward<Args>(args)...);
        T* const raw = owned.get();
        expect(service->add_provider(std::move(id), std::move(owned)).has_value(),
               "provider added");
        return raw;
    }
    void create_player(std::vector<MediaSource> sources) {
        player = std::make_unique<MediaPlayer>(MediaElementKind::Video, *service, clock,
                                               service->governor(), MediaPlayerConfig{}, &logger);
        player->set_event_handler([this](const MediaEvent& event) { events.push_back(event); });
        (void)player->set_sources(std::move(sources));
    }
};

void media_types() {
    const MediaTypeParts parts =
        parse_media_type(" Video/MP4 ; profile=x; Codecs=\"avc1.42E01E, mp4a.40.2\"");
    expect(parts.mime == "video/mp4" && parts.codecs == "avc1.42E01E, mp4a.40.2",
           "a type splits into its lower-case MIME type and its codecs");
    expect(parse_media_type("audio/ogg;codecs=opus").codecs == "opus", "unquoted codecs");
    expect(parse_media_type("video/webm").codecs.empty(), "a type without codecs");
    expect(parse_media_type("a/b; x=\"1;codecs=no\"").codecs.empty(),
           "a quoted semicolon does not start a parameter");
    expect(parse_media_type("").mime.empty(), "an empty type");
}

void capability_states() {
    ServiceFixture f;
    expect(f.service->capability("mf") == MediaCapabilityState::Absent, "an unknown provider");
    expect(f.service->can_decode("video/mp4", "") == DecodeSupport::No,
           "a service without providers answers no");
    auto* const missing =
        f.add<ScriptedProvider>("gstreamer", DecodeSupport::Probably,
                                MediaAvailability{false, "libgstreamer-1.0.so.0 not found"});
    expect(f.service->capability("gstreamer") == MediaCapabilityState::Installed,
           "a provider the platform cannot run is installed, not available");
    expect(f.service->can_decode("video/mp4", "avc1") == DecodeSupport::No && missing->queries == 0,
           "an unavailable provider is never asked");
    expect(count_logs(f.sink, "TESSERA_MEDIA_PROVIDER_UNAVAILABLE") == 1,
           "an unavailable provider is reported once");

    auto* const maybe = f.add<ScriptedProvider>("a", DecodeSupport::Maybe);
    f.add<ScriptedProvider>("b", DecodeSupport::Probably);
    expect(f.service->can_decode("video/mp4", "avc1") == DecodeSupport::Probably,
           "can_decode is the best answer of the providers");
    const std::size_t queries = maybe->queries;
    expect(f.service->can_decode("video/mp4", "avc1") == DecodeSupport::Probably &&
               maybe->queries == queries,
           "the answer for a type is cached");
    const std::vector<std::size_t> order =
        f.service->registry().candidates(MediaSource{"x.mp4", "video/mp4"});
    expect(order.size() == 2 && f.service->registry().id(order[0]) == "b" &&
               f.service->registry().id(order[1]) == "a",
           "a better answer goes first, whatever the registration order");

    expect(f.service->capability("a") == MediaCapabilityState::Usable, "a free decoder is usable");
    f.service->governor().set_decoder_limit(1);
    expect(!f.service->governor().acquire_decoder("other", false), "the only slot is taken");
    expect(f.service->capability("a") == MediaCapabilityState::Available,
           "a provider without a free decoder is available, not usable");

    MediaProviderRegistry registry;
    expect(registry.add("", nullptr).error() == MediaRegistryError::InvalidId, "an empty id");
    expect(registry.add("x", nullptr).error() == MediaRegistryError::MissingProvider,
           "no provider");
    expect(f.service->add_provider("a", std::make_unique<ScriptedProvider>(DecodeSupport::No))
                   .error() == MediaRegistryError::DuplicateId,
           "a duplicate id");
}

void provider_fallback() {
    ServiceFixture f;
    auto* const refusing = f.add<ScriptedProvider>("refusing", DecodeSupport::Probably);
    auto* const fake = f.add<FakeMediaProvider>("fake");
    FakeSourceSpec spec = progressive("a.mp4");
    spec.open_delay_seconds = 0.5;
    fake->add_source(spec);
    std::size_t wakes = 0;
    f.service->set_host_wake([&wakes] { ++wakes; });

    f.create_player({{"a.mp4", "video/mp4"}});
    expect(f.player->mount().has_value(), "mount with a pending open is not an error");
    expect(refusing->opens == 1 && f.player->state().opening && !f.player->state().ready,
           "the second provider opens what the first refused, and the player waits");
    expect(f.service->provider_of(f.player->handle()) == "fake", "the serving provider is named");
    expect(f.player->next_wake() == kInfiniteDuration, "an opening player asks for no tick");
    expect(f.player->play().has_value() && !f.player->state().playing,
           "play while opening is remembered");
    expect(f.player->seek(4.0).has_value(), "seek while opening is remembered");
    fake->pump(0.4);
    expect(wakes == 0, "an unfinished open does not wake the host");
    f.clock.advance(0.5);
    fake->pump(0.5);
    expect(wakes == 1, "a finished open wakes the host");
    f.player->tick();
    expect(f.player->state().ready && f.player->state().playing &&
               f.player->state().position == 4.0 &&
               count_kind(f.events, MediaEventKind::Ready) == 1,
           "the source opens, then the remembered seek and play run");
    f.service->set_host_wake(nullptr);
}

void source_fallback() {
    ServiceFixture f;
    auto* const fake = f.add<FakeMediaProvider>("fake");
    FakeSourceSpec broken = progressive("broken.mp4");
    broken.open_delay_seconds = 0.1;
    broken.open_error = MediaError{MediaErrorCode::Network, "offline"};
    fake->add_source(broken);
    fake->add_source(progressive("good.mp4"));
    f.create_player({{"broken.mp4", "video/mp4"}, {"good.mp4", "video/mp4"}});
    (void)f.player->mount();
    f.clock.advance(0.1);
    fake->pump(0.1);
    f.player->tick();
    expect(f.player->state().ready && !has_kind(f.events, MediaEventKind::Error),
           "a source that fails while opening falls back to the next");

    // Issue #1301: no provider at all is one error, with no retry loop.
    ServiceFixture none;
    none.create_player({{"a.mp4", "video/mp4"}, {"b.webm", "video/webm"}});
    expect(!none.player->mount().has_value(), "nothing can play");
    for (int i = 0; i < 10; ++i) {
        none.clock.advance(1.0);
        none.player->tick();
    }
    expect(count_kind(none.events, MediaEventKind::Error) == 1 && none.player->state().error &&
               none.player->state().poster_visible && none.player->next_wake() == kInfiniteDuration,
           "an app without a provider shows the poster, one error and stays idle");
}

void session_failure() {
    ServiceFixture f;
    auto* const fake = f.add<FakeMediaProvider>("fake");
    FakeSourceSpec spec = progressive("a.mp4");
    spec.frame_rate = 10.0;
    spec.fail_at_seconds = 0.2;
    fake->add_source(spec);
    f.create_player({{"a.mp4", "video/mp4"}});
    (void)f.player->mount();
    (void)f.player->play();
    fake->pump(0.0);
    f.clock.advance(0.1);
    f.player->tick();
    expect(f.player->state().error && !f.player->state().playing && f.player->handle() == 0 &&
               last_of(f.events, MediaEventKind::Error)->error.code == MediaErrorCode::DecodeFailed,
           "a session that fails while playing closes and reports decode_failed");
    fake->clear_sources();
    fake->add_source(progressive("a.mp4"));
    expect(f.player->play().has_value() && f.player->state().playing && !f.player->state().error,
           "play() after an error opens again");
}

} // namespace

int main() {
    media_types();
    capability_states();
    provider_fallback();
    source_fallback();
    session_failure();
    return finish();
}
