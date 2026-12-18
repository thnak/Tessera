// SPDX-License-Identifier: MIT
//
// The leveled memory-pressure hint (docs/specs/os-events-v1.md section 2.5; issue #1789): the
// default Advisory value, the taxonomy field carried through conversion and the synthetic
// injector, and the pure per-platform decodes. Split from `os_event_tests.cpp` to stay inside the
// source-size limit; both TUs link into the one `os_event` executable.

#include "tessera/hal/memory_pressure.hpp"
#include "tessera/hal/os_event.hpp"
#include "tessera/hal/synthetic_events.hpp"
#include "tessera/testing/err_stream.hpp"

namespace {

using namespace tessera;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "os_event: " << message << "\n";
        ++failures;
    }
    return condition;
}

} // namespace

int run_os_event_pressure_checks() {
    using hal::MemoryPressureLevel;
    expect(hal::memory_pressure_level_name(MemoryPressureLevel::Advisory) == "advisory",
           "advisory level name");
    expect(hal::memory_pressure_level_name(MemoryPressureLevel::High) == "high", "high name");
    expect(hal::memory_pressure_level_name(MemoryPressureLevel::Critical) == "critical",
           "critical level name");
    expect(hal::memory_pressure_level_is_known(MemoryPressureLevel::Advisory), "advisory is known");
    expect(hal::memory_pressure_level_is_known(MemoryPressureLevel::Critical), "critical is known");
    expect(hal::memory_pressure_level_is_known(MemoryPressureLevel::Advisory) &&
               !hal::memory_pressure_level_is_known(static_cast<MemoryPressureLevel>(200)),
           "an out-of-range level is unknown");
    expect(hal::memory_pressure_level_name(static_cast<MemoryPressureLevel>(200)) == "unknown",
           "an out-of-range level name is unknown");

    // The taxonomy default: a source that cannot tell reports Advisory.
    hal::OsEvent os_event;
    hal::WindowEvent window_event;
    expect(os_event.level == MemoryPressureLevel::Advisory, "OsEvent level defaults to Advisory");
    expect(window_event.level == MemoryPressureLevel::Advisory,
           "WindowEvent level defaults to Advisory");

    // Android onTrimMemory constants -> level (unknown -> Advisory, never upward).
    expect(hal::android_memory_pressure_level(hal::kAndroidTrimMemoryRunningModerate) ==
               MemoryPressureLevel::Advisory,
           "RUNNING_MODERATE is Advisory");
    expect(hal::android_memory_pressure_level(hal::kAndroidTrimMemoryUiHidden) ==
               MemoryPressureLevel::Advisory,
           "UI_HIDDEN is Advisory");
    expect(hal::android_memory_pressure_level(hal::kAndroidTrimMemoryBackground) ==
               MemoryPressureLevel::Advisory,
           "BACKGROUND is Advisory");
    expect(hal::android_memory_pressure_level(hal::kAndroidTrimMemoryRunningLow) ==
               MemoryPressureLevel::High,
           "RUNNING_LOW is High");
    expect(hal::android_memory_pressure_level(hal::kAndroidTrimMemoryModerate) ==
               MemoryPressureLevel::High,
           "MODERATE is High");
    expect(hal::android_memory_pressure_level(hal::kAndroidTrimMemoryRunningCritical) ==
               MemoryPressureLevel::Critical,
           "RUNNING_CRITICAL is Critical");
    expect(hal::android_memory_pressure_level(hal::kAndroidTrimMemoryComplete) ==
               MemoryPressureLevel::Critical,
           "COMPLETE is Critical");
    expect(hal::android_memory_pressure_level(999) == MemoryPressureLevel::Advisory,
           "an unknown trim level is Advisory");

    // Windows low-memory notification -> High only (it has no finer source).
    expect(!hal::windows_memory_pressure_level(false).has_value(),
           "no Windows notification is no hint");
    expect(hal::windows_memory_pressure_level(true) == MemoryPressureLevel::High,
           "a Windows low-memory notification is High");

    // Apple dispatch flags: WARN -> Advisory, CRITICAL -> Critical, NORMAL/unknown -> no hint.
    expect(!hal::apple_memory_pressure_level(0).has_value(), "no Apple flag is no hint");
    expect(!hal::apple_memory_pressure_level(hal::kAppleMemoryPressureNormal).has_value(),
           "Apple NORMAL is no hint");
    expect(hal::apple_memory_pressure_level(hal::kAppleMemoryPressureWarn) ==
               MemoryPressureLevel::Advisory,
           "Apple WARN is Advisory");
    expect(hal::apple_memory_pressure_level(hal::kAppleMemoryPressureCritical) ==
               MemoryPressureLevel::Critical,
           "Apple CRITICAL is Critical");
    expect(hal::apple_memory_pressure_level(hal::kAppleMemoryPressureWarn |
                                            hal::kAppleMemoryPressureCritical) ==
               MemoryPressureLevel::Critical,
           "Apple CRITICAL wins when both bits are set");
    expect(!hal::apple_memory_pressure_level(0x80U).has_value(),
           "an unknown Apple flag is no hint");

    // Linux PSI: parse /proc/pressure/memory, then map `some`/`full` over thresholds.
    hal::LinuxPsiMemorySample sample;
    const char* psi_text = "some avg10=0.50 avg60=1.00 avg300=2.00 total=12345\n"
                           "full avg10=0.00 avg60=0.25 avg300=1.50 total=678\n";
    expect(hal::parse_psi_memory(psi_text, sample), "the PSI text parses");
    expect(sample.has_some && sample.has_full, "both PSI lines are recorded");
    expect(sample.some_avg10 == 0.50 && sample.some_avg60 == 1.00 && sample.some_avg300 == 2.00,
           "the some averages parse");
    expect(sample.full_avg10 == 0.00 && sample.full_avg60 == 0.25 && sample.full_avg300 == 1.50,
           "the full averages parse");
    expect(!hal::linux_psi_memory_pressure_level(sample).has_value(),
           "a PSI sample below every threshold is no hint");

    // CRLF line endings and a file with only the `some` line are accepted; full stays absent.
    hal::LinuxPsiMemorySample some_only;
    expect(hal::parse_psi_memory("some avg10=1.00 avg60=2.00 avg300=3.00 total=42\r\n", some_only),
           "a CRLF some-only PSI sample parses");
    expect(some_only.has_some && !some_only.has_full, "the absent full line stays absent");
    expect(!hal::linux_psi_memory_pressure_level(some_only).has_value(),
           "some below threshold with no full line is no hint");

    // Threshold crossings: some avg60 -> Advisory, full avg10 -> High, full avg60 -> Critical.
    hal::LinuxPsiMemorySample advisory;
    advisory.has_some = true;
    advisory.some_avg60 = 10.0;
    expect(hal::linux_psi_memory_pressure_level(advisory) == MemoryPressureLevel::Advisory,
           "some avg60 at the threshold is Advisory");

    hal::LinuxPsiMemorySample high;
    high.has_some = true;
    high.some_avg60 = 50.0;
    high.has_full = true;
    high.full_avg10 = 10.0;
    expect(hal::linux_psi_memory_pressure_level(high) == MemoryPressureLevel::High,
           "full avg10 at the threshold is High, above the Advisory some level");

    hal::LinuxPsiMemorySample critical;
    critical.has_full = true;
    critical.full_avg10 = 10.0;
    critical.full_avg60 = 10.0;
    expect(hal::linux_psi_memory_pressure_level(critical) == MemoryPressureLevel::Critical,
           "sustained full avg60 at the threshold is Critical");
    expect(hal::linux_psi_memory_pressure_level(critical, hal::LinuxPsiThresholds{}) ==
               MemoryPressureLevel::Critical,
           "the default thresholds keep the Critical verdict");
    hal::LinuxPsiThresholds disabled;
    disabled.advisory_some_avg60 = 0.0;
    disabled.high_full_avg10 = 0.0;
    disabled.critical_full_avg60 = 0.0;
    expect(!hal::linux_psi_memory_pressure_level(critical, disabled).has_value(),
           "a non-positive threshold disables its rung");

    // Malformed PSI input is refused and leaves the sample untouched.
    hal::LinuxPsiMemorySample untouched;
    untouched.some_avg10 = 7.0;
    expect(!hal::parse_psi_memory("", untouched), "empty PSI text is refused");
    expect(!hal::parse_psi_memory("some avg10=1.00 avg60=2.00 total=3\n", untouched),
           "a missing avg300 is refused");
    expect(!hal::parse_psi_memory("some avg10=1.00 avg60=-2.00 avg300=3.00 total=4\n", untouched),
           "a negative average is refused");
    expect(!hal::parse_psi_memory("some avg10=nan avg60=2.00 avg300=3.00 total=4\n", untouched),
           "a non-finite average is refused");
    expect(!hal::parse_psi_memory("other avg10=1.00 avg60=2.00 avg300=3.00 total=4\n", untouched),
           "an unknown PSI line is refused");
    expect(untouched.some_avg10 == 7.0, "a refused parse leaves the sample untouched");

    // The synthetic injector carries an explicit level and defaults to Advisory.
    hal::SyntheticEventInjector injector;
    expect(injector.push(hal::OsEventType::MemoryPressure, MemoryPressureLevel::High) ==
               hal::InjectStatus::Queued,
           "the injector queues a leveled hint");
    expect(injector.push(hal::OsEventType::MemoryPressure) == hal::InjectStatus::Queued,
           "the injector queues a default hint");
    hal::OsEvent popped;
    expect(injector.pop(popped) && popped.level == MemoryPressureLevel::High,
           "the injected hint keeps its level");
    expect(injector.pop(popped) && popped.level == MemoryPressureLevel::Advisory,
           "the default injected hint is Advisory");
    return failures;
}
