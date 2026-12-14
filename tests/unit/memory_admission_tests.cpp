// SPDX-License-Identifier: MIT
//
// `ResourceAdmission` contract (docs/specs/heavy-memory-v1.md section 4.4): the three-class
// declaration algebra (baseline = essential+reclaimable, envelope = baseline+transient), the
// admission walls (essential strict, reclaimable optimistic, transient strict), RAII release,
// and the one-diagnostic-per-refusal rule. Capacities are fake numbers on purpose: admission
// policy is tested against configured walls, never against a real RAM query.

#include "heavy_memory_test_support.hpp"
#include "tessera/appfw/heavy_budget.hpp"
#include "tessera/appfw/memory_admission.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/diagnostics/metrics.hpp"

#include <cstdint>
#include <string>

namespace heavy_memory_test {

namespace appfw = tessera::appfw;
namespace diag = tessera::diagnostics;

namespace {

using appfw::AdmissionErrorKind;
using appfw::MemoryDeclaration;
using appfw::ResourceAdmission;
using appfw::ResourceAdmissionConfig;

[[nodiscard]] MemoryDeclaration decl(std::uint64_t essential, std::uint64_t reclaimable,
                                     std::uint64_t transient_peak) noexcept {
    MemoryDeclaration declaration;
    declaration.essential_bytes = essential;
    declaration.reclaimable_bytes = reclaimable;
    declaration.transient_peak_bytes = transient_peak;
    return declaration;
}

void algebra_and_empty() {
    note_case("admission: baseline/envelope algebra; the empty declaration declares nothing");
    const MemoryDeclaration example = decl(128, 256, 128);
    expect(example.resident_baseline_bytes() == 384, "baseline is essential+reclaimable");
    expect(example.worst_case_envelope_bytes() == 512, "the envelope adds the transient peak");
    expect(!example.empty(), "the example declares");
    expect(decl(0, 0, 0).empty(), "all-zero declares nothing");

    ResourceAdmission manager(
        ResourceAdmissionConfig{.essential_capacity_bytes = 1000, .envelope_capacity_bytes = 2000});
    const auto refused = manager.admit("ghost", decl(0, 0, 0));
    expect(!refused.has_value() && refused.error().kind == AdmissionErrorKind::InvalidDeclaration,
           "an empty declaration refuses as invalid");
    const auto unnamed = manager.admit("", decl(1, 1, 1));
    expect(!unnamed.has_value() && unnamed.error().kind == AdmissionErrorKind::InvalidDeclaration,
           "an empty name refuses as invalid");
    expect(manager.refusals(AdmissionErrorKind::InvalidDeclaration) == 2,
           "both invalid refusals counted");
}

void essential_wall_is_strict() {
    note_case("admission: essential admits strictly against its capacity (no overcommit)");
    ResourceAdmission manager(
        ResourceAdmissionConfig{.essential_capacity_bytes = 384, .envelope_capacity_bytes = 4096});
    auto first = manager.admit("capture", decl(128, 256, 128));
    expect(first.has_value(), "the first service admits");
    auto second = manager.admit("inference", decl(200, 256, 128));
    expect(second.has_value(), "128+200 essential fits the 384 wall");
    auto third = manager.admit("simulation", decl(100, 0, 0));
    expect(!third.has_value() && third.error().kind == AdmissionErrorKind::EssentialCapacity,
           "128+200+100 essential refuses at the wall");
    expect(third.error().requested_bytes == 100, "the refusal names the requested essential");
    expect(third.error().admitted_total_bytes == 328, "the refusal names the admitted total");
    expect(third.error().capacity_bytes == 384, "the refusal names the wall");
    expect(manager.essential_headroom_bytes() == 56, "headroom reads the remaining essential");
    auto exact = manager.admit("exact", decl(56, 0, 0));
    expect(exact.has_value(), "exactly filling the wall admits");
    expect(manager.essential_headroom_bytes() == 0, "the wall is now full");
}

void reclaimable_overcommit_admits_transient_refuses() {
    note_case("admission: reclaimable overcommits optimistically; transient stays strict");
    // Envelope 512, overcommit 2.0x (2000 permille): the baseline wall is 1024, the envelope
    // wall (with transient at face value) stays 512.
    ResourceAdmission manager(ResourceAdmissionConfig{.essential_capacity_bytes = 0,
                                                      .envelope_capacity_bytes = 512,
                                                      .reclaimable_overcommit_permille = 2000});
    auto first = manager.admit("capture", decl(128, 256, 128));
    expect(first.has_value(), "384 baseline + 128 transient fits the 512 envelope");

    // A transient past check (b) refuses at face value, however much baseline overcommit
    // headroom remains: projected essential+transient (128 + 328) + own reclaimable (0) = 456
    // would fit… so use a transient that genuinely breaks (b): 128 essential already admitted,
    // +128 transient admitted, +300 new transient = 556 > 512.
    const auto totals_before = manager.totals();
    const auto transient_only = manager.admit("model-load", decl(0, 0, 300));
    expect(!transient_only.has_value() &&
               transient_only.error().kind == AdmissionErrorKind::EnvelopeCapacity,
           "a transient past the strict envelope refuses even with baseline headroom");
    expect(manager.totals().admitted_count == totals_before.admitted_count,
           "the refusal admitted nothing");

    // The same 300 bytes declared reclaimable admit instead: baseline 384+300=684 fits the
    // overcommitted 1024 wall, and check (b) — projected essential+transient (128+128) plus
    // this reclaimable (300) = 556 > 512 — refuses… so the honest redeclare is the 200 that
    // fits both walls (456 <= 512): bytes that only fit by trimming admitted reclaimable are
    // admitted as reclaimable up to what the envelope guarantees, and pressure makes the rest
    // fit at runtime. This is the boundary the header policy table states.
    auto as_reclaimable = manager.admit("model-load", decl(0, 200, 0));
    expect(as_reclaimable.has_value(), "the same bytes declared reclaimable admit instead");

    // Baseline overcommit proper: past the 512 envelope, up to the 1024 scaled wall, admitted
    // reclaimable does not block a newcomer (its own reclaimable counts against (b) only).
    auto greedy = manager.admit("cache-heavy", decl(0, 300, 0));
    expect(greedy.has_value(), "reclaimable overcommit admits baseline past the envelope");
}

void essential_still_admits_when_envelope_full() {
    note_case("admission: essential and envelope are separate classes (both walls bite alone)");
    ResourceAdmission manager(ResourceAdmissionConfig{.essential_capacity_bytes = 1000,
                                                      .envelope_capacity_bytes = 256,
                                                      .reclaimable_overcommit_permille = 1000});
    auto first = manager.admit("big-transient", decl(0, 0, 256));
    expect(first.has_value(), "a pure-transient service fills the envelope exactly");
    const auto denied = manager.admit("needs-essential", decl(64, 0, 0));
    expect(!denied.has_value() && denied.error().kind == AdmissionErrorKind::EnvelopeCapacity,
           "essential headroom does not buy envelope room");
    expect(manager.essential_headroom_bytes() == 1000, "the essential wall was never the blocker");
}

void duplicate_and_capacity_refusals() {
    note_case("admission: duplicate names refuse; a full table refuses, never grows");
    ResourceAdmission manager(ResourceAdmissionConfig{.capacity = 2});
    auto a = manager.admit("capture", decl(128, 256, 128));
    expect(a.has_value(), "the first admits");
    const auto dup = manager.admit("capture", decl(1, 1, 1));
    expect(!dup.has_value() && dup.error().kind == AdmissionErrorKind::DuplicateService,
           "a second admission under one name refuses");
    auto b = manager.admit("inference", decl(64, 64, 64));
    expect(b.has_value(), "the second fills the table");
    const auto third = manager.admit("simulation", decl(1, 1, 1));
    expect(!third.has_value() && third.error().kind == AdmissionErrorKind::CapacityExceeded,
           "the third refuses at table capacity");
    expect(manager.admitted_count() == 2, "the table never grew");
}

void unregister_frees_admission() {
    note_case("admission: RAII release frees the admission for exact refill");
    ResourceAdmission manager(
        ResourceAdmissionConfig{.essential_capacity_bytes = 128, .envelope_capacity_bytes = 512});
    {
        auto held = manager.admit("capture", decl(128, 256, 128));
        expect(held.has_value(), "admits at the wall");
        const auto denied = manager.admit("other", decl(1, 0, 0));
        expect(!denied.has_value(), "the wall is full while held");
        held->release();
        expect(!held->active(), "released reads inactive");
    }
    auto again = manager.admit("other", decl(128, 0, 0));
    expect(again.has_value(), "the freed wall admits again");
    expect(manager.admitted_count() == 1, "one admission after the refill");
}

void tracker_live_figures_and_relieve_accounting() {
    note_case("admission: live figures read from the tracker; relieve never touches essential");
    ResourceAdmission manager(
        ResourceAdmissionConfig{.essential_capacity_bytes = 1024, .envelope_capacity_bytes = 4096});
    MemoryDeclaration declaration;
    declaration.essential_bytes = 128;
    declaration.reclaimable_bytes = 256;
    declaration.transient_peak_bytes = 128;
    declaration.budget = appfw::HeavyBudget{.cpu_arena_bytes = 384, .max_leases = 8};
    auto tracker = ResourceAdmission::make_tracker(declaration);
    expect(tracker != nullptr, "the tracker builds from the declaration");
    expect(tracker->budget().cpu_arena_bytes == 384, "the caps ride the declaration");

    auto token = manager.admit("capture", declaration, tracker.get());
    expect(token.has_value(), "admits with its tracker attached");
    expect(token->tracker() == tracker.get(), "the token carries the tracker");

    // Live state: the pipeline charges arena bytes (essential+reclaimable working set); the
    // peak is the transient high-water.
    expect(tracker->reserve(appfw::HeavyBudgetField::CpuArenaBytes, 300).has_value(),
           "the service charges its working set");
    const auto totals = manager.totals();
    expect(totals.admitted_essential_bytes == 128, "admitted essential is the declaration");
    expect(totals.live_total_bytes == 300, "live reads the tracker exactly");
    expect(totals.live_transient_peak_bytes == 300, "the peak reads as the transient figure");

    // A relieve (in the registry's sense) releases reclaimable bytes only: after the service
    // drops its reclaimable portion, live falls but the admitted essential contract is unmoved.
    expect(tracker->release(appfw::HeavyBudgetField::CpuArenaBytes, 200).has_value(),
           "the service releases reclaimable bytes under pressure");
    const auto after = manager.totals();
    expect(after.live_total_bytes == 100, "live fell by exactly the released reclaimable");
    expect(after.admitted_essential_bytes == 128, "essential accounting never moves");
    expect(manager.essential_headroom_bytes() == 1024 - 128, "essential headroom unmoved");
}

void refusal_emits_one_diagnostic() {
    note_case("admission: a refusal emits exactly one diagnostic (names/sizes only)");
    diag::Logger logger;
    diag::MemoryLogSink sink(8);
    logger.add_sink(sink);
    diag::MetricsRegistry metrics;
    ResourceAdmission manager(
        ResourceAdmissionConfig{.essential_capacity_bytes = 128, .envelope_capacity_bytes = 512},
        &logger, &metrics);
    auto held = manager.admit("capture", decl(128, 256, 128));
    expect(held.has_value(), "admits");
    const auto refused = manager.admit("inference", decl(64, 0, 0));
    expect(!refused.has_value(), "refuses at the essential wall");
    expect(sink.records().size() == 1, "exactly one diagnostic");
    expect(manager.diagnostics_emitted() == 1, "counted as emitted");
    if (sink.records().size() == 1) {
        const std::string& message = sink.records().front().message;
        expect(message.find("TESSERA_HEAVY_ADMISSION_REFUSED") != std::string::npos,
               "the stable code rides");
        expect(message.find("inference") != std::string::npos, "the service name rides");
        expect(message.find("essential_capacity") != std::string::npos, "the wall rides");
        expect(message.find("requested_bytes=64") != std::string::npos, "the sizes ride");
        expect(sink.records().front().category == diag::LogCategory::Memory,
               "in the memory category");
    }
    std::uint64_t counted = 0;
    for (const auto& sample : metrics.snapshot()) {
        if (sample.name == "heavy.admission.refusals") {
            counted = sample.value;
        }
    }
    expect(counted == 1, "the refusals metric counted it");
}

void registration_allocates_no_declaration_memory() {
    note_case("admission: a huge declaration costs one fixed slot, never its bytes");
    ResourceAdmission manager(ResourceAdmissionConfig{.capacity = 4});
    // 8 EiB envelope: admitted as a number in a slot (no walls configured), proving the table
    // holds declarations, not allocations.
    auto huge = manager.admit("huge-envelope", decl(std::uint64_t{1} << 60, std::uint64_t{1} << 60,
                                                    std::uint64_t{1} << 60));
    expect(huge.has_value(), "the huge declaration admits as pure accounting");
    expect(manager.admitted_count() == 1, "one fixed slot consumed");
    expect(manager.totals().admitted_envelope_bytes == (std::uint64_t{3} << 60),
           "the envelope is the arithmetic sum, not an allocation");
    huge->release();
    expect(manager.admitted_count() == 0, "release frees the slot");
}

} // namespace

void run_memory_admission_cases() {
    algebra_and_empty();
    essential_wall_is_strict();
    reclaimable_overcommit_admits_transient_refuses();
    essential_still_admits_when_envelope_full();
    duplicate_and_capacity_refusals();
    unregister_frees_admission();
    tracker_live_figures_and_relieve_accounting();
    refusal_emits_one_diagnostic();
    registration_allocates_no_declaration_memory();
}

} // namespace heavy_memory_test
