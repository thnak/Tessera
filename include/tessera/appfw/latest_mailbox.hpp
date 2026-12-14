// SPDX-License-Identifier: MIT
//
// `LatestMailbox<T>`: one newest-value slot for a single writer and a single reader
// (compute-dataflow section 4.3, ADR-102 decision 2; slice S1). The writer never blocks and
// never allocates; the reader gets the newest value and skips everything in between. This is
// the "results for the UI" and "parameter snapshot" shape: a 240 fps producer behind a 60 Hz
// consumer costs the consumer nothing, and the values it never sees are not queued anywhere.
//
// Implementation: triple buffer. Three slots have three roles at any instant - the writer's
// private write slot, the published slot holding the newest value, and the reader's private
// slot - and the single atomic index word encodes the published and reader slots, a consumed
// bit, and a generation counter (bits 0-1 published, bits 2-3 reader's, bit 4 consumed,
// bits 5+ generation). The writer keeps its write slot in a writer-local member. Chosen over a
// seqlock because the writer is wait-free (it never retries against the reader; a seqlock
// reader retries) and neither side ever copies a slot the other side may write.
//
// Memory-ordering proof (brief). Publishing is: copy into the writer's private slot, then an
// acq_rel CAS that swaps it into the published role (release orders the copy before any reader
// whose acquire load or CAS observes the new word). Taking is the mirror swap: an acq_rel CAS
// that moves the published slot into the reader's role, after which the reader copies it while
// the writer can only write its own slot. `peek` performs the same claiming swap as `take` but
// leaves the consumed bit clear, then copies its private slot; it remembers the claimed
// generation reader-locally so a repeated peek re-reads its own slot without swapping again.
// The invariant {writer slot, published slot, reader slot} = {0,1,2} is preserved by both
// swaps, so a slot changes owner only through a CAS on the word: the reader finishes copying a
// slot before the claim that hands it to the published role, and the writer's next swap (which
// makes it the write slot) is ordered after that claim by the word's modification order with
// acq_rel on both sides. Every copy is therefore whole, never torn.
//
// Contract:
//   * after construction, exactly one writer thread calls `publish` and one reader thread
//     calls `peek`/`take`; `generation()`/`has_unconsumed()` may be polled from either side;
//   * `T` must be trivially copyable; the initial value is generation 0, already consumed (a
//     mailbox nobody wrote to has nothing new to show, so `take` on a fresh one is false);
//   * `peek` returns the newest value without consuming it; `take` additionally marks the
//     generation consumed, so a UI drain that runs twice for one publish sets the observable
//     once. A new publish always re-arms the slot, even with an equal value - generation is
//     the change signal here, equality is the observable's job (`ObservablePublisher`).

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace tessera::appfw {

template<typename T> class LatestMailbox {
    static_assert(std::is_trivially_copyable_v<T>,
                  "LatestMailbox<T> copies values through plain slots guarded by the index "
                  "word; T must be trivially copyable");

public:
    struct Snapshot {
        T value;
        std::uint64_t generation = 0;
    };

    explicit LatestMailbox(T initial = {}) {
        // Published slot 0 and reader slot 2 both hold the initial value at generation 0,
        // already consumed: nothing is new until the first publish. Writer slot 1 is private.
        slots_[0] = initial;
        slots_[1] = initial;
        slots_[2] = initial;
        index_.store(pack(0, 0, 2, true), std::memory_order_relaxed);
    }

    LatestMailbox(const LatestMailbox&) = delete;
    LatestMailbox& operator=(const LatestMailbox&) = delete;
    LatestMailbox(LatestMailbox&&) = delete;
    LatestMailbox& operator=(LatestMailbox&&) = delete;

    // Writer thread only. Wait-free apart from the bounded CAS loop against the reader's
    // claim, and allocation-free.
    void publish(const T& value) noexcept {
        publish_impl(value);
    }
    void publish(T&& value) noexcept {
        publish_impl(std::move(value));
    }

    // Reader thread only. The newest value and its generation, without consuming it. False
    // when nothing new has been published since the reader last took (or since construction).
    [[nodiscard]] bool peek(Snapshot& out) noexcept {
        for (;;) {
            const std::uint64_t word = index_.load(std::memory_order_acquire);
            if (consumed_bit(word)) {
                return false;
            }
            if (generation_of(word) == read_generation_) {
                // Already claimed into the reader's slot by an earlier peek.
                out.value = slots_[read_slot_];
                out.generation = read_generation_;
                return true;
            }
            const std::uint64_t claimed_slot = published_of(word);
            const std::uint64_t next_word =
                pack(generation_of(word), reader_of(word), claimed_slot, false);
            std::uint64_t expected = word;
            if (index_.compare_exchange_weak(expected, next_word, std::memory_order_acq_rel,
                                             std::memory_order_acquire)) {
                read_slot_ = claimed_slot;
                read_generation_ = generation_of(word);
                out.value = slots_[read_slot_];
                out.generation = read_generation_;
                return true;
            }
        }
    }

    // Reader thread only. Like `peek`, plus marks the generation consumed so the same value is
    // not handed out twice. False when there is nothing unconsumed.
    [[nodiscard]] bool take(Snapshot& out) noexcept {
        for (;;) {
            std::uint64_t word = index_.load(std::memory_order_acquire);
            if (consumed_bit(word)) {
                return false;
            }
            if (generation_of(word) == read_generation_) {
                // The newest value is already in the reader's slot (an earlier peek claimed
                // it); consuming is just setting the bit, and the slot is reader-private, so
                // the copy cannot tear regardless of CAS order.
                out.value = slots_[read_slot_];
                out.generation = read_generation_;
                const std::uint64_t next_word = word | kConsumedBit;
                if (index_.compare_exchange_weak(word, next_word, std::memory_order_acq_rel,
                                                 std::memory_order_acquire)) {
                    return true;
                }
                continue;
            }
            const std::uint64_t claimed_slot = published_of(word);
            const std::uint64_t next_word =
                pack(generation_of(word), reader_of(word), claimed_slot, true);
            if (index_.compare_exchange_weak(word, next_word, std::memory_order_acq_rel,
                                             std::memory_order_acquire)) {
                read_slot_ = claimed_slot;
                read_generation_ = generation_of(word);
                out.value = slots_[read_slot_];
                out.generation = read_generation_;
                return true;
            }
        }
    }

    // The generation of the newest publish (0 before the first). Cheap enough to poll, and the
    // read side's "did anything change" probe.
    [[nodiscard]] std::uint64_t generation() const noexcept {
        return generation_of(index_.load(std::memory_order_acquire));
    }

    // True when the newest generation has not been taken yet.
    [[nodiscard]] bool has_unconsumed() const noexcept {
        return !consumed_bit(index_.load(std::memory_order_acquire));
    }

private:
    static constexpr std::uint64_t kConsumedBit = 1ULL << 4U;

    [[nodiscard]] static std::uint64_t pack(std::uint64_t generation, std::uint64_t published,
                                            std::uint64_t reader, bool consumed) noexcept {
        return (generation << 5U) | (published & 0x3ULL) | ((reader & 0x3ULL) << 2U) |
               (consumed ? kConsumedBit : 0ULL);
    }
    [[nodiscard]] static std::uint64_t published_of(std::uint64_t word) noexcept {
        return word & 0x3ULL;
    }
    [[nodiscard]] static std::uint64_t reader_of(std::uint64_t word) noexcept {
        return (word >> 2U) & 0x3ULL;
    }
    [[nodiscard]] static bool consumed_bit(std::uint64_t word) noexcept {
        return (word & kConsumedBit) != 0;
    }
    [[nodiscard]] static std::uint64_t generation_of(std::uint64_t word) noexcept {
        return word >> 5U;
    }

    template<typename U> void publish_impl(U&& value) noexcept {
        // The write slot is writer-private: the reader can never name it, so this copy is safe
        // before the CAS, and a lost CAS simply rewrites the same slot with the same value.
        slots_[write_slot_] = value;
        for (;;) {
            std::uint64_t word = index_.load(std::memory_order_acquire);
            const std::uint64_t next_word =
                pack(generation_of(word) + 1, write_slot_, reader_of(word), false);
            if (index_.compare_exchange_weak(word, next_word, std::memory_order_acq_rel,
                                             std::memory_order_acquire)) {
                // The retired published slot becomes the next write slot. The reader is not
                // copying it: anything it claimed left this slot for its private role, and
                // anything still published was never copied out from under the writer.
                write_slot_ = published_of(word);
                return;
            }
        }
    }

    std::array<T, 3> slots_{};
    // Pack layout: bits 0-1 published slot, bits 2-3 reader slot, bit 4 consumed, bits 5+
    // generation (see header).
    std::atomic<std::uint64_t> index_{pack(0, 0, 2, true)};
    // Writer thread only: the slot the next publish fills. Starts at 1 (slots 0 and 2 are the
    // initial published and reader slots).
    std::uint64_t write_slot_ = 1;
    // Reader thread only: the claimed slot and the generation it holds. Starts at the initial
    // reader slot and generation 0, matching the constructor's word.
    std::uint64_t read_slot_ = 2;
    std::uint64_t read_generation_ = 0;
};

} // namespace tessera::appfw
