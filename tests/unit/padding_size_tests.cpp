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
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/overlay/placement.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cstddef>
#include <cstdint>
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

// The expectation is the struct's size with the two inline standard-library members it carries on
// a 64-bit target (a 32-byte `std::string` and a 24-byte `std::vector`), plus whatever those two
// measure on this toolchain. It is derived from the members that actually move, as `node.hpp` does
// for `Node`: a real 8-byte regression still fails in every configuration because it moves the
// total without moving a string or a vector. Only `text` and `spans` are inline containers: the
// gradient and the decoration are `BoxedOptional` (one pointer each), so
// `TextDecoration::preedit_text` - itself a `std::string` - is on the heap and does NOT move
// `sizeof(PaintData)`; the earlier "two strings" count predated that boxing.
//
// The 64-bit member sizes differ per stdlib, and this is the portability fix: the baseline used to
// assume the libstdc++/MSVC Release sizes, so libc++ (Apple) failed with no regression. Measured
// on 64-bit: libstdc++ string 32 / vector 24 gives 232; libc++ string 24 / vector 24 gives 224
// (the assert as written fires there because the string is 8 narrower); MSVC Debug
// (`_ITERATOR_DEBUG_LEVEL != 0`) string 40 / vector 32 gives 248. The deltas are signed so the
// libc++ subtraction is the actual -8 it is, not a size_t wrap. Keying on the measured member
// sizes rather than on a `#if defined(_LIBCPP_VERSION)` constant keeps the check exact if a stdlib
// changes again.
#if INTPTR_MAX == INT64_MAX
constexpr std::size_t kPaintDataBase64 = 56;
constexpr std::size_t kShippingStringBytes64 = 32;
constexpr std::size_t kShippingVectorBytes64 = 24;
constexpr std::ptrdiff_t kPaintDataStrings = 1;
// `spans` moved out of the core (PaintDataTextBlock), so no vector is inline any more.
constexpr std::ptrdiff_t kPaintDataVectors = 0;
constexpr std::size_t kPaintDataExpected = static_cast<std::size_t>(
    static_cast<std::ptrdiff_t>(kPaintDataBase64) +
    kPaintDataStrings * (static_cast<std::ptrdiff_t>(sizeof(std::string)) -
                         static_cast<std::ptrdiff_t>(kShippingStringBytes64)) +
    kPaintDataVectors * (static_cast<std::ptrdiff_t>(sizeof(std::vector<ui::PaintSpan>)) -
                         static_cast<std::ptrdiff_t>(kShippingVectorBytes64)));
#endif

static_assert(sizeof(runtime::PaceDecision) == kPaceDecisionBytes,
              "sizeof(PaceDecision) regressed (issue #731: order members widest-first)");
static_assert(sizeof(runtime::AdaptiveQualitySample) == kAdaptiveQualitySampleBytes,
              "sizeof(AdaptiveQualitySample) regressed (issue #731: order members widest-first)");
static_assert(sizeof(ui::OverlayPlacement) == kOverlayPlacementBytes,
              "sizeof(OverlayPlacement) regressed (issue #731: order members widest-first)");
// 64-bit only, like node.hpp's equivalent: the baseline and the delta are measured 64-bit layouts,
// and on a 32-bit target (wasm32) the pointers inside the moving members shrink too, so the
// members-only delta no longer equals the change in the total.
#if INTPTR_MAX == INT64_MAX
static_assert(
    sizeof(ui::PaintData) == kPaintDataExpected,
    "sizeof(PaintData) regressed (issue #731: LinearGradient reordered; 528 -> 520 is "
    "issue #734, the enum base types; 520 -> 232 boxes the gradient and the decoration; "
    "232 -> 240 boxes the responsive image sources (#1299); 240 -> 56 moves the text style, spans, "
    "vector, image, decoration and gradient behind two lazily allocated blocks)");
#endif

} // namespace

int main() {
    bool ok = true;
    const auto check = [&ok](const char* name, std::size_t actual, std::size_t budget) {
        if (actual != budget) {
            tessera::testing::err()
                << "padding_size: " << name << "=" << actual << " budget=" << budget << "\n";
            ok = false;
        }
    };
    check("PaceDecision", sizeof(runtime::PaceDecision), kPaceDecisionBytes);
    check("AdaptiveQualitySample", sizeof(runtime::AdaptiveQualitySample),
          kAdaptiveQualitySampleBytes);
    check("OverlayPlacement", sizeof(ui::OverlayPlacement), kOverlayPlacementBytes);
#if INTPTR_MAX == INT64_MAX
    check("PaintData", sizeof(ui::PaintData), kPaintDataExpected);
#endif
    tessera::testing::out() << "padding_size: PaceDecision=" << sizeof(runtime::PaceDecision)
                            << " AdaptiveQualitySample=" << sizeof(runtime::AdaptiveQualitySample)
                            << " OverlayPlacement=" << sizeof(ui::OverlayPlacement)
                            << " PaintData=" << sizeof(ui::PaintData) << "\n";
    return ok ? 0 : 1;
}
