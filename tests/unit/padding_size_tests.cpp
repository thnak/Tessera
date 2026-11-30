// SPDX-License-Identifier: MIT
//
// The internal-padding budget of issue #731. Four types carried padding that a widest-member-first
// order removes; the rest of the issue's padding rows are tail padding that no reorder can remove,
// and they are recorded as accepted in docs/design/performance.md rather than asserted here.
//
// These are `static_assert`s, not runtime checks: a size regression is a build failure, the same
// rule `node.hpp` applies to `kNodeSizeBudget`. The numbers are also pinned as `enforce` rows in
// tests/golden/perf/memory_budget.json, which catches a change on a lane that does not compile this
// test.

#include "tessera/runtime/frame_counters.hpp"
#include "tessera/runtime/frame_pacer.hpp"
#include "tessera/ui/overlay/placement.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cstddef>
#include <iostream>
#include <string>
#include <vector>

namespace runtime = tessera::runtime;
namespace ui = tessera::ui;

namespace {

// Each budget is the measured size with no headroom: these are ABI constants, and the point of the
// row is that a member added without re-checking the order fails the build.
constexpr std::size_t kPaceDecisionBytes = 16;
constexpr std::size_t kAdaptiveQualitySampleBytes = 24;
constexpr std::size_t kOverlayPlacementBytes = 40;
constexpr std::size_t kPaintDataBytes = 232;

// 520 is the size of `PaintData` with a 32-byte `std::string` and a 24-byte `std::vector`. MSVC's
// Debug stdlib (`_ITERATOR_DEBUG_LEVEL != 0`) widens both by one pointer, so the same layout is 544
// there (issue #900, measured: +8 for each of the two strings, `text` and
// `TextDecoration::preedit_text`, and +8 for `spans`). The assert derives the expectation from the
// members that move, as `node.hpp` does for `Node`: a real regression still fails in both
// configurations because it moves the total without moving a string or a vector.
constexpr std::size_t kShippingStringBytes = 32;
constexpr std::size_t kShippingVectorBytes = 24;
constexpr std::size_t kPaintDataStrings = 2;
constexpr std::size_t kPaintDataVectors = 1;
constexpr std::size_t kPaintDataExpected =
    kPaintDataBytes + kPaintDataStrings * (sizeof(std::string) - kShippingStringBytes) +
    kPaintDataVectors * (sizeof(std::vector<int>) - kShippingVectorBytes);

static_assert(sizeof(runtime::PaceDecision) == kPaceDecisionBytes,
              "sizeof(PaceDecision) regressed (issue #731: order members widest-first)");
static_assert(sizeof(runtime::AdaptiveQualitySample) == kAdaptiveQualitySampleBytes,
              "sizeof(AdaptiveQualitySample) regressed (issue #731: order members widest-first)");
static_assert(sizeof(ui::OverlayPlacement) == kOverlayPlacementBytes,
              "sizeof(OverlayPlacement) regressed (issue #731: order members widest-first)");
static_assert(sizeof(ui::PaintData) == kPaintDataExpected,
              "sizeof(PaintData) regressed (issue #731: LinearGradient reordered; 528 -> 520 is "
              "issue #734, the enum base types; 520 -> 232 boxes the gradient and the decoration)");

} // namespace

int main() {
    bool ok = true;
    const auto check = [&ok](const char* name, std::size_t actual, std::size_t budget) {
        if (actual != budget) {
            std::cerr << "padding_size: " << name << "=" << actual << " budget=" << budget << "\n";
            ok = false;
        }
    };
    check("PaceDecision", sizeof(runtime::PaceDecision), kPaceDecisionBytes);
    check("AdaptiveQualitySample", sizeof(runtime::AdaptiveQualitySample),
          kAdaptiveQualitySampleBytes);
    check("OverlayPlacement", sizeof(ui::OverlayPlacement), kOverlayPlacementBytes);
    check("PaintData", sizeof(ui::PaintData), kPaintDataExpected);
    std::cout << "padding_size: PaceDecision=" << sizeof(runtime::PaceDecision)
              << " AdaptiveQualitySample=" << sizeof(runtime::AdaptiveQualitySample)
              << " OverlayPlacement=" << sizeof(ui::OverlayPlacement)
              << " PaintData=" << sizeof(ui::PaintData) << "\n";
    return ok ? 0 : 1;
}
