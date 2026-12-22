// SPDX-License-Identifier: MIT
//
// `Video` and `AudioPlayer` from TSX, end to end (#1301): `MediaProbe.g.hpp` is generated at build
// time from a controlled `Video`, an `AudioPlayer` in a nested component and a conditional
// `<video>` with two `<source>` children. The test compiles it, attaches it through the behavior
// seam the way `HostBehaviorBinding` does, and plays it with the fake provider and audio device.

#include "media_probe_driver.hpp"

#include <cmath>
#include <cstddef>

namespace {

using namespace media_view_test;

void builds_the_elements() {
    Probe p;
    ui::Node* video = Probe::labelled(p.root, "Trailer");
    ui::Node* song = Probe::labelled(p.root, "Song");
    if (!expect(video != nullptr && song != nullptr, "both elements carry their label")) {
        return;
    }
    expect(video->class_name() == "tmed tmed-video movie" &&
               song->class_name() == "tmed tmed-audio",
           "the chrome class comes first and the own class stays");
    expect(video->role_kind() == ui::AriaRole::Group, "a group");
    const ui::Node* poster = Scene::find(*video, "poster");
    expect(poster != nullptr && poster->paint_data() &&
               poster->paint_data()->image().asset == "poster.png",
           "the poster prop reaches the poster part");
    expect(Scene::find(*video, "surface") != nullptr && Scene::find(*song, "surface") == nullptr,
           "only a Video has a surface");
    expect(p.provider->counters().decoders_created == 0, "metadata starts no decoder");
}

void state_plays_and_follows() {
    Probe p;
    p.press(Probe::labelled(p.root, "Play"));
    p.run(1.0);
    ui::Node& video = *Probe::labelled(p.root, "Trailer");
    ui::Node* play = Scene::find(video, "play-button");
    expect(play != nullptr && Scene::aria(*play, "aria-pressed") == "true", "the state plays it");
    const std::size_t seeks = p.provider->counters().seeks;
    DrawSink sink;
    p.host->paint_node_content(*Scene::find(video, "surface"), {0, 0, 320, 180}, 1.0F, sink);
    expect(sink.draws.size() == 1 && sink.draws.front().external != nullptr,
           "the surface draws the decoded picture");

    p.press(play);
    expect(Scene::aria(*play, "aria-pressed") == "false",
           "the chrome asks, the handler writes the state and the state pauses");
    p.run(0.5);
    p.root.clear_subtree_dirty(ui::Dirty::All);
    p.root.clear_dirty(ui::Dirty::All);
    expect(!std::isfinite(p.deadline()), "nothing wakes a paused window");
    p.clock.advance(60.0);
    for (int i = 0; i < 10; ++i) {
        p.component.tick_behaviors(p.clock.now_seconds());
        p.component.flush_update();
    }
    expect(p.root.subtree_dirty() == ui::Dirty::Clean, "paused, so nothing is presented");

    p.press(play);
    p.run(3.0);
    expect(p.text(0) == "1", "onEnded reaches the handler once");
    expect(p.provider->counters().seeks == seeks,
           "writing the reported position back into `position` never seeks");
}

void a_dynamic_source_reports_its_failure() {
    Probe p;
    expect(p.text(1).empty(), "no error yet");
    p.press(Probe::labelled(p.root, "Break"));
    p.run(0.2);
    expect(!p.text(1).empty(), "onError carries the code of the source that does not exist");
}

void a_conditional_element_comes_and_goes() {
    Probe p;
    for (int round = 0; round < 2; ++round) {
        const std::size_t decoders = p.provider->counters().decoders_created;
        const std::size_t closes = p.provider->counters().closes;
        p.press(Probe::labelled(p.root, "Extra"));
        p.run(0.5);
        expect(p.provider->counters().decoders_created == decoders + 1,
               "a muted autoplay starts from the second source");
        expect(std::isfinite(p.deadline()), "and keeps the window awake");
        p.press(Probe::labelled(p.root, "Extra"));
        p.run(0.5);
        expect(!std::isfinite(p.deadline()) && p.provider->counters().closes == closes + 1,
               "without the branch the source is closed and nothing wakes");
    }
}

} // namespace

int main() {
    builds_the_elements();
    state_plays_and_follows();
    a_dynamic_source_reports_its_failure();
    a_conditional_element_comes_and_goes();
    return failures == 0 ? 0 : 1;
}
