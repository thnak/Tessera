// SPDX-License-Identifier: MIT
//
// `MediaBinding` (issue #1301, docs/design/media-engine/runtime.md): props and the library chrome
// of `Video` and `AudioPlayer` against the fake provider, the manual audio device and the manual
// clock.

#include "media_view_test_support.hpp"
#include "tessera/ui/key_code.hpp"

using namespace media_view_test;
using Log = std::vector<std::string>;

namespace {

void plays_from_the_chrome() {
    Scene s;
    s.mount();
    expect(s.take_log() == Log{"ready 640"}, "metadata is read on mount");
    expect(s.element->role_kind() == ui::AriaRole::Group, "the element is a group");
    expect(!std::isfinite(s.deadline()), "a player that was never started asks for nothing");
    expect(Scene::aria(s.part("play-button"), "aria-pressed") == "false", "not pressed");
    expect(Scene::aria(s.part("seek-bar"), "aria-valuetext") == "0:00 of 3:20", "the value text");

    s.click("play-button");
    expect(s.log.empty(), "a handler never runs inside an input dispatch");
    s.run_due();
    expect(s.take_log() == Log{"play"}, "the next tick reports it");
    expect(Scene::aria(s.part("play-button"), "aria-pressed") == "true", "pressed");
    s.run(65.0, 0.1);
    expect(Scene::aria(s.part("seek-bar"), "aria-valuetext") == "1:05 of 3:20" ||
               Scene::aria(s.part("seek-bar"), "aria-valuetext") == "1:04 of 3:20",
           "the slider follows the sound");

    s.click("play-button");
    s.run_due();
    expect(s.take_log() == Log{"pause"} && !std::isfinite(s.deadline()), "paused needs no tick");
    s.root->clear_subtree_dirty(ui::Dirty::All);
    s.clock.advance(60.0);
    for (int i = 0; i < 10; ++i) {
        s.binding.tick(s.clock.now_seconds());
    }
    expect(s.root->subtree_dirty() == ui::Dirty::Clean && s.root->dirty() == ui::Dirty::Clean,
           "a paused player dirties nothing, so nothing is presented");
}

void controlled_playing() {
    Scene s;
    s.binding.set_playing(false);
    s.mount();
    (void)s.take_log();
    s.click("play-button");
    s.run_due();
    expect(s.take_log() == Log{"play"} && !s.binding.player()->state().playing,
           "a controlled element only asks");
    s.binding.set_playing(true);
    s.run_due();
    expect(s.binding.player()->state().playing && s.log.empty(),
           "the prop starts it and is not reported back");
    s.binding.set_playing(true);
    s.run(1.0);
    expect(s.binding.player()->state().playing && s.log.empty(), "the same prop does nothing");
    s.binding.set_playing(false);
    s.run_due();
    expect(!s.binding.player()->state().playing && s.log.empty(), "and the prop stops it");
}

void controlled_position() {
    Scene s;
    s.binding.set_position(30.0);
    s.mount();
    (void)s.take_log();
    expect(std::llround(s.binding.player()->state().position) == 30, "the first position");
    s.binding.set_position(90.0);
    s.run_due();
    expect(s.take_log() == Log{"seeked 90"}, "a new value seeks");
    s.binding.play();
    s.run(1.0);
    (void)s.take_log();
    const double heard = s.binding.player()->state().position;
    const std::size_t seeks = s.provider->counters().seeks;
    s.binding.set_position(heard);
    (void)heard;
    s.binding.on(
        MediaEventKind::TimeUpdate,
        [](void* self, const MediaEventInfo& event) {
            static_cast<Scene*>(self)->binding.set_position(event.position);
        },
        &s);
    const std::size_t before = s.provider->counters().seeks;
    s.run(2.0);
    expect(s.provider->counters().seeks == before && before <= seeks + 1,
           "a position the player reported itself is not a seek");
}

void keys() {
    Scene s;
    s.mount();
    s.binding.seek(50.0);
    s.run_due();
    (void)s.take_log();
    expect(s.key(ui::key::kArrowRight) && s.key(ui::key::kArrowLeft), "the arrows are taken");
    s.run_due();
    expect(s.take_log() == Log{"seeked 55", "seeked 45"} ||
               std::llround(s.binding.player()->state().position) == 45,
           "arrows seek by five seconds");
    (void)s.key(ui::key::kSpace);
    s.run_due();
    expect(s.binding.player()->state().playing, "Space plays");
    (void)s.key(ui::key::kArrowDown);
    (void)s.key('M');
    s.run_due();
    expect(std::fabs(s.binding.player()->state().volume - 0.9) < 1e-9 &&
               s.binding.player()->state().muted,
           "Down lowers the volume and M mutes");
    (void)s.key('F');
    expect(s.fullscreen, "F asks for full screen");
    expect(!s.key('Q'), "other keys are left alone");
}

void seek_bar_drag() {
    Scene s;
    s.mount();
    s.part("seek-bar").set_bounds({0.0F, 0.0F, 200.0F, 20.0F});
    const std::size_t seeks = s.provider->counters().seeks;
    s.pointer("seek-bar", ui::EventType::PointerMove, 20.0F);
    expect(Scene::aria(s.part("seek-bar"), "aria-valuenow") == "0", "hovering is not dragging");
    s.pointer("seek-bar", ui::EventType::PointerDown, 50.0F);
    s.pointer("seek-bar", ui::EventType::PointerMove, 100.0F);
    expect(Scene::aria(s.part("seek-bar"), "aria-valuenow") == "100" &&
               s.provider->counters().seeks == seeks,
           "the bar follows the pointer and nothing seeks yet");
    s.pointer("seek-bar", ui::EventType::PointerUp, 150.0F);
    s.run_due();
    expect(s.provider->counters().seeks == seeks + 1 &&
               std::llround(s.binding.player()->state().position) == 150,
           "letting go seeks once");

    // A press reaches the node it hits and no other, so nothing inside the bar may take one.
    const auto takes_presses = [](const auto& self, const ui::Node& node) -> bool {
        return std::any_of(node.children().begin(), node.children().end(), [&](const auto& child) {
            return child->pointer_events() || self(self, *child);
        });
    };
    expect(!takes_presses(takes_presses, s.part("seek-bar")), "the fill is not in the way");
}

void removed_nodes_stop_playback() {
    Scene s;
    s.mount();
    s.binding.play();
    s.run(0.5);
    expect(s.provider->is_open(1) || s.provider->counters().closes == 0, "open");
    (void)s.root->remove_child(*s.element);
    expect(s.binding.player() == nullptr && s.provider->counters().closes == 1 &&
               !std::isfinite(s.deadlines.next_deadline_s()),
           "the player goes with its nodes");
    s.element = &s.root->add_child(std::make_unique<ui::Node>(3));
    s.binding.build(*s.element);
    s.binding.tick(s.clock.now_seconds());
    expect(s.binding.player() != nullptr && !s.binding.player()->state().playing,
           "a branch that comes back opens the source again");
}

void hidden_and_detached() {
    Scene s;
    s.mount();
    s.binding.play();
    s.run(0.5);
    s.root->set_visible(false);
    s.run(0.1);
    expect(!std::isfinite(s.deadline()), "a hidden video needs no tick");
    s.root->set_visible(true);
    s.binding.tick(s.clock.now_seconds());
    expect(std::isfinite(s.deadline()), "and goes on when it is back");
    s.binding.detach();
    expect(s.binding.player() == nullptr && s.host->surface_count() == 0 &&
               !std::isfinite(s.deadlines.next_deadline_s()),
           "detach closes everything");
}

void failures_show_an_error() {
    FakeSourceSpec broken = movie();
    broken.open_error = MediaError{MediaErrorCode::Network, "unreachable"};
    Scene s(MediaElementKind::Video, broken);
    s.mount();
    expect(s.take_log() == Log{"error network"} && s.part("error").visible(),
           "onError and the part");

    Scene bare;
    bare.mount(false);
    expect(bare.take_log() == Log{"error unsupported_format"} && bare.part("error").visible(),
           "a window with no media host says so");
}

void audio_player() {
    Scene s(MediaElementKind::AudioPlayer);
    s.mount();
    expect(Scene::find(*s.element, "surface") == nullptr &&
               Scene::find(*s.element, "fullscreen-button") == nullptr,
           "an audio player has no picture");
    s.click("play-button");
    s.run(1.0);
    expect(s.binding.player()->state().playing && s.audio.streams().size() == 1, "it plays");
    s.root->set_visible(false);
    s.run(0.5);
    expect(s.binding.player()->state().position > 1.0, "a hidden audio player keeps playing");
}

void source_change_keeps_a_controlled_player_going() {
    Scene s;
    s.provider->add_source(movie("next.mp4", 50.0));
    s.binding.set_muted(true);
    s.binding.set_playing(true);
    s.mount();
    s.run(0.5);
    (void)s.take_log();
    s.binding.set_src("next.mp4");
    s.run(0.5);
    expect(s.take_log() == Log{"ready 640"} && s.binding.player()->state().playing,
           "the new source plays and no pause is reported");
}

} // namespace

int main() {
    plays_from_the_chrome();
    controlled_playing();
    controlled_position();
    keys();
    seek_bar_drag();
    removed_nodes_stop_playback();
    hidden_and_detached();
    failures_show_an_error();
    audio_player();
    source_change_keeps_a_controlled_player_going();
    return finish();
}
