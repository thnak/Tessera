// SPDX-License-Identifier: MIT
//
// The control-ops and sample-window rows of animation_scale_probe, split out so the probe
// stays inside the source-size limit (the retained-tick update pushed it over). This header is
// included inside the probe's anonymous namespace (animation_scale_probe.cpp), so it shares
// that file's counting guard, timing helpers and builders unqualified; it is not a standalone
// header.

struct ControlRow {
    std::size_t entries = 0;
    std::size_t pause_allocations = 0;
    std::size_t stop_allocations = 0;
    std::size_t restart_allocations = 0;
    double pause_median_us = 0.0;
    double stop_median_us = 0.0;
    double restart_median_us = 0.0;
};

constexpr int kControlRepeats = 10;

// Builds `entries` running opacity animations and returns the id of the last one started -- the
// victim, positioned so a linear scan to reach it is at its longest.
AnimationId build_control_runtime(AnimationRuntime& runtime, std::size_t entries) {
    AnimationId victim = 0;
    for (std::size_t i = 0; i < entries; ++i) {
        AnimationInput input;
        input.target = 4000 + i;
        input.keyframes = opacity_block();
        input.timing = timing(10.0, 1.0, FillMode::None);
        victim = runtime.start(std::move(input));
    }
    return victim;
}

// Each op gets its own freshly built runtime per round (an op mutates the entry list, so rounds
// cannot share one), and its allocation count must agree across rounds, like the tick counts.
template<typename Op>
std::pair<double, std::size_t> measure_control_op(std::size_t entries, Op&& op) {
    std::vector<double> times_us;
    times_us.reserve(static_cast<std::size_t>(kControlRepeats));
    std::size_t allocations = 0;
    for (int round = 0; round < kControlRepeats; ++round) {
        AnimationRuntime runtime;
        const AnimationId victim = build_control_runtime(runtime, entries);
        const std::uint64_t victim_target = 4000 + entries - 1;
        const auto span = timed([&] { op(runtime, victim, victim_target); });
        times_us.push_back(span.first);
        if (round == 0) {
            allocations = span.second;
        } else if (span.second != allocations) {
            fail("unstable control-op allocations", entries, span.second, allocations);
        }
    }
    return {median(times_us), allocations};
}

ControlRow measure_control(std::size_t entries) {
    const auto pause = measure_control_op(
        entries, [](AnimationRuntime& runtime, AnimationId, std::uint64_t target) {
            (void)runtime.pause_target(target);
        });
    const auto stop = measure_control_op(
        entries, [](AnimationRuntime& runtime, AnimationId, std::uint64_t target) {
            (void)runtime.stop_target(target);
        });
    const auto restart =
        measure_control_op(entries, [](AnimationRuntime& runtime, AnimationId id, std::uint64_t) {
            (void)runtime.restart(id);
        });
    return {entries,     pause.second, stop.second,  restart.second,
            pause.first, stop.first,   restart.first};
}

struct WindowRow {
    std::size_t steps = 0;
    double final_value = 0.0;
    std::size_t samples = 0;
};

// The sanity anchor: one 2 s opacity animation ticked 1 s in `steps` equal dt increments must land
// on the single-tick value (progress 0.5); a mismatch past float formatting fails the probe.
WindowRow measure_window(std::size_t steps) {
    AnimationRuntime reference;
    start_opacity(reference, 5000, 2.0, HUGE_VAL, FillMode::None);
    const AnimationTickResult whole = reference.tick(1.0);
    std::string expected_text;
    for (const auto& sample : whole.samples) {
        for (const auto& declaration : sample.declarations) {
            if (declaration.property == "opacity") {
                expected_text = declaration.value;
            }
        }
    }

    AnimationRuntime runtime;
    tessera::runtime::ManualClock clock;
    start_opacity(runtime, 5000, 2.0, HUGE_VAL, FillMode::None);
    const double dt = 1.0 / static_cast<double>(steps);
    // Retained across steps like a steady frame's result; copied out at the end for the read.
    AnimationTickResult last;
    for (std::size_t step = 0; step < steps; ++step) {
        clock.advance(dt);
        runtime.tick_into(last, dt);
    }
    double value = 0.0;
    for (const auto& sample : last.samples) {
        for (const auto& declaration : sample.declarations) {
            if (declaration.property == "opacity") {
                value = std::strtod(declaration.value.c_str(), nullptr);
            }
        }
    }
    const double want = std::strtod(expected_text.c_str(), nullptr);
    if (std::abs(value - want) > 1e-6) {
        std::fprintf(stderr,
                     "animation_scale_probe: sample_window drift at steps=%zu (got %.9f want "
                     "%.9f)\n",
                     steps, value, want);
        std::exit(1);
    }
    return {steps, value, last.samples.size()};
}
