// SPDX-License-Identifier: MIT
//
// The SensorHub contract suite (docs/specs/sensors-v1.md section 8): latest coalescing, stream
// batching and drop accounting, refcounted start/stop, rate clamping, last-known seeding, the
// Suspended pause and the geolocation permission gate. Deterministic end to end - `ManualClock`
// stamps, `FakeSensorBackend` delivers on the test stack, the `CompletionQueue` and the
// `UpdateScheduler` are drained by hand. No thread, no sleep, no wall clock.

#include "sensor_test_support.hpp"
#include "tessera/appfw/lifecycle.hpp"
#include "tessera/appfw/permission_fake.hpp"
#include "tessera/appfw/permission_service.hpp"
#include "tessera/appfw/sensor_hub.hpp"
#include "tessera/compiler/services/builtin_services.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <cmath>
#include <cstdint>
#include <span>

namespace sensor_test {
namespace {

using appfw::AppState;
using appfw::SensorHub;
using appfw::SensorKind;
namespace runtime = tessera::runtime;
namespace ui = tessera::ui;

struct Recorder {
    std::vector<std::vector<appfw::SensorSample>> batches;
    static void on_batch(void* context, std::span<const appfw::SensorSample> batch) {
        auto* self = static_cast<Recorder*>(context);
        self->batches.emplace_back(batch.begin(), batch.end());
    }
};

struct LatestProbe {
    int notifications = 0;
    std::uint64_t sequence = 0;
    static void on_latest(void* context, const appfw::SensorSample& sample) {
        auto* self = static_cast<LatestProbe*>(context);
        ++self->notifications;
        self->sequence = sample.sequence;
    }
};

// The fixture: a hub over the fake, with the clock, queue and scheduler the test drives by hand.
struct Stack {
    runtime::ManualClock clock;
    ui::UpdateScheduler scheduler;
    appfw::FakeSensorBackend backend{clock};
    // After the scheduler and back end: a queued drain holds the hub impl alive
    // (sensor_hub_sink.hpp), and the impl's observables detach from the scheduler when it finally
    // dies, so the queue has to be destroyed first.
    runtime::CompletionQueue completions;
    appfw::SensorBackendHub hub{backend, completions, scheduler};

    void flush() {
        (void)completions.run(1024);
        (void)scheduler.flush();
    }
    void pump() {
        hub.pump();
        (void)scheduler.flush();
    }
};

void expect(bool condition, std::string_view message) {
    sensor_test::expect(condition, message);
}

void latest_coalesces_to_one_notification_per_drain() {
    note_case("hub latest: N pushes -> 1 notification per drain, newest value");
    Stack stack;
    stack.hub.start(SensorKind::Gyroscope, 50.0);
    expect(stack.backend.is_running(SensorKind::Gyroscope), "start runs the kind");
    LatestProbe probe;
    auto sub = stack.hub.latest(SensorKind::Gyroscope).subscribe(&LatestProbe::on_latest, &probe);
    for (int index = 0; index < 5; ++index) {
        stack.clock.advance(0.02);
        (void)stack.backend.push_sample(appfw::SensorSample::make_vec3(
            SensorKind::Gyroscope, 0.0, 1.0F, static_cast<float>(index), 3.0F));
    }
    // Pushed, not yet drained: the observable still holds the seed value.
    expect(stack.hub.latest(SensorKind::Gyroscope).get().sequence == 0,
           "no observable write before the drain");
    stack.pump();
    expect(probe.notifications == 1, "five samples coalesce into one notification");
    expect(probe.sequence == 5, "the notification carries the newest sample");
    const auto latest = stack.hub.latest_value(SensorKind::Gyroscope);
    expect(latest.has_value() && latest->sequence == 5 && latest->vec3[1] == 4.0F,
           "the retained latest agrees");
    stack.pump();
    (void)stack.scheduler.flush();
    expect(probe.notifications == 1, "an empty drain notifies nobody");
}

void stream_batches_in_order_with_continuous_sequences() {
    note_case("hub stream: batches in order, sequences continuous");
    Stack stack;
    Recorder recorder;
    auto sub =
        stack.hub.subscribe_stream(SensorKind::Accelerometer, &Recorder::on_batch, &recorder);
    expect(sub.active(), "the subscription is live");
    expect(stack.backend.is_running(SensorKind::Accelerometer),
           "the first stream subscriber starts the kind");
    for (int index = 0; index < 3; ++index) {
        (void)stack.backend.push_sample(appfw::SensorSample::make_vec3(
            SensorKind::Accelerometer, 0.0, static_cast<float>(index), 0.0F, 0.0F));
    }
    stack.pump();
    expect(recorder.batches.size() == 1 && recorder.batches[0].size() == 3,
           "one drain is one batch of three");
    bool ordered = recorder.batches.size() == 1;
    for (std::size_t index = 0; ordered && index < recorder.batches[0].size(); ++index) {
        ordered = recorder.batches[0][index].sequence == index + 1 &&
                  recorder.batches[0][index].vec3[0] == static_cast<float>(index);
    }
    expect(ordered, "arrival order with producer sequences 1,2,3");
    expect(stack.hub.accepted(SensorKind::Accelerometer).get() == 3, "accepted counts deliveries");
}

void flood_drops_oldest_and_counts() {
    note_case("hub flood: drop-oldest with counter, newest kept");
    Stack stack;
    Recorder recorder;
    auto sub = stack.hub.subscribe_stream(SensorKind::Magnetometer, &Recorder::on_batch, &recorder);
    constexpr int kPushes = 300; // ring holds 256
    for (int index = 0; index < kPushes; ++index) {
        (void)stack.backend.push_sample(appfw::SensorSample::make_vec3(
            SensorKind::Magnetometer, 0.0, static_cast<float>(index), 0.0F, 0.0F));
    }
    stack.pump();
    expect(stack.hub.dropped(SensorKind::Magnetometer).get() == kPushes - 256,
           "44 samples overwritten, counted");
    expect(stack.hub.dropped_total().get() == kPushes - 256, "the total mirrors the kind");
    expect(recorder.batches.size() == 1 && recorder.batches[0].size() == 256,
           "the retained window is one batch");
    expect(!recorder.batches.empty() && !recorder.batches[0].empty() &&
               recorder.batches[0].front().sequence == 45 &&
               recorder.batches[0].back().sequence == 300,
           "sequences 45..300: the gap is exactly the drop count");
    const auto latest = stack.hub.latest_value(SensorKind::Magnetometer);
    expect(latest.has_value() && latest->sequence == 300, "the newest sample is kept");
}

void refcount_starts_once_and_stops_on_last_release() {
    note_case("hub refcount: start on first need, stop on last release");
    Stack stack;
    Recorder first;
    Recorder second;
    auto sub_a = stack.hub.subscribe_stream(SensorKind::Orientation, &Recorder::on_batch, &first);
    auto sub_b = stack.hub.subscribe_stream(SensorKind::Orientation, &Recorder::on_batch, &second);
    expect(stack.backend.starts_for(SensorKind::Orientation) == 1,
           "two subscribers, one back-end start");
    sub_a.unsubscribe();
    expect(stack.backend.is_running(SensorKind::Orientation) &&
               stack.backend.stops_for(SensorKind::Orientation) == 0,
           "one subscriber left: still running");
    sub_b.unsubscribe();
    expect(!stack.backend.is_running(SensorKind::Orientation) &&
               stack.backend.stops_for(SensorKind::Orientation) == 1,
           "last release stops the kind");
    // An explicit hold shares the same need: start() then stop() around a live stream.
    auto sub_c = stack.hub.subscribe_stream(SensorKind::Orientation, &Recorder::on_batch, &first);
    stack.hub.start(SensorKind::Orientation, 30.0);
    expect(stack.backend.starts_for(SensorKind::Orientation) == 2,
           "explicit start while streaming does not restart");
    stack.hub.stop(SensorKind::Orientation);
    expect(stack.backend.is_running(SensorKind::Orientation),
           "stop() releases its hold, the stream keeps it running");
    sub_c.unsubscribe();
    expect(!stack.backend.is_running(SensorKind::Orientation), "stream release stops it");
    // A bare explicit hold alone.
    stack.hub.start(SensorKind::Orientation, 30.0);
    expect(stack.backend.is_running(SensorKind::Orientation), "explicit hold starts it");
    stack.hub.stop(SensorKind::Orientation);
    expect(!stack.backend.is_running(SensorKind::Orientation), "explicit stop stops it");
}

void granted_rate_clamping_is_visible() {
    note_case("hub rate: granted (clamped) rate is the observable answer");
    Stack stack;
    stack.backend.set_max_rate(SensorKind::Gyroscope, 100.0);
    stack.hub.start(SensorKind::Gyroscope, 250.0);
    expect(stack.hub.is_running(SensorKind::Gyroscope), "running after the ask");
    expect(stack.hub.granted_rate(SensorKind::Gyroscope) == 100.0,
           "250 asked, 100 granted (clamp-down)");
    expect(stack.backend.granted_rate(SensorKind::Gyroscope) == 100.0, "the back end agrees");
    expect(stack.hub.state(SensorKind::Gyroscope).get() == "running", "state cell says running");
    expect(stack.hub.error().get().empty(), "clamp-down is not an error");
    stack.hub.start(SensorKind::Gyroscope, 0.0);
    expect(stack.hub.error().get() == "gyroscope:invalid-rate",
           "an invalid rate is refused into the error cell");
    expect(stack.hub.granted_rate(SensorKind::Gyroscope) == 100.0,
           "the refusal leaves the running kind alone");
}

void unsupported_kind_never_reaches_the_backend() {
    note_case("hub unsupported: refused into the error cell, no back-end start");
    Stack stack;
    stack.backend.set_supported(SensorKind::Magnetometer, false);
    stack.hub.refresh_capabilities();
    stack.hub.start(SensorKind::Magnetometer, 50.0);
    expect(stack.backend.starts_for(SensorKind::Magnetometer) == 0,
           "capability honesty: the hub never calls start");
    expect(stack.hub.error().get() == "magnetometer:unsupported", "refusal names the token");
    expect(stack.hub.state(SensorKind::Magnetometer).get() == "unsupported",
           "state cell says unsupported");
    expect(!stack.hub.supports(SensorKind::Magnetometer), "supports() agrees");
}

void last_known_seeds_latest_and_geo_scalars() {
    note_case("hub last-known: seeds latest and the geolocation scalars before a live sample");
    Stack stack;
    appfw::GeoPosition geo = sample_geo();
    stack.backend.set_last_known(SensorKind::Geolocation, appfw::SensorSample::make_geo(0.0, geo));
    stack.hub.request_fix();
    expect(stack.hub.has_fix().get(), "the seeded fix counts as a fix");
    expect(stack.hub.latitude().get() == geo.latitude_deg &&
               stack.hub.longitude().get() == geo.longitude_deg,
           "latitude/longitude scalars carry the fix");
    expect(stack.hub.altitude().get() == 11.0 && stack.hub.heading().get() == 90.0 &&
               stack.hub.speed().get() == 1.4 && stack.hub.accuracy().get() == 5.0,
           "the optional scalars carry their values");
    expect(stack.hub.geolocation().get() == geo, "the typed cell carries the fix");
    const auto latest = stack.hub.latest_value(SensorKind::Geolocation);
    expect(latest.has_value() && latest->geo == geo, "the retained latest is seeded");
    // The one-shot started the back end; with no live subscriber it stops after seeding... the
    // request_fix start is pending until a live fix or a drain settles it, so assert only that
    // the seeded values survive the settle.
    (void)stack.backend.push_geo(geo);
    stack.pump();
    expect(stack.hub.state(SensorKind::Geolocation).get() == "idle",
           "the one-shot stops after its fix when nothing else needs the kind");
    expect(stack.hub.latest_value(SensorKind::Geolocation).has_value(),
           "latest is retained across the stop");
}

void suspended_pauses_and_resume_restarts_only_subscribed_kinds() {
    note_case("hub lifecycle: Suspended pauses, resume restarts only the still-needed");
    Stack stack;
    Recorder recorder;
    auto sub = stack.hub.subscribe_stream(SensorKind::Gyroscope, &Recorder::on_batch, &recorder);
    stack.hub.start(SensorKind::Accelerometer, 50.0);
    (void)stack.backend.push_sample(
        appfw::SensorSample::make_vec3(SensorKind::Gyroscope, 0.0, 1.0F, 2.0F, 3.0F));
    stack.pump();
    expect(stack.hub.latest_value(SensorKind::Gyroscope).has_value(), "a sample before suspension");
    stack.hub.on_app_state(AppState::Suspended);
    expect(!stack.backend.is_running(SensorKind::Gyroscope) &&
               !stack.backend.is_running(SensorKind::Accelerometer),
           "Suspended stops every running kind");
    expect(stack.hub.state(SensorKind::Gyroscope).get() == "paused", "paused while suspended");
    expect(stack.hub.latest_value(SensorKind::Gyroscope).has_value(),
           "latest is retained across the pause");
    stack.hub.on_app_state(AppState::Active);
    expect(stack.backend.is_running(SensorKind::Gyroscope) &&
               stack.backend.is_running(SensorKind::Accelerometer),
           "resume restarts both still-needed kinds");
    // Release the stream during a second suspension: resume must not restart it.
    stack.hub.on_app_state(AppState::Suspended);
    sub.unsubscribe();
    expect(stack.hub.state(SensorKind::Gyroscope).get() == "paused",
           "still paused (explicit state until resume)");
    stack.hub.on_app_state(AppState::Active);
    expect(!stack.backend.is_running(SensorKind::Gyroscope),
           "an unsubscribed kind does not restart");
    expect(stack.backend.is_running(SensorKind::Accelerometer), "the explicit hold still restarts");
}

void permission_gate_refuses_geolocation_without_a_backend_call() {
    note_case("hub permission: a denied Location refuses geolocation before any back-end call");
    runtime::ManualClock clock;
    ui::UpdateScheduler scheduler;
    appfw::FakeSensorBackend backend{clock};
    runtime::CompletionQueue completions; // destroyed first: see Stack
    appfw::FakePermissionBackend permission_backend{completions, clock};
    appfw::PermissionService permissions(
        appfw::PermissionConfig{.declared = appfw::permission_mask(appfw::Permission::Location)},
        permission_backend, completions, scheduler);
    permission_backend.set_state(appfw::Permission::Location, appfw::PermissionState::Denied);
    appfw::SensorBackendHub hub{backend, completions, scheduler, {}, &permissions};
    hub.start(SensorKind::Geolocation, 1.0);
    expect(backend.starts_for(SensorKind::Geolocation) == 0,
           "denied: the back end is never called");
    expect(hub.error().get() == "geolocation:permission-denied", "the refusal names the gate");
    expect(hub.state(SensorKind::Geolocation).get() == "permission-denied",
           "state cell says permission-denied");
    hub.request_fix();
    expect(backend.starts_for(SensorKind::Geolocation) == 0, "the one-shot is gated the same way");
    permission_backend.set_state(appfw::Permission::Location, appfw::PermissionState::Granted);
    hub.request_fix();
    expect(backend.starts_for(SensorKind::Geolocation) == 1,
           "granted: the one-shot reaches the back end");
    (void)backend.push_geo(sample_geo());
    hub.pump();
    expect(hub.has_fix().get(), "the granted fix lands");
}

void mid_stream_error_surfaces_on_the_ui_thread() {
    note_case("hub error: on_error lands in the error cell via the drain, never inline");
    Stack stack;
    stack.hub.start(SensorKind::Accelerometer, 50.0);
    stack.backend.fail_running(SensorKind::Accelerometer,
                               {.kind = appfw::SensorErrorKind::Unavailable, .detail = "gone"});
    expect(stack.hub.error().get().empty(), "nothing surfaces before the drain");
    stack.flush();
    expect(stack.hub.error().get() == "accelerometer:gone", "the error cell carries the token");
    expect(stack.hub.state(SensorKind::Accelerometer).get() == "error", "state cell says error");
    expect(!stack.hub.is_running(SensorKind::Accelerometer), "the kind is no longer running");
}

void unsubscribe_during_a_batch_is_safe() {
    note_case("hub stream: unsubscribing inside a callback is safe");
    Stack stack;
    Recorder recorder;
    SensorHub::StreamSubscription self;
    struct SelfReleaser {
        SensorHub::StreamSubscription* slot = nullptr;
        Recorder* recorder = nullptr;
        int calls = 0;
    };
    SelfReleaser releaser{&self, &recorder, 0};
    auto callback = [](void* context, std::span<const appfw::SensorSample> batch) {
        auto* self_releaser = static_cast<SelfReleaser*>(context);
        ++self_releaser->calls;
        self_releaser->recorder->batches.emplace_back(batch.begin(), batch.end());
        self_releaser->slot->unsubscribe();
    };
    self = stack.hub.subscribe_stream(SensorKind::Gyroscope, callback, &releaser);
    expect(stack.backend.is_running(SensorKind::Gyroscope), "running before the batch");
    (void)stack.backend.push_sample(
        appfw::SensorSample::make_vec3(SensorKind::Gyroscope, 0.0, 1.0F, 0.0F, 0.0F));
    stack.pump();
    expect(releaser.calls == 1 && recorder.batches.size() == 1,
           "the self-releasing callback ran once");
    expect(!self.active(), "the subscription released itself");
    expect(!stack.backend.is_running(SensorKind::Gyroscope),
           "the last need went away mid-batch: the kind stopped");
    (void)stack.backend.push_sample(
        appfw::SensorSample::make_vec3(SensorKind::Gyroscope, 0.0, 2.0F, 0.0F, 0.0F));
    stack.pump();
    expect(releaser.calls == 1, "no delivery after release");
}

void string_overloads_parse_kind_names() {
    note_case("hub TSX spellings: string kinds parse, unknown names refuse into error()");
    Stack stack;
    stack.hub.start("gyroscope", 25.0);
    expect(stack.hub.is_running(SensorKind::Gyroscope), "the string start runs the kind");
    expect(stack.hub.state("gyroscope").get() == "running", "the keyed state agrees");
    stack.hub.start("barometer", 25.0);
    expect(stack.hub.error().get() == "unknown-kind", "an unknown kind is refused by name");
    stack.hub.stop("gyroscope");
    expect(!stack.hub.is_running(SensorKind::Gyroscope), "the string stop releases the hold");
}

void completion_queue_path_drains_without_pump() {
    note_case("hub wake: the completion (not pump) applies the latest");
    Stack stack;
    stack.hub.start(SensorKind::Gyroscope, 50.0);
    (void)stack.backend.push_sample(
        appfw::SensorSample::make_vec3(SensorKind::Gyroscope, 0.0, 7.0F, 0.0F, 0.0F));
    expect(stack.hub.latest(SensorKind::Gyroscope).get().sequence == 0,
           "nothing applied before the queue runs");
    stack.flush();
    expect(stack.hub.latest(SensorKind::Gyroscope).get().sequence == 1,
           "the queued completion applied it");
}

void builtin_manifest_registers_the_scalar_set() {
    note_case("builtin: SensorHub registers scalars, verbs and the keyed state");
    namespace svc = tessera::compiler::services;
    const svc::ManifestService* service = svc::find_builtin_service("SensorHub");
    expect(service != nullptr, "find_builtin_service resolves SensorHub");
    if (service == nullptr) {
        return;
    }
    expect(service->id == "tessera.sensors" && service->cpp_type == "tessera::appfw::SensorHub" &&
               service->header == "tessera/appfw/sensor_hub.hpp",
           "the manifest identity matches sensor_hub.hpp");
    expect(service->find_method("start") != nullptr && service->find_method("stop") != nullptr &&
               service->find_method("request_fix") != nullptr,
           "start/stop/request_fix are registered");
    const auto* start = service->find_method("start");
    expect(start != nullptr && start->params.size() == 2 && start->params[0].type == "string" &&
               start->params[1].type == "double",
           "start(kind: string, rate_hz: double)");
    expect(service->find_observable("latitude") != nullptr &&
               service->find_observable("latitude")->type == "double" &&
               service->find_observable("longitude")->type == "double" &&
               service->find_observable("accuracy")->type == "double" &&
               service->find_observable("heading")->type == "double" &&
               service->find_observable("speed")->type == "double" &&
               service->find_observable("has_fix") != nullptr &&
               service->find_observable("error") != nullptr &&
               service->find_observable("dropped_total") != nullptr &&
               service->find_observable("dropped_total")->type == "int",
           "the geo scalars, has_fix, error and dropped_total are registered");
    const auto* state = service->find_observable("state");
    expect(state != nullptr && state->keyed && state->type == "string",
           "state is the keyed per-kind word");
    expect(service->find_observable("latest") == nullptr,
           "Observable<SensorSample> does not bind in TSX (by design)");
}

} // namespace
} // namespace sensor_test

namespace sensor_test {
void run_sensor_hub_cases() {
    latest_coalesces_to_one_notification_per_drain();
    stream_batches_in_order_with_continuous_sequences();
    flood_drops_oldest_and_counts();
    refcount_starts_once_and_stops_on_last_release();
    granted_rate_clamping_is_visible();
    unsupported_kind_never_reaches_the_backend();
    last_known_seeds_latest_and_geo_scalars();
    suspended_pauses_and_resume_restarts_only_subscribed_kinds();
    permission_gate_refuses_geolocation_without_a_backend_call();
    mid_stream_error_surfaces_on_the_ui_thread();
    unsubscribe_during_a_batch_is_safe();
    string_overloads_parse_kind_names();
    completion_queue_path_drains_without_pump();
    builtin_manifest_registers_the_scalar_set();
}
} // namespace sensor_test
