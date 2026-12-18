// SPDX-License-Identifier: MIT

#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/text/text_feature_runs.hpp"

#include <algorithm>
#include <deque>
#include <mutex>
#include <vector>

namespace tessera::ui::text {
namespace {

struct Table {
    std::mutex mutex;
    // A deque never moves an element, so a span handed out by resolve stays valid while later
    // tables are interned.
    std::deque<std::vector<TextFeatureRun>> tables;
};

Table& table() {
    static Table instance;
    return instance;
}

} // namespace

TextFeatureRunsId intern_text_feature_runs(std::span<const TextFeatureRun> runs) {
    std::vector<TextFeatureRun> kept;
    kept.reserve(runs.size());
    std::uint32_t previous_end = 0;
    for (const TextFeatureRun& run : runs) {
        if (run.end <= run.begin || run.begin < previous_end) {
            continue;
        }
        kept.push_back(run);
        previous_end = run.end;
    }
    if (kept.empty()) {
        return {};
    }
    Table& shared = table();
    const std::scoped_lock lock(shared.mutex);
    for (std::size_t index = 0; index < shared.tables.size(); ++index) {
        if (shared.tables[index] == kept) {
            return {static_cast<std::uint32_t>(index + 1)};
        }
    }
    if (shared.tables.size() >= kMaxInternedTextFeatureRuns) {
        perf::bump(perf::Counter::TextFeatureRunsInternDropped);
        return {};
    }
    shared.tables.push_back(std::move(kept));
    return {static_cast<std::uint32_t>(shared.tables.size())};
}

std::span<const TextFeatureRun> resolve_text_feature_runs(TextFeatureRunsId id) {
    if (id.value == 0) {
        return {};
    }
    Table& shared = table();
    const std::scoped_lock lock(shared.mutex);
    if (id.value > shared.tables.size()) {
        return {};
    }
    return shared.tables[id.value - 1];
}

TextFeatureRunsId feature_runs_from_spans(std::span<const SpanFontFeatures> spans,
                                          FontFeaturesId base_features) {
    std::vector<TextFeatureRun> runs;
    runs.reserve(spans.size());
    for (const SpanFontFeatures& span : spans) {
        if (span.features == base_features) {
            continue;
        }
        runs.push_back({static_cast<std::uint32_t>(span.begin),
                        static_cast<std::uint32_t>(span.end), span.features});
    }
    return intern_text_feature_runs(runs);
}

FontFeaturesId text_feature_run_features(std::span<const TextFeatureRun> runs, std::size_t offset,
                                         FontFeaturesId fallback) {
    for (const TextFeatureRun& run : runs) {
        if (offset >= run.begin && offset < run.end) {
            return run.features;
        }
    }
    return fallback;
}

} // namespace tessera::ui::text
