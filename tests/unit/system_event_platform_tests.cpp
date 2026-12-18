// SPDX-License-Identifier: MIT
//
// ADR-142 landing 4: the shared platform mapping rules that every OS watcher publishes through.
// Pure CPU and display-free: the appearance -> SystemEvent delta, the shared queue's coalescing /
// order / bounded capacity (also the ManualPlatform's oracle), and the Win32/Android/Web platforms
// are covered by their own lanes.

#include "system_event_mapping.hpp"
#include "tessera/hal/appearance.hpp"
#include "tessera/hal/system_event.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstddef>

namespace {

using tessera::hal::AppearancePreference;
using tessera::hal::ColorSchemePreference;
using tessera::hal::EventReason;
using tessera::hal::OsEventType;
using tessera::hal::SystemEvent;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "system_event_platform: " << message << "\n";
        ++failures;
    }
    return condition;
}

AppearancePreference measured(ColorSchemePreference scheme, bool reduced) {
    AppearancePreference appearance;
    appearance.color_scheme = scheme;
    appearance.reduced_motion = reduced;
    appearance.assumed.color_scheme = 0;
    appearance.assumed.reduced_motion = 0;
    return appearance;
}

void appearance_delta_maps_each_preference() {
    std::array<SystemEvent, 2> out{};
    const AppearancePreference fallback = tessera::hal::assumed_appearance();

    // The first measured snapshot clears both assumption bits: a consumer that only knew the
    // fallback is told to re-read both preferences.
    const std::size_t initial = tessera::hal::detail::system_events_for_appearance_change(
        fallback, measured(ColorSchemePreference::Light, false), out);
    expect(initial == 2 && out[0].type == OsEventType::ThemeChanged &&
               out[1].type == OsEventType::ReducedMotionChanged,
           "a first measurement publishes theme then motion");
    expect(out[0].reason == EventReason::System && out[1].reason == EventReason::System,
           "appearance events carry the system reason");

    // A color-scheme-only change publishes ThemeChanged alone.
    const AppearancePreference light = measured(ColorSchemePreference::Light, false);
    const AppearancePreference dark = measured(ColorSchemePreference::Dark, false);
    const std::size_t scheme =
        tessera::hal::detail::system_events_for_appearance_change(light, dark, out);
    expect(scheme == 1 && out[0].type == OsEventType::ThemeChanged,
           "a color-scheme move publishes only ThemeChanged");

    // A reduced-motion-only change publishes ReducedMotionChanged alone.
    const AppearancePreference slow = measured(ColorSchemePreference::Light, true);
    const std::size_t motion =
        tessera::hal::detail::system_events_for_appearance_change(light, slow, out);
    expect(motion == 1 && out[0].type == OsEventType::ReducedMotionChanged,
           "a motion move publishes only ReducedMotionChanged");

    // Both moving keeps the settings order: theme then motion.
    const AppearancePreference both = measured(ColorSchemePreference::Dark, true);
    const std::size_t pair =
        tessera::hal::detail::system_events_for_appearance_change(light, both, out);
    expect(pair == 2 && out[0].type == OsEventType::ThemeChanged &&
               out[1].type == OsEventType::ReducedMotionChanged,
           "both preferences publish theme then motion");

    expect(tessera::hal::detail::system_events_for_appearance_change(dark, dark, out) == 0,
           "an identical snapshot publishes nothing");
    std::array<SystemEvent, 1> one{};
    expect(tessera::hal::detail::system_events_for_appearance_change(light, both, one) == 1 &&
               one[0].type == OsEventType::ThemeChanged,
           "a short output keeps the theme event");
}

void shared_queue_stamps_and_coalesces() {
    tessera::hal::detail::SystemEventQueue queue;
    std::array<SystemEvent, 8> out{};
    expect(queue.empty(), "a fresh queue is empty");

    SystemEvent first;
    first.type = OsEventType::RefreshRateChanged;
    first.display = 1;
    first.timestamp_ns = 10;
    first.reason = EventReason::Display;
    SystemEvent second;
    second.type = OsEventType::RefreshRateChanged;
    second.display = 1;
    second.timestamp_ns = 20;
    SystemEvent other_display;
    other_display.type = OsEventType::RefreshRateChanged;
    other_display.display = 2;
    expect(queue.inject(first) && queue.inject(other_display) && queue.inject(second),
           "three refresh events queue");
    expect(!queue.empty(), "the queue is non-empty");
    const std::size_t count = queue.poll(out);
    expect(count == 2, "per-display coalescing keeps one event per display");
    expect(out[0].display == 1 && out[0].timestamp_ns == 20, "the newest display refresh wins");
    expect(out[0].sequence == 3 && out[1].sequence == 2,
           "coalescing keeps the newest sequence at the first occurrence's slot");
    expect(out[1].display == 2, "the other display stays separate");

    SystemEvent window_event;
    window_event.type = OsEventType::WindowResized;
    expect(!queue.inject(window_event), "a window-path event is refused");
    expect(queue.rejected() == 1, "the refusal is counted");
}

void shared_queue_bounds_its_ring() {
    tessera::hal::detail::SystemEventQueue queue;
    std::array<SystemEvent, tessera::hal::detail::kSystemEventCapacity> out{};
    for (std::size_t index = 0; index < tessera::hal::detail::kSystemEventCapacity + 3; ++index) {
        SystemEvent event;
        event.type = OsEventType::Suspend;
        expect(queue.inject(event), "an event queues");
    }
    expect(queue.dropped() == 3, "overflow drops the oldest and counts it");
    expect(queue.poll(out) == tessera::hal::detail::kSystemEventCapacity,
           "the ring holds its capacity");
}

} // namespace

int main() {
    appearance_delta_maps_each_preference();
    shared_queue_stamps_and_coalesces();
    shared_queue_bounds_its_ring();
    if (failures != 0) {
        tessera::testing::err() << "system_event_platform: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "system_event_platform: ok\n";
    return 0;
}
