// SPDX-License-Identifier: MIT
//
// The heap trim policy: when to give freed pages back, and when not to.

#include "tessera/testing/err_stream.hpp"
#include "tessera/runtime/heap_trim.hpp"

namespace {

using namespace tessera::runtime;

constexpr std::size_t kMiB = 1024U * 1024U;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "heap_trim: " << message << "\n";
    }
    return condition;
}

bool waits_for_quiet() {
    HeapTrimPolicy policy;
    policy.note_busy(100.0);
    return expect(!policy.should_sample(100.5), "no sample right after a frame") &&
           expect(policy.should_sample(102.5), "a sample once the heap has been quiet") &&
           expect(!policy.should_trim({100 * kMiB, 100 * kMiB}, 101.0), "no trim before quiet");
}

bool needs_a_large_cached_share() {
    HeapTrimPolicy policy;
    policy.note_busy(0.0);
    return expect(!policy.should_trim({200 * kMiB, 10 * kMiB}, 10.0),
                  "a small cache is not worth a trim") &&
           expect(!policy.should_trim({400 * kMiB, 40 * kMiB}, 12.0),
                  "a large cache that is a small share neither") &&
           expect(policy.should_trim({100 * kMiB, 80 * kMiB}, 14.0),
                  "a large share of a large heap trims");
}

bool growth_resets_quiet() {
    HeapTrimPolicy policy;
    policy.note_busy(0.0);
    (void)policy.should_trim({100 * kMiB, 10 * kMiB}, 10.0);
    // The heap grew by 50 MiB between samples: still allocating, so even a big cache waits.
    const bool grew = policy.should_trim({150 * kMiB, 100 * kMiB}, 12.0);
    return expect(!grew, "growth between samples defers the trim") &&
           expect(!policy.should_sample(13.0), "and restarts the quiet period") &&
           expect(policy.should_sample(14.5), "which ends");
}

bool backs_off_while_futile() {
    HeapTrimPolicy policy;
    policy.note_busy(0.0);
    double now = 10.0;
    (void)policy.should_trim({100 * kMiB, 80 * kMiB}, now);
    policy.trimmed(1 * kMiB, now); // gave back almost nothing
    const double first = policy.current_interval();
    bool ok = expect(!policy.should_sample(now + first - 1.0), "no sample inside the interval");
    now += first + 1.0;
    ok = ok && expect(policy.should_trim({100 * kMiB, 80 * kMiB}, now), "trim again after it");
    policy.trimmed(1 * kMiB, now);
    ok = ok && expect(policy.current_interval() == first * 2.0,
                      "the interval doubles while trims are futile");
    now += policy.current_interval() + 1.0;
    ok = ok && expect(policy.should_trim({100 * kMiB, 80 * kMiB}, now),
                      "and trims after the longer wait");
    policy.trimmed(60 * kMiB, now); // worth it
    return ok && expect(policy.current_interval() == 30.0, "a useful trim resets the interval");
}

bool never_exceeds_the_maximum() {
    HeapTrimPolicy policy;
    policy.note_busy(0.0);
    double now = 10.0;
    for (int i = 0; i < 20; ++i) {
        (void)policy.should_trim({100 * kMiB, 80 * kMiB}, now);
        policy.trimmed(0, now);
        now += policy.current_interval() + 1.0;
    }
    return expect(policy.current_interval() <= 600.0, "the backoff is capped");
}

} // namespace

int main() {
    bool ok = true;
    ok = waits_for_quiet() && ok;
    ok = needs_a_large_cached_share() && ok;
    ok = growth_resets_quiet() && ok;
    ok = backs_off_while_futile() && ok;
    ok = never_exceeds_the_maximum() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "heap_trim: ok\n";
    return 0;
}
