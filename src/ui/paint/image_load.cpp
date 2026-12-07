// SPDX-License-Identifier: MIT

#include "tessera/ui/paint/image_load.hpp"

#include "tessera/ui/paint/image_source.hpp"

namespace tessera::ui::paint {

namespace {

constexpr std::uint64_t kFnvOffset = 1469598103934665603ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

std::uint64_t mix(std::uint64_t hash, std::string_view text) {
    for (const char c : text) {
        hash = (hash ^ static_cast<std::uint8_t>(c)) * kFnvPrime;
    }
    // A separator so ["ab","c"] and ["a","bc"] differ.
    return (hash ^ 0xFFU) * kFnvPrime;
}

} // namespace

std::uint64_t image_selection_key(const void* sources, std::size_t count, std::string_view chosen) {
    const auto* list = static_cast<const ImageSourceCandidate*>(sources);
    std::uint64_t hash = kFnvOffset;
    for (std::size_t i = 0; i < count; ++i) {
        hash = mix(hash, list[i].src);
    }
    return mix(hash, chosen);
}

void ImageLoadTracker::on_image_load(const ImageLoadReport& report) {
    // A winning index that changes within one selection is still the same load (the chain is
    // deterministic), so only a new selection or a changed outcome re-arms delivery.
    if (has_last_ && last_selection_ == report.selection && last_outcome_ == report.outcome &&
        (report.outcome == ImageLoadOutcome::exhausted || last_index_ == report.source_index)) {
        return;
    }
    has_last_ = true;
    last_selection_ = report.selection;
    last_outcome_ = report.outcome;
    last_index_ = report.source_index;
    if (report.outcome == ImageLoadOutcome::loaded) {
        ++load_count_;
        if (on_load_) {
            on_load_(report.source_index);
        }
    } else {
        ++error_count_;
        if (on_error_) {
            on_error_();
        }
    }
}

} // namespace tessera::ui::paint
