// SPDX-License-Identifier: MIT

#pragma once

// Shared-element transitions (ADR-139 decisions 3-6, docs/specs/element-transitions-v1.md sections
// 4-8): named scene subtrees are captured on both sides of a view transition, paired by name, and
// sampled as moving groups with fit/clip rules. The module is the scene-facing half of the
// view-transition controller: capture walks the scene, pairing enforces the duplicate-name and
// viewTransitionMaxSharedElements rules with diagnostics, and sampling turns a plan into the
// per-frame group geometry/opacity the compositor draws. Everything runs on a caller-supplied
// style reader and simulation progress; there is no wall clock and no per-frame allocation in the
// sampling call's steady path beyond the result vector the caller reuses.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui {
class Node;
} // namespace tessera::ui

namespace tessera::ui::style {
class ComputedStyle;
} // namespace tessera::ui::style

namespace tessera::ui::animation {

// `view-transition-fit` (element-transitions-v1 section 4.4): how a snapshot fills its moving
// group. `Auto` resolves to `Cover` for an Image node and `Fill` for every other node.
enum class SharedElementFit : std::uint8_t { Auto, Fill, Cover, Contain };
// `view-transition-clip` (section 4.4): `None` draws the group over the window; `CommonAncestor`
// clips it to the nearest ancestor present in both snapshots.
enum class SharedElementClip : std::uint8_t { None, CommonAncestor };

[[nodiscard]] std::optional<SharedElementFit> parse_shared_element_fit(std::string_view text);
[[nodiscard]] std::optional<SharedElementClip> parse_shared_element_clip(std::string_view text);
[[nodiscard]] std::string_view shared_element_fit_name(SharedElementFit fit) noexcept;
[[nodiscard]] std::string_view shared_element_clip_name(SharedElementClip clip) noexcept;

struct SharedElementRect {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;

    bool operator==(const SharedElementRect&) const = default;
};

struct SharedElementAncestor {
    std::uint64_t node_id = 0;
    SharedElementRect rect;
};

// One named node in a UI snapshot. `rect` is its window-space box (ancestor transforms and scroll
// offsets included); `ancestors` is the root-to-parent chain with each ancestor's box, and
// `paint_order` is the preorder index in the snapshot walk.
struct SharedElementCapture {
    std::string name;
    std::uint64_t node_id = 0;
    SharedElementRect rect;
    SharedElementFit fit = SharedElementFit::Fill;
    SharedElementClip clip = SharedElementClip::None;
    bool image = false;
    int paint_order = 0;
    std::vector<SharedElementAncestor> ancestors;
};

struct SharedElementSnapshot {
    std::vector<SharedElementCapture> elements;
};

// Reads the three view-transition properties of a node from the host's style store. A null
// `resolve` falls back to the node's inline style declarations (so compiler-built scenes work in
// tests without a stylesheet). `ComputedStyle` values are borrowed for the duration of the call.
struct SharedElementStyleSource {
    void* context = nullptr;
    const style::ComputedStyle& (*resolve)(void* context, const ui::Node& node) = nullptr;
};

struct SharedElementDiagnosticSink {
    void* context = nullptr;
    void (*emit)(void* context, std::string_view code, std::string_view name) = nullptr;

    void report(std::string_view code, std::string_view name = {}) const {
        if (emit != nullptr) {
            emit(context, code, name);
        }
    }
};

inline constexpr std::string_view kSharedElementDuplicateCode = "TESSERA_VT_DUPLICATE_NAME";
inline constexpr std::string_view kSharedElementBudgetCode = "TESSERA_VT_NAME_BUDGET";

struct SharedElementCaptureOptions {
    // Window size in device-independent pixels; a named node with no intersection with the window
    // (or a zero-sized box, or a hidden node) is treated as absent from this snapshot. Zero means
    // "no window clipping", which keeps synthetic tests simple.
    float window_width = 0.0f;
    float window_height = 0.0f;
};

// Collects every rendered node with a non-`none` `view-transition-name` in paint (preorder) order.
// Duplicate names are left in the snapshot for `pair_shared_elements` to exclude with a
// diagnostic, so a caller can report them per snapshot.
[[nodiscard]] SharedElementSnapshot
capture_shared_elements(const ui::Node& root, SharedElementStyleSource styles,
                        SharedElementCaptureOptions options = {});

// One paired/unpaired name after duplicate and budget admission.
struct SharedElementGroup {
    std::string name;
    bool has_old = false;
    bool has_new = false;
    SharedElementCapture old_capture;
    SharedElementCapture new_capture;
    SharedElementRect clip_rect;
    bool has_clip_rect = false;
    SharedElementFit fit = SharedElementFit::Fill;
    SharedElementClip clip = SharedElementClip::None;
    int order = 0;
};

struct SharedElementPlan {
    std::vector<SharedElementGroup> groups;
    std::uint32_t paired = 0;
    std::uint32_t only_old = 0;
    std::uint32_t only_new = 0;
    std::uint32_t duplicates = 0;
    std::uint32_t over_budget = 0;

    [[nodiscard]] const SharedElementGroup* find(std::string_view name) const noexcept;
};

struct SharedElementPairOptions {
    // `viewTransitionMaxSharedElements` (0..64, default 8); 0 disables sharing.
    std::uint32_t max_shared_elements = 8;
    // Window size used when `view-transition-clip: common-ancestor` has no common ancestor.
    float window_width = 0.0f;
    float window_height = 0.0f;
    SharedElementDiagnosticSink diagnostics;
};

// Pairs old and new snapshots by name: a name present on both sides is a move, one present only on
// the old side fades out in place, one present only on the new side fades in place. A name that
// appears more than once in one snapshot is excluded from that snapshot with
// TESSERA_VT_DUPLICATE_NAME (neither occurrence takes part). Names are admitted in paint order of
// the new UI (only-old names follow in old paint order) until `max_shared_elements`; the rest are
// treated as unnamed with TESSERA_VT_NAME_BUDGET.
[[nodiscard]] SharedElementPlan pair_shared_elements(const SharedElementSnapshot& old_snapshot,
                                                     const SharedElementSnapshot& new_snapshot,
                                                     SharedElementPairOptions options = {});

// Where one snapshot image is drawn inside the moving group box for a fit mode (centered; cover
// and contain preserve the snapshot's aspect ratio, fill stretches). `box` and `snapshot` have
// positive sizes for a useful result; an empty box returns the box unchanged.
[[nodiscard]] SharedElementRect shared_element_fit_rect(SharedElementRect box,
                                                        SharedElementRect snapshot,
                                                        SharedElementFit fit) noexcept;

struct SharedElementSampleOptions {
    // Eased progress in [0, 1].
    float progress = 0.0f;
    // Reduced motion: groups do not move; old/new cross-fade in place at the new rectangle (or the
    // old rectangle for an only-old name).
    bool reduced_motion = false;
    // Low power: names are ignored and only the root effect runs.
    bool low_power = false;
};

struct SharedElementGroupSample {
    std::string name;
    // The moving group box in window pixels.
    SharedElementRect box;
    // The destination rectangles the old/new snapshot images fill inside `box`.
    SharedElementRect old_destination;
    SharedElementRect new_destination;
    SharedElementFit old_fit = SharedElementFit::Fill;
    SharedElementFit new_fit = SharedElementFit::Fill;
    float old_opacity = 0.0f;
    float new_opacity = 0.0f;
    bool draw_old = false;
    bool draw_new = false;
    SharedElementClip clip = SharedElementClip::None;
    SharedElementRect clip_rect;
    bool has_clip_rect = false;
    // True when the group does not move (reduced motion).
    bool in_place = false;
};

struct SharedElementSample {
    bool present = false;
    std::vector<SharedElementGroupSample> groups;
};

// Samples a plan at `progress`. The caller can pass a retained `out` vector through
// `sample_shared_elements_into` to avoid reallocating between frames.
[[nodiscard]] SharedElementSample sample_shared_elements(const SharedElementPlan& plan,
                                                         SharedElementSampleOptions options = {});
void sample_shared_elements_into(const SharedElementPlan& plan, SharedElementSampleOptions options,
                                 SharedElementSample& out);

} // namespace tessera::ui::animation
