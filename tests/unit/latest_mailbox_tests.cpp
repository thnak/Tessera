// SPDX-License-Identifier: MIT
//
// `LatestMailbox<T>` (compute-dataflow section 4.3): newest-wins, generation counting,
// peek-vs-take consumption semantics, and a bounded concurrent writer/reader loop where every
// observed snapshot must be internally consistent (payload matches its generation stamp).

#include "compute_primitives_test_support.hpp"
#include "tessera/appfw/latest_mailbox.hpp"

#include <atomic>
#include <cstdint>
#include <thread>

namespace compute_test {

namespace {

using tessera::appfw::LatestMailbox;

struct Reading {
    std::uint64_t generation_stamp = 0;
    std::int64_t value = 0;
};

bool fresh_mailbox_has_nothing_new() {
    LatestMailbox<Reading> mailbox(Reading{0, -1});
    typename LatestMailbox<Reading>::Snapshot snapshot{};
    bool ok = true;
    ok = expect(mailbox.generation() == 0, "fresh mailbox is generation 0");
    ok = expect(!mailbox.has_unconsumed(), "fresh mailbox has nothing unconsumed") && ok;
    ok = expect(!mailbox.peek(snapshot), "peek on a fresh mailbox is false") && ok;
    ok = expect(!mailbox.take(snapshot), "take on a fresh mailbox is false") && ok;
    return ok;
}

bool newest_wins_and_generations_count() {
    LatestMailbox<Reading> mailbox;
    typename LatestMailbox<Reading>::Snapshot snapshot{};
    bool ok = true;
    for (std::uint64_t i = 1; i <= 5; ++i) {
        mailbox.publish(Reading{i, static_cast<std::int64_t>(i * 100)});
    }
    ok = expect(mailbox.generation() == 5, "five publishes make generation 5") && ok;
    ok = expect(mailbox.has_unconsumed(), "generation 5 is unconsumed") && ok;
    ok = expect(mailbox.take(snapshot), "take succeeds with a pending value") && ok;
    ok = expect(snapshot.generation == 5 && snapshot.value.value == 500,
                "the reader gets the newest value, generations 1-4 skipped") &&
         ok;
    ok = expect(!mailbox.take(snapshot), "a second take finds nothing new") && ok;
    ok = expect(!mailbox.peek(snapshot), "and peek agrees after the take") && ok;
    return ok;
}

bool peek_does_not_consume_but_repeats_the_same_value() {
    LatestMailbox<Reading> mailbox;
    typename LatestMailbox<Reading>::Snapshot snapshot{};
    mailbox.publish(Reading{1, 42});
    bool ok = true;
    ok = expect(mailbox.peek(snapshot) && snapshot.value.value == 42 && snapshot.generation == 1,
                "first peek sees the value") &&
         true;
    ok = expect(mailbox.peek(snapshot) && snapshot.value.value == 42 && snapshot.generation == 1,
                "second peek repeats it: peek never consumes") &&
         ok;
    ok = expect(mailbox.take(snapshot) && snapshot.value.value == 42, "take still gets it once") &&
         ok;
    ok = expect(!mailbox.peek(snapshot), "peek after take finds nothing new") && ok;
    mailbox.publish(Reading{2, 43});
    ok = expect(mailbox.peek(snapshot) && snapshot.value.value == 43 && snapshot.generation == 2,
                "a new publish re-arms peek") &&
         ok;
    ok =
        expect(mailbox.take(snapshot) && snapshot.value.value == 43, "take consumes the new one") &&
        ok;
    return ok;
}

bool equal_republish_still_advances_generation() {
    // Generation is the mailbox's change signal; equality is the observable's job. Publishing
    // an identical value must still re-arm the slot.
    LatestMailbox<Reading> mailbox;
    typename LatestMailbox<Reading>::Snapshot snapshot{};
    const Reading same{9, 9};
    mailbox.publish(same);
    bool ok = true;
    ok = expect(mailbox.take(snapshot) && snapshot.generation == 1, "first take") && true;
    mailbox.publish(same);
    ok = expect(mailbox.has_unconsumed(), "an equal republish still counts as new") && ok;
    ok = expect(mailbox.take(snapshot) && snapshot.generation == 2,
                "generation advanced on the equal value") &&
         ok;
    return ok;
}

// The payload is stamped from the publish's own counter, so any snapshot whose value disagrees
// with its stamp was torn (part old, part new) - the triple buffer's core promise.
bool concurrent_writer_reader_stays_consistent() {
    constexpr std::uint64_t kPublishes = 200000;
    LatestMailbox<Reading> mailbox(Reading{0, 0});
    std::atomic<bool> writer_done{false};
    std::thread writer([&mailbox, &writer_done] {
        for (std::uint64_t i = 1; i <= kPublishes; ++i) {
            mailbox.publish(Reading{i, static_cast<std::int64_t>(i * 7 + 3)});
        }
        writer_done.store(true, std::memory_order_seq_cst);
    });

    bool ok = true;
    std::uint64_t last_generation = 0;
    typename LatestMailbox<Reading>::Snapshot snapshot{};
    for (;;) {
        if (mailbox.take(snapshot)) {
            ok = expect(snapshot.value.value ==
                            static_cast<std::int64_t>(snapshot.value.generation_stamp * 7 + 3),
                        "snapshot payload matches its stamp: never torn") &&
                 ok;
            ok = expect(snapshot.generation > last_generation, "generations strictly increase") &&
                 ok;
            last_generation = snapshot.generation;
            continue;
        }
        if (writer_done.load(std::memory_order_seq_cst)) {
            break;
        }
    }
    writer.join();

    // One last take must surface the final generation (the loop above may have exited on a
    // take racing the writer's last publish).
    if (mailbox.take(snapshot)) {
        ok = expect(snapshot.value.value ==
                        static_cast<std::int64_t>(snapshot.value.generation_stamp * 7 + 3),
                    "final snapshot consistent") &&
             ok;
        last_generation = snapshot.generation;
    }
    ok = expect(last_generation == kPublishes, "the reader eventually sees the final generation") &&
         ok;
    ok =
        expect(mailbox.generation() == kPublishes, "generation counter equals the publish count") &&
        ok;
    return ok;
}

} // namespace

int run_latest_mailbox_tests() {
    bool ok = fresh_mailbox_has_nothing_new();
    ok = expect(newest_wins_and_generations_count(), "newest wins, generations count") && ok;
    ok = expect(peek_does_not_consume_but_repeats_the_same_value(), "peek does not consume") && ok;
    ok = expect(equal_republish_still_advances_generation(), "equal republish re-arms") && ok;
    ok = expect(concurrent_writer_reader_stays_consistent(), "concurrent writer/reader") && ok;
    return ok ? 0 : 1;
}

} // namespace compute_test
