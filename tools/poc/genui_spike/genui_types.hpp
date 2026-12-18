// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Shared vocabulary of the generative-UI spike (ADR-122, issue #1566): the sandbox limits, the one
// diagnostic shape every stage reports, and the per-stage clock. Prototype code under Phase 0 PoC
// rules: it answers the spike's questions (docs/design/genui-spike.md) and is not a shipped API.
namespace tessera::genui_spike {

// The limits the sandbox applies to source it did not write (ADR-122 decision 3). Every default is
// the spike's proposal, not a measured ceiling: the numbers in docs/design/genui-spike.md say what
// a limit costs.
struct SandboxLimits {
    // Source text, checked before anything is parsed. The parser's own cap is 1 MiB; a generated
    // card or form is a few KiB, so 64 KiB leaves a dashboard room and refuses a megabyte of text.
    std::size_t max_source_bytes = 64 * 1024;
    // Token and nesting caps handed to the parser (jsx-subset-v1 section 15).
    std::size_t max_tokens = 20000;
    std::size_t max_nesting_depth = 64;
    std::size_t max_components = 16;
    // The built scene: the preview walk's own ceilings are 4096 nodes and depth 32.
    std::size_t max_scene_nodes = 2048;
    std::size_t max_scene_depth = 32;
    // The handler budget (Evaluator::Budget, ADR-140 section 5): bytes of one stored value,
    // steps of one handler and expression nesting depth. On by default; zero disables a cap.
    std::size_t max_value_bytes = 64 * 1024;
    std::size_t max_handler_steps = 10000;
    std::size_t max_handler_depth = 128;
    // Starts of async effects per instance; a loop that keeps changing its own dependency stops
    // here.
    std::size_t max_effect_runs = 64;
    // Wall time of one compile or one build, checked between stages by the injected clock (the
    // evaluator cannot be interrupted inside a stage, so this bounds the stages, not one stage).
    // Zero disables it, which is what every deterministic test uses.
    std::uint64_t max_stage_ns = 0;
};

// One reason a source produced no tree. `code` is stable (GENUI_*), `detail` carries the front end
// or evaluator code that said no, so a host can show the model the exact message.
struct Diagnostic {
    std::string code;
    std::string stage;
    std::string detail;
};

// A monotonic nanosecond clock the host injects. Null means "do not time", which keeps every test
// free of the wall clock; the benchmark passes std::chrono::steady_clock.
using Clock = std::function<std::uint64_t()>;

// Time spent per stage of one compile or build, in nanoseconds, filled only when a clock is given.
struct StageTimes {
    std::uint64_t parse_ns = 0;
    std::uint64_t analyze_ns = 0;
    std::uint64_t package_parse_ns = 0;
    std::uint64_t package_analyze_ns = 0;
    std::uint64_t lower_ns = 0;
    std::uint64_t identity_ns = 0;
    std::uint64_t build_ns = 0;
    std::uint64_t layout_ns = 0;
    std::size_t package_files = 0;
    std::size_t package_bytes = 0;

    [[nodiscard]] std::uint64_t compile_ns() const noexcept {
        return parse_ns + analyze_ns + package_parse_ns + package_analyze_ns + lower_ns +
               identity_ns;
    }
    [[nodiscard]] std::uint64_t total_ns() const noexcept {
        return compile_ns() + build_ns + layout_ns;
    }
};

} // namespace tessera::genui_spike
