// SPDX-License-Identifier: MIT
//
// Frame handles (#1837): pool reuse and release, per-sink drop policy, source pause and the bounded
// image store with its `tessera-image:` names.

#include "tessera/frames/frame_source.hpp"
#include "tessera/frames/image_store.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <thread>

namespace {

namespace frames = tessera::frames;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "frames: " << message << "\n";
        ++failures;
    }
}

constexpr frames::ImageDesc kDesc{4, 2, 0, frames::PixelFormat::Gray8};

frames::ImageHandle make(frames::ImagePool& pool, std::uint64_t sequence) {
    auto writer = pool.acquire(kDesc, {sequence, 0.0, 0});
    if (!writer) {
        return {};
    }
    std::ranges::fill(writer->pixels(), static_cast<std::uint8_t>(sequence));
    return std::move(*writer).publish();
}

void pool_reuses_slots() {
    frames::ImagePool pool(2, 8);
    auto first = make(pool, 1);
    auto second = make(pool, 2);
    expect(first && second && !make(pool, 3), "a full pool refuses");
    expect(!pool.acquire({5, 2, 0, frames::PixelFormat::Gray8}, {}), "an oversized frame");
    const std::uint8_t* const pixels = first.pixels().data();
    auto copy = first;
    first.reset();
    expect(pool.outstanding() == 2, "a copy holds the slot");
    copy.reset();
    expect(pool.outstanding() == 1, "the last reference returns the slot");
    const auto third = make(pool, 3);
    expect(third && third.pixels().data() == pixels, "the slot storage is reused");
}

void borrowed_memory_is_released_once() {
    int released = 0;
    const std::uint8_t pixels[8] = {};
    frames::ImageHandle outlives;
    {
        frames::ImagePool pool(1, 0);
        outlives = pool.borrow(
            kDesc, {}, pixels, [](void* count) noexcept { ++*static_cast<int*>(count); }, &released);
        expect(outlives.pixels().data() == pixels, "borrowing copies nothing");
        expect(!pool.acquire(kDesc, {}), "a borrow-only pool has no storage");
    }
    expect(released == 0, "a handle outlives its pool");
    outlives.reset();
    expect(released == 1, "the last handle gives the memory back");
}

void drop_policy_per_sink() {
    frames::ImagePool pool(4, 8);
    frames::FrameSource source;
    int wakes = 0;
    frames::FrameMailbox latest(
        frames::DropPolicy::LatestWins,
        [](void* count) noexcept { ++*static_cast<int*>(count); }, &wakes);
    frames::FrameMailbox oldest(frames::DropPolicy::KeepOldest);
    expect(source.subscribe(latest) && source.subscribe(oldest), "two sinks");
    expect(!source.subscribe(latest), "a sink subscribes once");
    for (std::uint64_t sequence = 1; sequence <= 3; ++sequence) {
        source.publish(make(pool, sequence));
    }
    expect(wakes == 1, "one wake while a frame waits");
    expect(latest.dropped() == 2 && oldest.dropped() == 2, "each sink counts its drops");
    expect(latest.take().meta().sequence == 3, "latest wins");
    expect(oldest.take().meta().sequence == 1, "keep oldest");
    expect(!latest.take(), "taken once");
    expect(pool.outstanding() == 0, "dropped frames return to the pool");

    source.pause();
    source.publish(make(pool, 4));
    expect(!latest.pending() && source.discarded() == 1, "a paused source delivers nothing");
    source.resume();
    source.unsubscribe(oldest);
    source.publish(make(pool, 5));
    expect(latest.pending() && !oldest.pending(), "unsubscribed");
}

void producer_and_consumer_threads() {
    frames::ImagePool pool(3, 8);
    frames::FrameMailbox mailbox;
    std::uint64_t last = 0;
    bool ordered = true;
    std::thread producer([&] {
        for (std::uint64_t sequence = 1; sequence <= 5000; ++sequence) {
            mailbox.offer(make(pool, sequence)); // an exhausted pool is a dropped frame
        }
    });
    for (int round = 0; round < 5000; ++round) {
        if (const auto frame = mailbox.take()) {
            const std::uint8_t value = static_cast<std::uint8_t>(frame.meta().sequence);
            ordered = ordered && frame.meta().sequence > last && frame.pixels()[7] == value;
            last = frame.meta().sequence;
        }
    }
    producer.join();
    (void)mailbox.take();
    expect(ordered, "frames arrive whole and in order");
    expect(pool.outstanding() == 0, "no slot leaks across threads");
}

void store_is_bounded_and_stale_ids_resolve_to_none() {
    frames::ImagePool pool(8, 8);
    frames::ImageStore store(2, 16);
    const auto first = store.put(make(pool, 1));
    const auto second = store.put(make(pool, 2));
    expect(first && second && store.bytes() == 16, "two entries fill it");
    const auto held = store.resolve(*first);
    const auto third = store.put(make(pool, 3));
    expect(third && store.evicted() == 1, "the oldest unheld entry is evicted");
    expect(!store.resolve(*second) && store.resolve(*first), "the held entry stays");
    const auto pinned = store.resolve(*third);
    expect(!store.put(make(pool, 4)), "everything held: refuse");
    store.release(*first);
    expect(!store.resolve(*first), "released");
    const auto fourth = store.put(make(pool, 4));
    expect(fourth && fourth->index == first->index && fourth->generation != first->generation,
           "a reused entry has a new generation");
    store.release(*first);
    expect(static_cast<bool>(store.resolve(*fourth)), "a stale release does nothing");

    const auto src = frames::format_image_src({41, 3});
    expect(src.view() == "tessera-image:41.3", "the Q9 scheme");
    expect(frames::parse_image_src(src.view()) == frames::ImageId{41, 3}, "round trip");
    for (const char* bad : {"tessera-image:", "tessera-image:4", "tessera-image:4.0",
                            "tessera-image:4.1x", "tessera-image:-1.1", "asset.png",
                            "tessera-image:99999999999.1"}) {
        expect(!frames::parse_image_src(bad), bad);
    }
}

} // namespace

int main() {
    pool_reuses_slots();
    borrowed_memory_is_released_once();
    drop_policy_per_sink();
    producer_and_consumer_threads();
    store_is_bounded_and_stale_ids_resolve_to_none();
    return failures == 0 ? 0 : 1;
}
