// SPDX-License-Identifier: MIT
//
// `ObservablePublisher<T>` (compute-dataflow section 6.2): many publishes coalesce into one
// pending completion, the min-interval gate holds values on a ManualClock, the observable is
// set only from the UI-thread drain, and publishing after stop drops counted.
//
// The "completion handler" here is the queue post the publisher itself makes: draining the
// CompletionQueue runs `drain()` exactly as a RuntimeLoop tick would, so coalescing is proven
// against the real posting path, not a mock of it.

#include "compute_primitives_test_support.hpp"
#include "tessera/appfw/observable_publisher.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <atomic>
#include <thread>

namespace compute_test {

namespace {

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;
namespace ui = tessera::ui;

struct Recorder {
    int calls = 0;
    int last = 0;
    static void observe(void* raw, const int& value) {
        auto* self = static_cast<Recorder*>(raw);
        ++self->calls;
        self->last = value;
    }
};

bool many_publishes_post_one_completion() {
    ui::UpdateScheduler scheduler;
    appfw::Observable<int> observable(scheduler, 0);
    Recorder recorder;
    auto subscription = observable.subscribe(&Recorder::observe, &recorder);

    runtime::ManualClock clock;
    runtime::CompletionQueue queue;
    appfw::ObservablePublisher<int> publisher(observable, queue, clock,
                                              appfw::PublishConfig{.min_interval_seconds = 0.0});

    for (int i = 1; i <= 100; ++i) {
        publisher.publish(i);
    }
    bool ok = true;
    ok = expect(queue.size() == 1, "100 publishes coalesce into exactly one pending completion") &&
         true;
    ok =
        expect(publisher.completions_posted() == 1, "exactly one completion was ever posted") && ok;
    ok = expect(observable.get() == 0 && recorder.calls == 0,
                "nothing reached the observable before the drain (publish never sets)") &&
         ok;

    (void)pump(queue);
    ok = expect(observable.get() == 100, "the drain set the newest value") && ok;
    (void)scheduler.flush();
    ok = expect(recorder.calls == 1 && recorder.last == 100,
                "one coalesced notification carried the final value") &&
         ok;

    // And the next batch posts exactly one again.
    publisher.publish(101);
    publisher.publish(102);
    ok = expect(queue.size() == 1, "the next batch coalesces to one completion again") && ok;
    (void)pump(queue);
    ok = expect(observable.get() == 102, "the second drain set the newest value") && ok;
    (void)subscription;
    return ok;
}

bool min_interval_gates_on_manual_clock() {
    ui::UpdateScheduler scheduler;
    appfw::Observable<int> observable(scheduler, 0);

    runtime::ManualClock clock(100.0);
    runtime::CompletionQueue queue;
    appfw::ObservablePublisher<int> publisher(observable, queue, clock,
                                              appfw::PublishConfig{.min_interval_seconds = 0.25});

    publisher.publish(1);
    (void)pump(queue);
    bool ok = true;
    ok = expect(observable.get() == 1, "the first drain always passes the gate");

    publisher.publish(2);
    (void)pump(queue);
    ok = expect(observable.get() == 1, "a drain inside the interval is held back") && ok;
    ok = expect(!publisher.drain(), "an explicit drain inside the interval reports no publish") &&
         ok;

    clock.advance(0.20);
    ok = expect(!publisher.drain(), "still inside the interval at +0.20s") && ok;
    clock.advance(0.05);
    ok = expect(publisher.drain(), "at +0.25s the held value drains") && ok;
    ok = expect(observable.get() == 2, "and the observable now holds it") && ok;

    // The held value was not lost: it drained exactly once.
    ok = expect(!publisher.drain(), "a second drain finds nothing new") && ok;
    return ok;
}

bool equal_value_drain_reports_no_change() {
    ui::UpdateScheduler scheduler;
    appfw::Observable<int> observable(scheduler, 7);
    Recorder recorder;
    auto subscription = observable.subscribe(&Recorder::observe, &recorder);

    runtime::ManualClock clock;
    runtime::CompletionQueue queue;
    appfw::ObservablePublisher<int> publisher(observable, queue, clock,
                                              appfw::PublishConfig{.min_interval_seconds = 0.0});

    publisher.publish(7); // equal to the current value
    (void)pump(queue);
    bool ok = true;
    ok = expect(observable.version() == 0, "an equal value produces no observable change");
    (void)scheduler.flush();
    ok = expect(recorder.calls == 0, "and no notification") && ok;

    publisher.publish(8);
    (void)pump(queue);
    ok = expect(observable.get() == 8 && observable.version() == 1, "a real change lands once") &&
         ok;
    (void)subscription;
    return ok;
}

bool publish_from_another_thread_only_sets_via_drain() {
    ui::UpdateScheduler scheduler;
    appfw::Observable<int> observable(scheduler, 0);

    runtime::ManualClock clock;
    runtime::CompletionQueue queue;
    appfw::ObservablePublisher<int> publisher(observable, queue, clock,
                                              appfw::PublishConfig{.min_interval_seconds = 0.0});

    std::atomic<bool> producer_done{false};
    std::thread producer([&publisher, &producer_done] {
        for (int i = 1; i <= 1000; ++i) {
            publisher.publish(i);
        }
        producer_done.store(true, std::memory_order_seq_cst);
    });
    producer.join();
    bool ok = true;
    ok = expect(producer_done.load(), "the producer thread finished publishing");

    // The observable must still hold its initial value: the producer thread never set it.
    ok = expect(observable.get() == 0, "the producer thread never touched the observable") && ok;
    ok = expect(queue.size() == 1, "1000 threaded publishes coalesced into one completion") && ok;

    (void)pump(queue);
    ok = expect(observable.get() == 1000, "the UI drain set the newest threaded value") && ok;
    return ok;
}

bool publish_after_stop_drops_and_counts() {
    ui::UpdateScheduler scheduler;
    appfw::Observable<int> observable(scheduler, 0);

    runtime::ManualClock clock;
    runtime::CompletionQueue queue;
    appfw::ObservablePublisher<int> publisher(observable, queue, clock,
                                              appfw::PublishConfig{.min_interval_seconds = 0.0});

    publisher.publish(1);
    (void)pump(queue);
    publisher.stop_publishing();
    bool ok = true;
    ok = expect(publisher.stopped(), "stopped() reports the stop");
    publisher.publish(2);
    publisher.publish(3);
    ok = expect(publisher.after_stop_drops() == 2, "post-stop publishes drop and count") && ok;
    ok = expect(queue.empty(), "post-stop publishes post nothing") && ok;
    (void)pump(queue);
    ok = expect(observable.get() == 1, "the observable kept the last pre-stop value") && ok;
    return ok;
}

} // namespace

int run_observable_publisher_tests() {
    bool ok = many_publishes_post_one_completion();
    ok = expect(min_interval_gates_on_manual_clock(), "min-interval gating on ManualClock") && ok;
    ok = expect(equal_value_drain_reports_no_change(), "equal-value drain is a no-op") && ok;
    ok = expect(publish_from_another_thread_only_sets_via_drain(),
                "threaded publish, UI-only set") &&
         ok;
    ok = expect(publish_after_stop_drops_and_counts(), "post-stop publishes drop") && ok;
    return ok ? 0 : 1;
}

} // namespace compute_test
