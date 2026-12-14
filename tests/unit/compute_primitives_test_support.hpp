// SPDX-License-Identifier: MIT
//
// Shared harness for the S1 compute-primitive suites (compute-dataflow sections 4.2/4.3/6.2).
// One binary (`appfw_compute_primitives`), four translation units, one failure counter - the
// same shape as the TaskScope and permission suites, so a failure in any half names itself
// without hiding behind another half's counter.
//
// Determinism rule for this suite, stated once here: threads appear only where the primitive
// under test *is* a thread boundary (ServiceThread itself, the ring and mailbox concurrency
// stress), and every such test synchronizes on atomics / condition variables with bounded
// iteration counts. No test sleeps, reads a wall clock, or seeds randomness from one.

#pragma once

#include "tessera/appfw/task_scope.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <string_view>
#include <thread>

namespace compute_test {

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;

inline int failures = 0;

inline bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "compute_primitives: " << message << "\n";
        ++failures;
    }
    return condition;
}

// Drains `queue` one completion at a time until empty or the budget is spent. Every task
// resume in this suite is a posted completion, so a full drain runs the task graph as far as
// it can go without the test advancing anything else.
inline std::size_t pump(tessera::runtime::CompletionQueue& queue, std::size_t budget = 8192) {
    std::size_t executed = 0;
    while (!queue.empty() && executed < budget) {
        executed += queue.run(1);
    }
    return executed;
}

// Drains until `done()` holds or the budget is spent. The ServiceThread wake helpers post
// asynchronously (a helper thread waits on the core's condition variable), so a single
// drain can legitimately finish before the post lands; polling the queue here is the
// deterministic stand-in for a sleep - bounded, and it only ever waits for work the queue
// itself is about to run.
template<typename Predicate>
inline std::size_t pump_until(tessera::runtime::CompletionQueue& queue, Predicate done,
                              std::size_t budget = 8192) {
    std::size_t executed = 0;
    std::size_t empty_polls = 0;
    while (!done() && executed < budget) {
        const std::size_t ran = queue.run(1);
        if (ran == 0) {
            // Nothing queued this instant; the helper post is the only thing outstanding.
            // Yield and count empty polls separately: the budget bounds real work, the
            // empty-poll bound (far larger) bounds how long the test waits for the helper.
            std::this_thread::yield();
            if (++empty_polls > budget * 64) {
                break;
            }
            continue;
        }
        executed += ran;
    }
    return executed;
}

} // namespace compute_test
