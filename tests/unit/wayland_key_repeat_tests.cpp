// SPDX-License-Identifier: MIT
//
// Client-side key repeat schedule (issue #1075). Time is an argument, so every case is exact.

#include "tessera/testing/err_stream.hpp"
#include "window_wayland_key_repeat.hpp"

#include <cmath>
#include <limits>
#include <string>

namespace {

using tessera::hal::wayland::KeyRepeater;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "wayland_key_repeat: " << message << "\n";
        ++failures;
    }
}

constexpr std::uint32_t kKeyA = 30;
constexpr std::uint32_t kKeyB = 48;

void check_delay_then_rate() {
    KeyRepeater repeater;
    repeater.configure(10, 500); // 10 per second after 500 ms
    repeater.press(kKeyA, 100.0);
    expect(repeater.active() && repeater.code() == kKeyA, "press starts repeating that key");
    expect(std::fabs(repeater.next_deadline() - 100.5) < 1e-9, "first repeat is one delay later");
    expect(repeater.take_due(100.49) == 0, "nothing is due before the delay");
    expect(repeater.take_due(100.5) == 1, "the first repeat fires at the delay");
    expect(std::fabs(repeater.next_deadline() - 100.6) < 1e-9, "then one interval later");
    expect(repeater.take_due(100.6) == 1, "the next repeat fires one interval later");
    expect(repeater.take_due(100.65) == 0, "nothing between intervals");
    expect(repeater.take_due(100.9) == 3, "a late poll catches up the repeats it missed");
}

void check_release_and_replace() {
    KeyRepeater repeater;
    repeater.configure(25, 600);
    repeater.press(kKeyA, 0.0);
    repeater.release(kKeyB);
    expect(repeater.active(), "releasing another key keeps the repeat running");
    repeater.press(kKeyB, 1.0);
    expect(repeater.code() == kKeyB, "the newest key replaces the repeating one");
    repeater.release(kKeyA);
    expect(repeater.active() && repeater.code() == kKeyB, "the old key's release changes nothing");
    repeater.release(kKeyB);
    expect(!repeater.active(), "releasing the repeating key stops it");
    expect(std::isinf(repeater.next_deadline()), "an idle repeater has no deadline");
    expect(repeater.take_due(1000.0) == 0, "an idle repeater never fires");
}

void check_disabled() {
    KeyRepeater repeater;
    repeater.configure(0, 600); // rate 0 disables repeat per the protocol
    repeater.press(kKeyA, 0.0);
    expect(!repeater.active(), "rate 0 never starts a repeat");
    repeater.configure(25, 600);
    repeater.press(kKeyA, 0.0);
    expect(repeater.active(), "a configured rate starts repeating");
    repeater.configure(0, 600);
    expect(!repeater.active(), "disabling repeat stops the key that was repeating");
    repeater.configure(-5, -5);
    repeater.press(kKeyA, 0.0);
    expect(!repeater.active(), "a negative rate is disabled, not a crash");
}

void check_burst_cap() {
    KeyRepeater repeater;
    repeater.configure(100, 0);
    repeater.press(kKeyA, 0.0);
    expect(repeater.take_due(0.0) == 1, "a zero delay fires immediately");
    // A ten-second stall would owe a thousand repeats; the backlog is dropped.
    expect(repeater.take_due(10.0) == KeyRepeater::kMaxBurst, "a stall is capped to one burst");
    expect(repeater.next_deadline() > 10.0, "the dropped backlog does not fire later");
    expect(repeater.take_due(10.005) == 0, "repeats resume on the normal interval");
    expect(repeater.take_due(10.011) == 1, "and fire one per interval");
    expect(repeater.take_due(std::numeric_limits<double>::quiet_NaN()) == 0, "NaN time is inert");
}

} // namespace

int main() {
    check_delay_then_rate();
    check_release_and_replace();
    check_disabled();
    check_burst_cap();
    if (failures != 0) {
        tessera::testing::err() << "wayland_key_repeat: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "wayland_key_repeat: ok\n";
    return 0;
}
