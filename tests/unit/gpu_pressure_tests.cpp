// SPDX-License-Identifier: MIT
//
// GPU memory-pressure signal (docs/specs/heavy-memory-v1.md section 7; ADR-138 section 9.4;
// issue #1790): the RHI allocation-failure seam reaching the detector through the host lifecycle
// sink, the declared-budget threshold over admitted GpuBytes plus RHI DeviceMemoryStats, and
// driver heap budgets as corroboration only.
//
// Determinism: ManualClock, hand-stepped ticks, the null RHI backend with test-supplied memory
// statistics / injected creation failures; no threads, no wall clock.

#include "heavy_memory_test_support.hpp"
#include "tessera/appfw/application.hpp"
#include "tessera/appfw/memory_admission.hpp"
#include "tessera/appfw/pressure_detector.hpp"
#include "tessera/appfw/pressure_registry.hpp"
#include "tessera/appfw/service_runner.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/rendering/image/image_texture_cache.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace heavy_memory_test {

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;
namespace diag = tessera::diagnostics;
namespace rhi = tessera::rendering::rhi;

namespace {

using appfw::HeavyBudget;
using appfw::HeavyBudgetField;
using appfw::PressureDetector;
using appfw::PressureDetectorConfig;
using appfw::PressureLevel;
using appfw::PressureRegistry;
using appfw::PressureSink;
using appfw::ReclaimRung;

struct FakeSink {
    std::string name;
    std::uint64_t live = 0;
    std::uint64_t release = 0;
    std::vector<ReclaimRung> asked_rungs = {};

    [[nodiscard]] std::uint64_t live_bytes() const noexcept {
        return live;
    }
};

PressureSink make_sink(FakeSink& fake) {
    PressureSink sink;
    sink.name = fake.name;
    sink.live_bytes = [&fake] { return fake.live_bytes(); };
    sink.relieve = [&fake](ReclaimRung rung) {
        fake.asked_rungs.push_back(rung);
        const std::uint64_t released = fake.release;
        fake.live -= released <= fake.live ? released : fake.live;
        fake.release = 0;
        return released;
    };
    return sink;
}

tessera::rendering::image::DecodedImage solid_image(std::uint64_t hash) {
    tessera::rendering::image::DecodedImage decoded;
    decoded.width = 2;
    decoded.height = 2;
    decoded.content_hash = hash;
    decoded.rgba.assign(16, 0x7F);
    return decoded;
}

[[nodiscard]] bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

// 1. Allocation-failure seam: a cache's evict-and-retry-once fails -> the RHI device returns the
//    layer-0 failure value -> the host lifecycle sink forwards it -> the detector escalates
//    Critical and emits one diagnostic naming `alloc_failure`.
void alloc_failure_reaches_critical_through_seam() {
    note_case("gpu pressure: RHI allocation failure -> Critical through the host seam");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    FakeSink fake{"ml", 100, 100};
    auto registered = registry.register_sink(make_sink(fake));
    expect(registered.has_value(), "the sink registers");

    diag::Logger logger;
    diag::MemoryLogSink log_sink(16);
    logger.add_sink(log_sink);
    PressureDetector detector(registry, clock, scheduler, nullptr, &logger);

    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    auto* control = tessera::rendering::null::null_device_control(*device);
    expect(control != nullptr, "the null device exposes its test control");

    tessera::rendering::image::ImageTextureCache cache(*device);
    const auto image = solid_image(0xA11CE);
    const tessera::rendering::image::ImageTextureKey key{image.content_hash, 2, 2,
                                                         rhi::TextureFormat::R8G8B8A8Unorm};

    // One failure is recovered by the cache's evict-and-retry-once; no terminal failure is
    // recorded.
    control->set_texture_creation_failures(1);
    const auto recovered = cache.acquire(image, key);
    expect(recovered.has_value(), "the first OOM is recovered by evict-and-retry once");
    expect(cache.stats().oom_retries == 1, "the recovery is counted");
    expect(device->take_allocation_failure() == rhi::AllocationFailure::None,
           "a recovered allocation reports no terminal failure");

    // Two failures exhaust the retry: the cache records the RHI failure value.
    cache.invalidate_all();
    const auto other = solid_image(0xB0B);
    control->set_texture_creation_failures(2);
    const auto failed =
        cache.acquire(other, {other.content_hash, 2, 2, rhi::TextureFormat::R8G8B8A8Unorm});
    expect(!failed.has_value(), "the retry also fails and surfaces upload_failed");
    const rhi::AllocationFailure failure = device->take_allocation_failure();
    expect(failure == rhi::AllocationFailure::RetryExhausted,
           "the RHI device returns the terminal failure value");
    expect(device->take_allocation_failure() == rhi::AllocationFailure::None,
           "taking the failure value clears it");

    // The host forwards the value through the lifecycle sink to the attached detector.
    runtime::CompletionQueue queue{16};
    appfw::ServiceRunner runner(clock, queue, nullptr);
    appfw::Application application(runner);
    (void)application.launch();
    application.tick();
    application.set_pressure_detector(&detector);
    auto sink = application.make_lifecycle_sink();
    sink->on_gpu_allocation_failure(failure);
    detector.tick();
    expect(detector.level() == PressureLevel::Critical,
           "the allocation failure escalates the detector to Critical");
    expect(fake.asked_rungs.size() == 1, "one Critical relieve was issued");
    expect(detector.diagnostics_emitted() == 1, "one diagnostic line emitted");
    if (log_sink.records().size() == 1) {
        const std::string& message = log_sink.records().front().message;
        expect(contains(message, "TESSERA_HEAVY_PRESSURE"), "the stable code rides");
        expect(contains(message, "signal=alloc_failure"), "the source is alloc_failure");
        expect(contains(message, "level=critical"), "the line names Critical");
    }
}

// 2. Declared-budget threshold: admitted services' live GpuBytes + RHI DeviceMemoryStats crossing
//    the configured High ceiling -> High with source `declared_budget`.
void declared_budget_crossing_escalates_high() {
    note_case("gpu pressure: declared GPU budget crossing -> High (declared_budget)");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    FakeSink fake{"ml", 200, 200};
    auto registered = registry.register_sink(make_sink(fake));
    expect(registered.has_value(), "the sink registers");

    appfw::ResourceAdmission admission;
    appfw::MemoryDeclaration declaration;
    declaration.essential_bytes = 64;
    declaration.reclaimable_bytes = 64;
    declaration.transient_peak_bytes = 64;
    declaration.budget = HeavyBudget{.gpu_bytes = 4096};
    auto tracker = appfw::ResourceAdmission::make_tracker(declaration);
    auto token = admission.admit("ml", declaration, tracker.get());
    expect(token.has_value(), "the GPU service admits");
    expect(tracker->reserve(HeavyBudgetField::GpuBytes, 500).has_value(),
           "the service charges 500 live GpuBytes");

    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    auto* control = tessera::rendering::null::null_device_control(*device);
    expect(control != nullptr, "the null device exposes its test control");
    rhi::DeviceMemoryStats stats;
    stats.allocation_bytes = 300;
    control->set_memory_statistics(stats);

    diag::Logger logger;
    diag::MemoryLogSink log_sink(16);
    logger.add_sink(log_sink);
    PressureDetectorConfig config;
    config.gpu_envelope_bytes = 1000;
    config.gpu_high_ceiling_bytes = 800;
    config.cooldown_seconds = 5.0;
    config.deescalation_quiet_seconds = 10.0;
    PressureDetector detector(registry, clock, scheduler, nullptr, &logger, nullptr, config);
    detector.observe_admission(admission);
    detector.note_gpu_memory(device->memory_statistics());

    // 500 admitted + 300 device = 800, exactly at the High ceiling: "over" is strict.
    detector.tick();
    expect(!detector.level().has_value(), "exactly at the ceiling does not escalate");
    expect(detector.gpu_live_bytes() == 800, "the live figure sums GpuBytes and device bytes");
    expect(detector.gpu_ceiling_bytes() == 800, "the ceiling reads the configured High ceiling");

    // One more byte crosses the ceiling -> High.
    expect(tracker->reserve(HeavyBudgetField::GpuBytes, 1).has_value(),
           "the service charges one more GpuByte");
    detector.tick();
    expect(admission.totals().live_gpu_bytes == 501, "admission totals the live GpuBytes");
    expect(detector.level() == PressureLevel::High,
           "crossing the declared budget escalates to High");
    expect(fake.asked_rungs.size() == 1, "one High relieve was issued");
    expect(detector.escalations() == 1, "one escalation counted");
    expect(detector.diagnostics_emitted() == 1, "one diagnostic line emitted");
    if (log_sink.records().size() == 1) {
        const std::string& message = log_sink.records().front().message;
        expect(contains(message, "signal=declared_budget"), "the source is declared_budget");
        expect(contains(message, "level=high"), "the line names High");
    }

    // The persistent over-ceiling condition blocks de-escalation and does not duplicate relieves.
    detector.tick();
    clock.advance(30.0);
    detector.tick();
    expect(detector.level() == PressureLevel::High, "over ceiling keeps High");
    expect(detector.escalations() == 1, "the same crossing is not escalated twice");
}

// 3. Corroboration: a driver heap budget below the declared envelope lowers the effective ceiling
//    but never escalates alone; once live usage crosses the lowered ceiling the threshold fires on
//    its own with source `driver_budget_shrink`.
void driver_budget_shrink_lowers_ceiling_without_escalating() {
    note_case("gpu pressure: driver budget shrink lowers ceiling, no escalation alone");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    FakeSink fake{"ml", 100, 100};
    auto registered = registry.register_sink(make_sink(fake));
    expect(registered.has_value(), "the sink registers");

    appfw::ResourceAdmission admission;
    appfw::MemoryDeclaration declaration;
    declaration.essential_bytes = 64;
    declaration.reclaimable_bytes = 64;
    declaration.transient_peak_bytes = 64;
    declaration.budget = HeavyBudget{.gpu_bytes = 4096};
    auto tracker = appfw::ResourceAdmission::make_tracker(declaration);
    auto token = admission.admit("ml", declaration, tracker.get());
    expect(token.has_value(), "the GPU service admits");
    expect(tracker->reserve(HeavyBudgetField::GpuBytes, 300).has_value(),
           "the service charges 300 live GpuBytes");

    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    auto* control = tessera::rendering::null::null_device_control(*device);
    expect(control != nullptr, "the null device exposes its test control");
    rhi::DeviceMemoryStats stats;
    stats.allocation_bytes = 100;
    stats.heaps.count = 1;
    stats.heaps.driver_reported = true;
    stats.heaps.heaps[0].device_local = true;
    stats.heaps.heaps[0].budget_bytes = 2000; // above the 1000 declared envelope
    control->set_memory_statistics(stats);

    diag::Logger logger;
    diag::MemoryLogSink log_sink(16);
    logger.add_sink(log_sink);
    PressureDetectorConfig config;
    config.gpu_envelope_bytes = 1000;
    config.gpu_high_ceiling_bytes = 900;
    config.cooldown_seconds = 5.0;
    config.deescalation_quiet_seconds = 10.0;
    PressureDetector detector(registry, clock, scheduler, nullptr, &logger, nullptr, config);
    detector.observe_admission(admission);
    detector.note_gpu_memory(device->memory_statistics());
    detector.tick();
    expect(!detector.level().has_value(), "a driver budget above the envelope changes nothing");
    expect(detector.gpu_ceiling_bytes() == 900, "the configured ceiling stays in force");
    expect(detector.gpu_live_bytes() == 400, "300 admitted + 100 device live bytes");

    // Another process takes VRAM: the driver budget drops below the declared envelope (500 < 1000),
    // lowering the ceiling. Shrinking alone still does not escalate because live (400) fits 500.
    stats.heaps.heaps[0].budget_bytes = 500;
    control->set_memory_statistics(stats);
    detector.note_gpu_memory(device->memory_statistics());
    detector.tick();
    expect(detector.gpu_ceiling_bytes() == 500,
           "the effective ceiling lowers to the driver figure");
    expect(!detector.level().has_value(), "driver budget shrink alone does not escalate");
    expect(fake.asked_rungs.empty(), "no relieve for driver data alone");

    // Live usage grows past the lowered ceiling (900 <= base ceiling 900; 900 > 500): the declared
    // threshold check fires on its own, attributed to the driver shrink corroboration.
    stats.allocation_bytes = 600;
    control->set_memory_statistics(stats);
    detector.note_gpu_memory(device->memory_statistics());
    detector.tick();
    expect(detector.gpu_live_bytes() == 900, "the live figure follows the new device sample");
    expect(detector.level() == PressureLevel::High, "crossing the lowered ceiling escalates High");
    expect(fake.asked_rungs.size() == 1, "one High relieve was issued");
    expect(detector.diagnostics_emitted() == 1, "one diagnostic line emitted");
    if (log_sink.records().size() == 1) {
        const std::string& message = log_sink.records().front().message;
        expect(contains(message, "signal=driver_budget_shrink"),
               "the source is driver_budget_shrink");
        expect(contains(message, "level=high"), "the line names High");
    }

    // The driver budget recovering above the envelope restores the configured ceiling.
    stats.heaps.heaps[0].budget_bytes = 2000;
    control->set_memory_statistics(stats);
    detector.note_gpu_memory(device->memory_statistics());
    expect(detector.gpu_ceiling_bytes() == 900, "a recovered driver budget restores the ceiling");
}

} // namespace

void run_gpu_pressure_cases() {
    alloc_failure_reaches_critical_through_seam();
    declared_budget_crossing_escalates_high();
    driver_budget_shrink_lowers_ceiling_without_escalating();
}

} // namespace heavy_memory_test
