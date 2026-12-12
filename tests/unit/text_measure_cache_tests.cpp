// SPDX-License-Identifier: MIT

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using tessera::ui::text::TextConstraints;
using tessera::ui::text::TextMeasureCache;
using tessera::ui::text::TextMeasurer;
using tessera::ui::text::TextMetrics;
using tessera::ui::text::TextStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "text_measure_cache: " << message << "\n";
    }
    return condition;
}

class CountingMeasurer final : public TextMeasurer {
public:
    TextMetrics measure(std::string_view text, const TextStyle&,
                        const TextConstraints&) const override {
        ++calls;
        return TextMetrics{static_cast<float>(text.size()) * 8.0f, 16.0f, 12.0f, 1};
    }

    mutable std::size_t calls = 0;
};

} // namespace

int main() {
    auto measurer = std::make_shared<CountingMeasurer>();
    TextMeasureCache cache(measurer, 2);
    TextStyle style;
    TextConstraints constraints;

    const TextMetrics first = cache.measure("a", style, constraints);
    if (!expect(first.width == 8.0f, "first metrics") || !expect(cache.size() == 1, "first size") ||
        !expect(measurer->calls == 1, "first call") ||
        !expect(cache.stats().misses == 1, "first miss") ||
        !expect(cache.stats().hits == 0, "first no hit")) {
        return 1;
    }

    const TextMetrics hit = cache.measure("a", style, constraints);
    if (!expect(hit.width == 8.0f, "hit metrics") || !expect(measurer->calls == 1, "hit call") ||
        !expect(cache.stats().hits == 1, "hit count")) {
        return 2;
    }

    cache.measure("b", style, constraints);
    cache.measure("a", style, constraints);
    cache.measure("c", style, constraints);
    if (!expect(cache.size() == 2, "capacity bounded") ||
        !expect(cache.stats().evictions == 1, "lru eviction") ||
        !expect(cache.stats().hits == 2, "two hits") ||
        !expect(cache.stats().misses == 3, "three misses")) {
        return 3;
    }

    const std::size_t calls_before_style = measurer->calls;
    TextStyle larger = style;
    larger.font_size += 1.0f;
    cache.measure("a", larger, constraints);
    if (!expect(measurer->calls == calls_before_style + 1, "style differentiates key")) {
        return 4;
    }

    const std::size_t calls_before_constraints = measurer->calls;
    TextConstraints wider = constraints;
    wider.max_width = 200.0f;
    cache.measure("a", style, wider);
    if (!expect(measurer->calls == calls_before_constraints + 1, "constraints differentiate key")) {
        return 5;
    }

    TextMeasureCache invalidating(measurer, 4);
    invalidating.measure("alpha", style, constraints);
    invalidating.measure("beta", style, constraints);
    if (!expect(invalidating.invalidate("alpha") == 1, "invalidate count") ||
        !expect(invalidating.size() == 1, "invalidate shrinks") ||
        !expect(invalidating.invalidate("missing") == 0, "invalidate miss") ||
        !expect(invalidating.stats().invalidations == 1, "invalidation stat")) {
        return 6;
    }

    // The generation moves on invalidate and clear (even when nothing was removed) and on nothing
    // else, so a holder of a derived result knows when to distrust it.
    const std::uint64_t generation = invalidating.generation();
    invalidating.measure("gamma", style, constraints);
    if (!expect(invalidating.generation() == generation, "measure keeps the generation") ||
        !expect(invalidating.invalidate("missing") == 0 && invalidating.generation() > generation,
                "an invalidate that removed nothing still bumps the generation")) {
        return 6;
    }

    const std::size_t calls_before_refetch = measurer->calls;
    invalidating.measure("alpha", style, constraints);
    if (!expect(measurer->calls == calls_before_refetch + 1, "invalidated refetch")) {
        return 7;
    }

    const std::uint64_t before_clear = invalidating.generation();
    invalidating.clear();
    if (!expect(invalidating.generation() > before_clear, "clear bumps the generation") ||
        !expect(invalidating.size() == 0, "clear size") ||
        !expect(invalidating.stats().hits == 0 && invalidating.stats().misses == 0 &&
                    invalidating.stats().evictions == 0 && invalidating.stats().invalidations == 0,
                "clear stats") ||
        !expect(invalidating.capacity() == 4, "clear capacity")) {
        return 8;
    }

    bool threw = false;
    try {
        TextMeasureCache invalid(measurer, 0);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    if (!expect(threw, "zero capacity rejected")) {
        return 9;
    }

    threw = false;
    try {
        TextMeasureCache invalid(nullptr, 4);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    if (!expect(threw, "null measurer rejected")) {
        return 10;
    }

    // The flat index against a reference LRU: the same hits and misses over many keys, with
    // evictions (probe runs shift on every erase) and invalidations mixed in.
    {
        constexpr std::size_t kCapacity = 37;
        TextMeasureCache stress(std::make_shared<CountingMeasurer>(), kCapacity);
        std::list<int> model; // most recent first
        std::uint32_t state = 12345;
        for (int step = 0; step < 20000; ++step) {
            state = state * 1664525u + 1013904223u;
            const int id = static_cast<int>((state >> 8) % 120);
            const std::string text = "key-" + std::to_string(id);
            if (step % 97 == 0) {
                const std::size_t removed = stress.invalidate(text);
                const auto at = std::find(model.begin(), model.end(), id);
                const bool had = at != model.end();
                if (had) {
                    model.erase(at);
                }
                if (!expect(removed == (had ? 1u : 0u), "stress invalidate count")) {
                    return 11;
                }
                continue;
            }
            const std::size_t hits = stress.stats().hits;
            const TextMetrics metrics = stress.measure(text, style, constraints);
            const auto at = std::find(model.begin(), model.end(), id);
            const bool expected_hit = at != model.end();
            if (expected_hit) {
                model.erase(at);
            }
            model.push_front(id);
            if (model.size() > kCapacity) {
                model.pop_back();
            }
            if (!expect((stress.stats().hits == hits + 1) == expected_hit, "stress hit/miss") ||
                !expect(metrics.width == static_cast<float>(text.size()) * 8.0f,
                        "stress metrics") ||
                !expect(stress.size() == model.size(), "stress size")) {
                return 12;
            }
        }
    }

    // Phase 1 promotion: the process-wide perf registry mirrors this cache's local Stats exactly,
    // one relaxed add per event, so a bench can attribute layout text work without owning a
    // cache instance. Deterministic: deltas between snapshots, never wall time.
    {
        tessera::ui::perf::reset();
        TextMeasureCache promoted(measurer, 2);
        promoted.measure("x", style, constraints);
        promoted.measure("x", style, constraints);
        promoted.measure("y", style, constraints);
        promoted.measure("z", style, constraints);
        const auto promoted_snapshot = tessera::ui::perf::snapshot();
        const auto at = [&promoted_snapshot](tessera::ui::perf::Counter counter) {
            return promoted_snapshot[static_cast<std::size_t>(counter)];
        };
        if (!expect(at(tessera::ui::perf::Counter::TextMeasureMiss) == 3, "registry miss count") ||
            !expect(at(tessera::ui::perf::Counter::TextMeasureHit) == 1, "registry hit count") ||
            !expect(at(tessera::ui::perf::Counter::TextMeasureEvict) == 1,
                    "registry evict count") ||
            !expect(promoted.stats().misses == 3 && promoted.stats().hits == 1 &&
                        promoted.stats().evictions == 1,
                    "the registry mirrors the local stats")) {
            return 13;
        }
    }

    tessera::testing::out() << "text_measure_cache: ok\n";
    return 0;
}
