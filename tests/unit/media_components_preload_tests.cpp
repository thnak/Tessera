// SPDX-License-Identifier: MIT
//
// Preload semantics, governor downgrade diagnostic, quality pin/unpin and audio rendition switch
// (docs/specs/media-components-v1.md; issue #1793), driven by FakeMediaProvider + ManualClock.

#include "media_components_test_support.hpp"

#include <cmath>
#include <cstddef>
#include <string>

namespace {
using namespace media_components_test;

void preload_modes() {
    {
        Fixture fixture(MediaElementKind::Video, {.id = "player-none"}, progressive());
        (void)fixture.player->set_sources(
            MediaPlayer::single_source("clips/hero.mp4", "video/mp4"));
        expect(fixture.player->set_preload(PreloadMode::None).has_value(), "none accepted");
        expect(fixture.player->mount().has_value(), "none mounts");
        const MediaPreloadState& state = fixture.player->preload_state();
        expect(state.requested == PreloadMode::None && state.effective == PreloadMode::None,
               "none is the effective mode");
        expect(!state.source_opened && !state.network_activity && !state.decoder_created &&
                   !state.first_frame_decoded && state.poster_visible,
               "none is not opened, has no network/decoder and keeps the poster");
        expect(fixture.provider.open_count() == 0 && fixture.provider.decoder_count() == 0,
               "preload none opens nothing and creates no decoder");
        expect(fixture.player->play().has_value(), "play opens what none left closed");
        expect(fixture.provider.open_count() == 1 && fixture.provider.decoder_count() == 1,
               "play opens once and creates the decoder");
        expect(fixture.player->preload_state().source_opened &&
                   fixture.player->preload_state().decoder_created &&
                   !fixture.player->preload_state().poster_visible,
               "play from none upgrades to a decoded first frame");
    }
    {
        Fixture fixture(MediaElementKind::Video, {.id = "player-metadata"}, progressive());
        (void)fixture.player->set_sources(
            MediaPlayer::single_source("clips/hero.mp4", "video/mp4"));
        expect(fixture.player->mount().has_value(), "metadata mounts");
        const MediaPreloadState& state = fixture.player->preload_state();
        expect(state.requested == PreloadMode::Metadata && state.effective == PreloadMode::Metadata,
               "metadata is the default preload");
        expect(state.source_opened && state.metadata_fetched && state.network_activity,
               "metadata reads the container header");
        expect(!state.decoder_created && !state.first_frame_decoded && state.poster_visible,
               "metadata creates no decoder and keeps the poster");
        expect(fixture.provider.open_count() == 1 && fixture.provider.decoder_count() == 0,
               "metadata opens the source without creating a decoder");
        expect(fixture.provider.open_mode(fixture.player->handle()) == PreloadMode::Metadata,
               "the provider opened in metadata mode");
        expect(count_kind(fixture.events, MediaEventKind::Ready) == 1, "onReady fires once");
        const MediaEvent* ready = last_of(fixture.events, MediaEventKind::Ready);
        expect(ready != nullptr && ready->duration == 12.0 && ready->width == 640 &&
                   ready->height == 360 && !ready->is_live,
               "onReady carries duration and dimensions");
        expect(fixture.player->play().has_value(), "play upgrades metadata");
        expect(fixture.player->preload_state().decoder_created &&
                   fixture.player->preload_state().first_frame_decoded &&
                   !fixture.player->preload_state().poster_visible,
               "play decodes the first frame");
        expect(fixture.provider.decoder_count() == 1, "play creates exactly one decoder");
        expect(count_kind(fixture.events, MediaEventKind::Ready) == 1,
               "onReady is not repeated when decoding starts");
    }
    {
        FakeSourceSpec hls_spec = hls();
        Fixture fixture(MediaElementKind::Video, {.id = "player-auto"}, hls_spec);
        (void)fixture.player->set_preload(PreloadMode::Auto);
        expect(fixture.player->mount().has_value(), "auto mounts");
        const MediaPreloadState& state = fixture.player->preload_state();
        expect(state.effective == PreloadMode::Auto && state.decoder_created &&
                   state.first_frame_decoded && state.media_segment_fetched &&
                   !state.poster_visible,
               "auto decodes the first frame and fetches the first media segment");
        expect(fixture.provider.decoder_count() == 1 && fixture.provider.media_segment_count() == 1,
               "auto creates one decoder and one media segment");
        Fixture metadata_only(MediaElementKind::Video, {.id = "player-hls-meta"}, hls_spec);
        (void)metadata_only.player->set_sources(MediaPlayer::single_source(
            "https://cdn.example/live.m3u8", "application/vnd.apple.mpegurl"));
        expect(metadata_only.player->mount().has_value(), "hls metadata mounts");
        expect(metadata_only.player->preload_state().media_segment_fetched == false &&
                   metadata_only.provider.media_segment_count() == 0,
               "hls metadata fetches no media segment");
    }
}

void governor_downgrade() {
    {
        FakeSourceSpec spec = hls();
        Fixture fixture(MediaElementKind::Video, {.id = "hidden-player", .hidden = true}, spec);
        (void)fixture.player->set_preload(PreloadMode::Auto);
        expect(fixture.player->mount().has_value(), "hidden auto mounts");
        const MediaPreloadState& state = fixture.player->preload_state();
        expect(state.requested == PreloadMode::Auto && state.effective == PreloadMode::Metadata,
               "hidden auto is lowered to metadata");
        expect(!state.decoder_created && state.poster_visible &&
                   fixture.provider.decoder_count() == 0,
               "downgraded preload creates no decoder and keeps the poster");
        expect(count_downgrade_logs(fixture.sink) == 1 &&
                   downgrade_message(fixture.sink).find("player=hidden-player") !=
                       std::string::npos &&
                   downgrade_message(fixture.sink).find("reason=hidden") != std::string::npos,
               "one diagnostic names the player and hidden reason");
    }
    {
        Fixture fixture(MediaElementKind::Video, {.id = "pressure-player"}, hls());
        fixture.governor.set_resources_short(true);
        (void)fixture.player->set_preload(PreloadMode::Auto);
        expect(fixture.player->mount().has_value(), "pressure auto mounts");
        expect(fixture.player->preload_state().effective == PreloadMode::Metadata,
               "resources short lowers auto to metadata");
        expect(downgrade_message(fixture.sink).find("reason=resources_short") != std::string::npos,
               "the diagnostic names the resources_short reason");
        expect(count_downgrade_logs(fixture.sink) == 1, "one diagnostic per downgrade");
    }
    {
        rt::ManualClock clock;
        FakeMediaProvider provider;
        MediaResourceGovernor governor;
        diag::MemoryLogSink first_sink{16};
        diag::MemoryLogSink second_sink{16};
        diag::Logger first_logger;
        diag::Logger second_logger;
        first_logger.add_sink(first_sink);
        second_logger.add_sink(second_sink);
        provider.add_source(hls());
        governor.set_decoder_limit(1);
        MediaPlayer first(MediaElementKind::Video, provider, clock, governor,
                          {.id = "first-decoder"}, &first_logger);
        MediaPlayer second(MediaElementKind::Video, provider, clock, governor,
                           {.id = "second-decoder"}, &second_logger);
        const MediaSource source{"https://cdn.example/live.m3u8", "application/vnd.apple.mpegurl"};
        (void)first.set_sources({source});
        (void)second.set_sources({source});
        (void)first.set_preload(PreloadMode::Auto);
        (void)second.set_preload(PreloadMode::Auto);
        expect(first.mount().has_value(), "first decoder slot is granted");
        expect(first.preload_state().effective == PreloadMode::Auto, "the first player keeps auto");
        expect(second.mount().has_value(), "the second player mounts in metadata");
        expect(second.preload_state().effective == PreloadMode::Metadata &&
                   provider.decoder_count() == 1,
               "the concurrent-decoder limit lowers the second player to metadata");
        expect(downgrade_message(second_sink).find("reason=decoder_limit") != std::string::npos,
               "the diagnostic names the decoder_limit reason");
        expect(governor.active_decoders() == 1, "only one decoder slot is held");
    }
    {
        Fixture fixture(MediaElementKind::Video, {.id = "downgrade-after"}, hls());
        (void)fixture.player->set_preload(PreloadMode::Auto);
        expect(fixture.player->mount().has_value(), "auto mounts visible");
        expect(fixture.player->preload_state().effective == PreloadMode::Auto,
               "preload auto starts decoded");
        fixture.player->set_hidden(true);
        expect(fixture.player->preload_state().effective == PreloadMode::Metadata &&
                   fixture.player->preload_state().prefetch_trimmed &&
                   fixture.provider.trim_count() == 1 &&
                   fixture.player->preload_state().poster_visible,
               "hiding the player trims the prefetch back to metadata");
        expect(fixture.governor.active_decoders() == 0,
               "the decoder slot is released on downgrade");
        expect(count_downgrade_logs(fixture.sink) == 1, "the downgrade emits one diagnostic");
        fixture.player->set_hidden(true);
        expect(count_downgrade_logs(fixture.sink) == 1,
               "repeating the hidden state does not log again");
        fixture.player->set_hidden(false);
    }
    {
        Fixture fixture(MediaElementKind::Video, {.id = "pressure-later"}, hls());
        (void)fixture.player->set_preload(PreloadMode::Auto);
        expect(fixture.player->mount().has_value(), "auto mounts before pressure");
        fixture.governor.set_resources_short(true);
        fixture.player->tick();
        expect(fixture.player->preload_state().effective == PreloadMode::Metadata &&
                   fixture.provider.trim_count() == 1 &&
                   downgrade_message(fixture.sink).find("reason=resources_short") !=
                       std::string::npos,
               "pressure arriving after mount downgrades auto with a diagnostic");
    }
}

void quality_pin_and_unpin() {
    FakeSourceSpec spec = hls("https://cdn.example/vod.m3u8");
    spec.abr_changes = {{3.0, "high"}, {6.0, "low"}};
    spec.buffered_start = 2000.0;
    spec.buffered_rate = 0.0;
    Fixture fixture(MediaElementKind::Video, {.id = "quality-player"}, spec);
    (void)fixture.player->set_preload(PreloadMode::Auto);
    expect(fixture.player->mount().has_value(), "hls auto mounts");
    expect(fixture.player->quality_menu_visible(), "quality menu shows for multiple variants");
    expect(fixture.player->state().quality == "auto" && fixture.player->state().variant == "low",
           "ABR starts on the initial variant");
    std::vector<MediaMenuItem> items = fixture.player->quality_menu_items();
    expect(items.size() == 3 && items.front().id == "auto" && items.front().label == "Auto" &&
               items.front().selected,
           "quality menu lists Auto first and selects it");
    fixture.advance(3.0);
    const MediaEvent* abr = last_of(fixture.events, MediaEventKind::QualityChange);
    expect(abr != nullptr && abr->quality == "auto" && abr->variant == "high",
           "ABR switch fires onQualityChange with requested auto and played variant");
    expect(fixture.player->state().variant == "high", "ABR variant moves to high");

    expect(fixture.player->set_quality("low").has_value(), "pinning a variant succeeds");
    const MediaEvent* pin = last_of(fixture.events, MediaEventKind::QualityChange);
    expect(pin != nullptr && pin->quality == "low" && pin->variant == "low",
           "pin fires onQualityChange with the pinned variant");
    const std::size_t events_after_pin = fixture.events.size();
    fixture.advance(3.0); // ABR timeline moves to low/high while pinned
    expect(fixture.player->state().quality == "low" && fixture.player->state().variant == "low",
           "a pinned variant ignores ABR changes");
    expect(fixture.events.size() == events_after_pin,
           "no onQualityChange while the pinned variant is unchanged");
    items = fixture.player->quality_menu_items();
    expect(items[1].id == "low" && items[1].selected && !items[0].selected,
           "the quality menu marks the pinned variant");

    expect(fixture.player->set_quality("auto").has_value(), "unpinning returns to ABR");
    const MediaEvent* unpin = last_of(fixture.events, MediaEventKind::QualityChange);
    expect(unpin != nullptr && unpin->quality == "auto" && unpin->variant == "low",
           "unpin fires onQualityChange with the current ABR variant");
    expect(fixture.player->state().variant == "low", "ABR variant is active again");
    expect(!fixture.player->set_quality("bogus").has_value(), "an unknown variant id is refused");
    expect(fixture.player->state().quality == "auto", "a refused value leaves the prop intact");

    {
        Fixture preset_fixture(MediaElementKind::Video, {.id = "preset-quality"}, hls());
        expect(preset_fixture.player->set_quality("high").has_value(),
               "quality set before mount is accepted");
        expect(preset_fixture.player->mount().has_value(), "preset quality mounts");
        expect(preset_fixture.player->state().quality == "high" &&
                   preset_fixture.player->state().variant == "high" &&
                   preset_fixture.player->quality_menu_items()[2].selected,
               "a quality prop set before mount pins the variant on open");
    }

    Fixture progressive_fixture(MediaElementKind::Video, {.id = "progressive-quality"},
                                progressive());
    (void)progressive_fixture.player->set_sources(
        MediaPlayer::single_source("clips/hero.mp4", "video/mp4"));
    expect(progressive_fixture.player->mount().has_value(), "progressive mounts");
    expect(!progressive_fixture.player->quality_menu_visible(),
           "a progressive source hides the quality menu");
    expect(progressive_fixture.player->set_quality("high").has_value(),
           "quality is ignored for a progressive source");
    expect(progressive_fixture.player->state().quality == "auto" &&
               progressive_fixture.player->state().variant.empty(),
           "a progressive source stays on auto with no variant");
}

void audio_track_switch() {
    Fixture fixture(MediaElementKind::Video, {.id = "audio-player"},
                    hls("https://x.test/vod.m3u8"));
    (void)fixture.player->set_preload(PreloadMode::Auto);
    expect(fixture.player->mount().has_value(), "hls audio source mounts");
    expect(fixture.player->audio_track_menu_visible(), "audio menu shows for multiple renditions");
    expect(fixture.player->state().audio_track == "en", "manifest default track is active");
    std::vector<MediaMenuItem> items = fixture.player->audio_track_menu_items();
    expect(items.size() == 2 && items[0].selected && items[0].label == "English",
           "audio menu lists the renditions and selects the default");
    expect(fixture.player->set_audio_track("fr").has_value(), "switching to fr succeeds");
    const MediaEvent* changed = last_of(fixture.events, MediaEventKind::AudioTrackChange);
    expect(changed != nullptr && changed->audio_track == "fr",
           "audio switch fires onAudioTrackChange");
    expect(fixture.player->state().audio_track == "fr" &&
               fixture.provider.selected_audio_track(fixture.player->handle()) == "fr",
           "the provider selects the new audio rendition");
    expect(fixture.provider.counters().audio_switches == 1, "one provider audio switch");
    items = fixture.player->audio_track_menu_items();
    expect(items[1].selected && !items[0].selected, "the menu marks the selected rendition");
    expect(fixture.player->set_audio_track(std::nullopt).has_value(),
           "clearing the prop returns to the manifest default");
    changed = last_of(fixture.events, MediaEventKind::AudioTrackChange);
    expect(changed != nullptr && changed->audio_track == "en" &&
               fixture.player->state().audio_track == "en",
           "the default rendition is restored");
    expect(!fixture.player->set_audio_track("de").has_value(),
           "an unknown rendition id is refused");
    expect(fixture.player->state().audio_track == "en", "a refused track leaves state intact");

    {
        Fixture preset_fixture(MediaElementKind::Video, {.id = "preset-audio"},
                               hls("https://x.test/preset.m3u8"));
        expect(preset_fixture.player->set_audio_track("fr").has_value(),
               "audioTrack set before mount is accepted");
        expect(preset_fixture.player->mount().has_value(), "preset audio track mounts");
        expect(preset_fixture.player->state().audio_track == "fr" &&
                   preset_fixture.provider.selected_audio_track(preset_fixture.player->handle()) ==
                       "fr" &&
                   preset_fixture.player->audio_track_menu_items()[1].selected,
               "an audioTrack prop set before mount selects the rendition on open");
    }

    Fixture progressive_fixture(MediaElementKind::AudioPlayer, {.id = "audio-progressive"},
                                progressive());
    (void)progressive_fixture.player->set_sources(
        MediaPlayer::single_source("clips/hero.mp4", "video/mp4"));
    expect(progressive_fixture.player->mount().has_value(), "progressive audio mounts");
    expect(!progressive_fixture.player->audio_track_menu_visible(),
           "a progressive source hides the audio track menu");
    expect(progressive_fixture.player->set_audio_track("fr").has_value(),
           "audioTrack is ignored for a progressive source");
}

} // namespace

int main() {
    preload_modes();
    governor_downgrade();
    quality_pin_and_unpin();
    audio_track_switch();
    return finish();
}
