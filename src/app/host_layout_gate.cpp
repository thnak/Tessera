// SPDX-License-Identifier: MIT
//
// The layout-unchanged gate (issue #735, slice A). Split out of host.cpp, which is at its size
// budget.
//
// The layout pass costs ~27% of a class-change frame at 6k nodes, and almost all of it is
// `build_layout_input` (one `LayoutInput` per node, each holding a `ComputedStyle` and a
// `std::string`) plus the signature hash over the result. When a restyle provably changed no layout
// input, all of that is wasted work: the previous `LayoutResult` is still exactly what a reflow
// would produce.
//
// Every layout input is covered, and each one that no computed style carries is checked here:
//   * the layout-affecting longhands and the text - `restyled_layout_changed` compares the layout
//     digest of every restyled node before and after (a paint-only change leaves it identical);
//   * the tree shape - the scene's structure epoch, the same signal the selector tree uses;
//   * the viewport - width, height and DPI scale, compared against the last pass;
//   * the safe-area insets - the resolved metrics, which `apply_safe_area_style` folds into the
//     padding/margin of a SafeArea node without any style edit.
// Anything it cannot prove falls back to a real pass, so a wrong answer is impossible by
// construction: the gate only ever answers "unchanged" when every input is known to be equal.

#include "flat_id_index.hpp"
#include "host_impl.hpp"
#include "layout_container_units.hpp"
#include "tessera/ui/layout/layout_signature.hpp"
#include "tessera/ui/layout/table_span.hpp"
#include "tessera/ui/paint/list_marker_inside.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"
#include "tessera/ui/scene/text_wrap.hpp"
#include "tessera/ui/text/size_runs.hpp"
#include "tessera/ui/text/text_feature_runs.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace tessera::app {

namespace {

// The layout measurer as the advance seam of a list marker's counter text (the wrap's own seam).
float marker_advance(std::string_view text, const ui::text::TextStyle& style, const void* user) {
    ui::text::TextConstraints one_line;
    one_line.wrap = false;
    return static_cast<const ui::text::TextMeasurer*>(user)->measure(text, style, one_line).width;
}

// Reorders `input.children` to follow the scene node's children (inline spans excluded, as the fill
// loop skips them): an input whose id is still a child moves to its new position, a missing one is
// dropped, a new child gets a default input.
void align_children(const ui::Node& node, ui::layout::LayoutInput& input,
                    const ui::PaintData* text_paint) {
    // A child list that only gained dirt (a second round of the same frame, a row detached and put
    // back in its place) already lines up: nothing to move, and no map or vector to build.
    {
        std::size_t at = 0;
        bool aligned = true;
        for (const auto& child : node.live_children()) {
            if (text_paint != nullptr && text_paint->has_span(child->id())) {
                continue;
            }
            if (at == input.children.size() || input.children[at].id != child->id()) {
                aligned = false;
                break;
            }
            ++at;
        }
        if (aligned && at == input.children.size()) {
            return;
        }
    }
    // The retained inputs by node id (a node-based map cost an allocation per retained child).
    FlatIdIndex old_index(input.children.size());
    for (std::size_t i = 0; i < input.children.size(); ++i) {
        old_index.insert(input.children[i].id, i);
    }
    std::vector<ui::layout::LayoutInput> next;
    next.reserve(node.live_children().size());
    for (const auto& child : node.live_children()) {
        if (text_paint != nullptr && text_paint->has_span(child->id())) {
            continue;
        }
        const std::size_t found = old_index.find(child->id());
        if (found != FlatIdIndex::kNone && input.children[found].id == child->id()) {
            next.push_back(std::move(input.children[found]));
            input.children[found].id = ~std::uint64_t{0}; // taken: a duplicate id misses
        } else {
            next.emplace_back();
        }
    }
    input.children = std::move(next);
}

// One layout tree of computed styles (the paint pass resolves the same provider, so both agree),
// written into `input` in place. The tree is retained between passes (issue #701): clearing a
// `std::vector<LayoutInput>` would free every nested children vector, so a pass reuses the elements
// it finds and only resizes at the end. On a stable tree that makes the pass allocation-free for
// the structure (one 176-byte block per container per pass before), and it is also what keeps the
// MSVC `std::map` move from running at all.
//
// A child whose retained input `keep_input` accepts is not visited; its stored signature joins the
// parent's. `rebuild` is set below a restyle root or a restyled node, whose descendants inherit.
// `on_path` is true when `node` is a restyle root or one of its ancestors.
//
// `container_units` is the content box of this node's nearest eligible ancestor container from the
// last published layout (`model`), tracked down the walk so the lookup happens once per container.
void fill_layout_input(const ui::Node& node, ui::paint::StyleProvider& styles,
                       const SafeAreaState& safe_area, ui::layout::LayoutInput& input,
                       ui::layout::LayoutSignatureBuilder& signature, const LayoutInputReuse& reuse,
                       bool on_path, bool rebuild, const ui::text::TextMeasurer& measurer,
                       const ui::layout::LayoutReadModel* model,
                       const ui::layout::ContainerUnits& container_units) {
    input.id = node.id();
    input.set_text({});
    input.set_text_wrap(false);
    input.style = styles.resolve(node);
    input.set_container_units(container_units);
    // Whether this node is a query container for its descendants (the container units'
    // eligibility rule: `size` or `inline-size`; a `container-name` is irrelevant to the units).
    const LayoutContainerContext container_context = layout_container_context(input.style);
    if (reuse.dormancy != nullptr && node.parked()) {
        reuse.dormancy->shape_style(node, input.style);
    }
    ui::layout::apply_table_spans(input, node);
    // A SafeArea node's padding or margin is host-owned, and the resolution is the SAME function
    // the design-time preview calls (issue #408): the app's metrics come from the OS and the
    // preview's from a simulated posture, but the token parsing and the padding writer are one
    // implementation.
    (void)ui::style::apply_safe_area_style(input.style, node, safe_area.metrics_or_null());
    const auto& paint = node.paint_data();
    const bool text_payload = paint && paint->kind == ui::PaintKind::Text;
    if (text_payload) {
        input.set_text(paint->text);
        // Layout's text-fit fact must use paint's own wrap decision (issue #490).
        input.set_text_wrap(ui::paint_wraps(node.element_kind(), *paint));
    }
    input.set_text_runs({});
    input.set_text_feature_runs({});
    input.clear_text_features();
    input.set_text_indent_q(0);
    if (text_payload) {
        // The first Text of a `list-style-position: inside` item reserves the marker's box.
        if (const auto marker =
                ui::paint::inside_marker(node, styles, &marker_advance, &measurer)) {
            input.set_text_indent_q(static_cast<std::uint16_t>(std::lround(marker->width * 16.0f)));
        }
    }
    if (text_payload) {
        // The paragraph's own features, resolved against the sheet's `@font-feature-values` table
        // here because layout's measure callback has no sheet pointer and would otherwise leave a
        // named `font-variant-alternates` unresolved (issue #1031). Paint resolves the same style
        // through the provider's table, so both passes shape the same glyphs.
        const auto* feature_values = styles.font_feature_values();
        const ui::text::TextStyle base_text =
            ui::text::text_style_from(input.style, feature_values);
        input.set_text_features(base_text.features);
        if (!paint->spans().empty()) {
            // A span may shrink inside its paragraph (`sub`, `sup`, `small`) or change its
            // OpenType features: the measure must see the runs paint will draw
            // (docs/design/inline-size-runs.md, issue #1031).
            std::vector<ui::text::SpanFontSize> sizes;
            std::vector<ui::text::SpanFontFeatures> features;
            sizes.reserve(paint->spans().size());
            features.reserve(paint->spans().size());
            for (const ui::PaintSpan& span : paint->spans()) {
                for (const auto& child : node.live_children()) {
                    if (child->id() != span.node_id) {
                        continue;
                    }
                    const ui::style::ComputedStyle& span_style = styles.resolve(*child);
                    const ui::text::TextStyle span_text =
                        ui::text::text_style_from(span_style, feature_values);
                    sizes.push_back({span.begin, span.end, span_text.font_size});
                    features.push_back({span.begin, span.end, span_text.features});
                    break;
                }
            }
            // `text_runs()` returns by value; assigning to it would silently do nothing (the
            // original line here was a no-op, so layout measured every byte at the paragraph
            // size). Go through the setter.
            input.set_text_runs(ui::text::size_runs_from_spans(sizes, base_text.font_size));
            input.set_text_feature_runs(
                ui::text::feature_runs_from_spans(features, base_text.features));
        }
    }
    // The layout signature is folded in here, while the node is hot, rather than by a second walk
    // over the finished tree: that walk was a cache miss per node.
    signature.enter(input);
    const bool below_rebuild = rebuild || ui::has_flag(node.dirty(), ui::Dirty::Style) ||
                               (on_path && reuse.roots.contains(&node));
    // Growing the vector would move each LayoutInput, and the MSVC `std::map` move constructor is
    // not `noexcept`: the vector then copies every element, subtree and 101-entry style included.
    // Measured at ~330 allocations per node (issue #711). Reserving up front means a grow never
    // happens mid-walk; an existing element is reused, a missing one is appended.
    if (input.children.capacity() < node.live_children().size()) {
        input.children.reserve(node.live_children().size());
    }
    if (!reuse.force_all && ui::has_flag(node.dirty(), ui::Dirty::Children)) {
        // The child list changed: line the retained inputs up with it by node id, so a child that
        // kept its place keeps its input (and its stored signature) however far it moved. A new
        // child gets an empty input, which has no signature and so is built.
        align_children(node, input, text_payload ? &*paint : nullptr);
    }
    std::size_t used = 0;
    // The context every child inherits: this node's box when it is a query container, else the
    // ancestor it inherited. Resolved once, not once per child.
    const ui::layout::ContainerUnits child_units =
        container_context.is_container
            ? resolve_container_units(model, node, container_context.block_axis)
            : container_units;
    for (const auto& child : node.live_children()) {
        // Inline spans are runs of this text, not boxes (issue #229, elements-basic.md 2.1).
        if (text_payload && paint->has_span(child->id())) {
            continue;
        }
        if (used == input.children.size()) {
            input.children.emplace_back();
        }
        ui::layout::LayoutInput& slot = input.children[used];
        if (!below_rebuild && (keep_input(*child, slot, reuse, on_path) ||
                               moved_node_keepable(*child, slot, reuse, on_path))) {
            signature.reuse(slot.subtree_signature);
        } else {
            const bool child_on_path =
                on_path && !below_rebuild &&
                (reuse.roots.contains(child.get()) || reuse.path.contains(child.get()));
            fill_layout_input(*child, styles, safe_area, slot, signature, reuse, child_on_path,
                              below_rebuild, measurer, model, child_units);
        }
        ++used;
    }
    input.children.resize(used);
    input.subtree_signature = signature.leave(used);
}

// True when the safe-area snapshot the last layout pass resolved is still the one in force. The
// insets reach layout through `apply_safe_area_style`, which rewrites a SafeArea node's padding or
// margin from the metrics without any style edit, so they are a layout input no computed style
// carries. Only the fields the inset arithmetic reads are compared: the window extent is already
// covered by the viewport check, and the flags (focused, occluded, minimized) never reach layout.
bool same_safe_area(const hal::WindowMetrics& before, bool before_valid, const SafeAreaState& now) {
    if (before_valid != now.has_metrics()) {
        return false;
    }
    if (!before_valid) {
        return true; // no metrics before and none now: nothing to compare
    }
    const hal::WindowMetrics& after = now.current();
    const auto same_insets = [](const hal::WindowInsets& a, const hal::WindowInsets& b) {
        return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
    };
    if (!same_insets(before.insets, after.insets) ||
        !same_insets(before.ime_insets, after.ime_insets) ||
        !same_insets(before.gesture_insets, after.gesture_insets)) {
        return false;
    }
    if (before.cutouts.count != after.cutouts.count ||
        !same_insets(before.cutouts.waterfall_insets, after.cutouts.waterfall_insets)) {
        return false;
    }
    for (std::uint8_t i = 0; i < before.cutouts.count && i < hal::kMaxCutouts; ++i) {
        const hal::WindowRect& a = before.cutouts.bounds[i];
        const hal::WindowRect& b = after.cutouts.bounds[i];
        if (a.x != b.x || a.y != b.y || a.width != b.width || a.height != b.height) {
            return false;
        }
    }
    // The hinge is geometry a foldable's SafeArea resolves against.
    if (before.fold.state != after.fold.state ||
        before.fold.orientation != after.fold.orientation ||
        before.fold.separating != after.fold.separating) {
        return false;
    }
    const hal::WindowRect& hinge_a = before.fold.hinge_bounds;
    const hal::WindowRect& hinge_b = after.fold.hinge_bounds;
    return hinge_a.x == hinge_b.x && hinge_a.y == hinge_b.y && hinge_a.width == hinge_b.width &&
           hinge_a.height == hinge_b.height;
}

} // namespace

void AppHost::Impl::run_layout_pass(ui::paint::StyleProvider& styles, bool incremental) {
    const ui::layout::LayoutViewport viewport{config.width, config.height, config.dpi_scale};
    ui::layout::LayoutSignatureBuilder signature(viewport);
    // Which subtrees the retained input can keep (layout_input_reuse.hpp). Anything the dirty flags
    // cannot vouch for rebuilds the whole input, which is what every pass did before.
    LayoutInputReuse& reuse = input_reuse;
    reuse.dormancy = dormancy.enabled() ? &dormancy : nullptr;
    reuse.roots.clear();
    reuse.path.clear();
    // A changed shape does not force a rebuild: the parents whose child list changed carry
    // Dirty::Children and realign their retained inputs (align_children); anything the flags cannot
    // vouch for (`stale`, `!incremental`) still rebuilds whole.
    reuse.force_all = reuse.stale || !incremental || tree == nullptr || !sheet.subtree_local() ||
                      !same_safe_area(gated_metrics, gated_metrics_valid, safe_area) ||
                      tree->restyled_roots().size() > LayoutInputReuse::kMaxRoots;
    if (reuse.force_all) {
        ui::perf::bump(ui::perf::Counter::LayoutInputForceAll);
    }
    if (!reuse.force_all) {
        reuse.roots.insert(reuse.pending_roots.begin(), reuse.pending_roots.end());
        reuse.path.insert(reuse.pending_path.begin(), reuse.pending_path.end());
        for (const ui::Node* restyled : tree->restyled_roots()) {
            reuse.roots.insert(restyled);
            for (const ui::Node* up = restyled->parent(); up != nullptr && reuse.path.insert(up);
                 up = up->parent()) {
            }
        }
    }
    // A node restyled alone (the root, on a window resize) rebuilds its own input and leaves its
    // children's retained inputs alone: it joins the path, not the roots.
    if (!reuse.force_all && tree != nullptr) {
        for (const ui::Node* restyled : tree->restyled_nodes()) {
            reuse.path.insert(restyled);
            for (const ui::Node* up = restyled->parent(); up != nullptr && reuse.path.insert(up);
                 up = up->parent()) {
            }
        }
    }
    const bool root_on_path = reuse.roots.contains(&root) || reuse.path.contains(&root);
    if (keep_input(root, layout_input, reuse, !reuse.roots.empty() || !reuse.path.empty())) {
        signature.reuse(layout_input.subtree_signature);
    } else {
        static const ui::text::StubTextMeasurer stub_measurer;
        const ui::text::TextMeasurer& measurer =
            config.text_measurer != nullptr ? *config.text_measurer : stub_measurer;
        fill_layout_input(root, styles, safe_area, layout_input, signature, reuse, root_on_path,
                          false, measurer, &settle.read_model(), ui::layout::ContainerUnits{});
    }
    ui::perf::bump(ui::perf::Counter::LayoutInputNodes, signature.entered());
    reuse.pending_roots.clear();
    reuse.pending_path.clear();
    reuse.stale = false;
    reuse.built_this_frame = true;
    reuse.structure_epoch = ui::scene_structure_epoch();
    const ui::layout::LayoutInput& input = layout_input;
    // The scheduler reuses the cached result when the layout input signature (tree shape,
    // layout-affecting longhands, text, viewport) is unchanged, so a style-only change that
    // cannot move boxes skips Yoga and only re-syncs the scene style.
    // The scheduler owns the result; reading it in place saves copying every box each frame.
    const ui::layout::LayoutResult& laid_out =
        layout_scheduler.update(input, viewport, true, signature.value());
    // The boxes are written incrementally while this is the same scene the previous result was
    // applied to: same root, no node created or destroyed since, and that very result.
    // After a structural change the retained layout splices the box list, so the result can still
    // be applied incrementally when it lists every node inserted since the last apply
    // (`structure_changes_covered`); anything it cannot vouch for applies in full.
    bool base_valid =
        applied_root == &root && applied_token != 0 && applied_token == laid_out.token;
    if (base_valid && applied_epoch != ui::scene_structure_epoch()) {
        base_valid = ui::layout::structure_changes_covered(laid_out, applied_epoch, cover_scratch);
    }
    last_applied = ui::layout::apply_layout_changes(laid_out, root, resized_nodes, base_valid);
    applied_root = &root;
    applied_epoch = ui::scene_structure_epoch();
    applied_token = laid_out.token;
    // Remember the inputs the gate compares against next frame. `apply_layout` is what writes the
    // boxes, so a reused result still has to be applied once - the gate skips building the input
    // and hashing it, not the (cheap, already-in-tree-order) box write.
    gated_viewport = viewport;
    gated_metrics = safe_area.current();
    gated_metrics_valid = safe_area.has_metrics();
}

bool AppHost::Impl::scoped_sync_allowed(bool incremental) const {
    if (!incremental || tree == nullptr || !sheet.subtree_local()) {
        return false;
    }
    const ui::layout::LayoutViewport viewport{config.width, config.height, config.dpi_scale};
    return viewport.width == gated_viewport.width && viewport.height == gated_viewport.height &&
           viewport.dpi_scale == gated_viewport.dpi_scale &&
           same_safe_area(gated_metrics, gated_metrics_valid, safe_area);
}

void AppHost::Impl::note_frame_end() {
    // The flags are about to be cleared. If dirt the layout input never saw goes with them, the
    // retained input is behind the scene: remember which nodes carry it so the next pass rebuilds
    // just those, or rebuild whole when there are too many to track.
    if (!input_reuse.built_this_frame && ui::has_any(root.subtree_dirty(), kInputDirt)) {
        if (!remember_input_dirt(root, input_reuse)) {
            input_reuse.stale = true;
            input_reuse.pending_roots.clear();
            input_reuse.pending_path.clear();
        }
    }
    input_reuse.built_this_frame = false;
}

bool AppHost::Impl::layout_unchanged(bool incremental) {
    const auto decline = [this](LayoutGate reason) {
        layout_gate = reason;
        return false;
    };
    // A rebuilt selector tree has no restyle record: every node's style is recomputed from scratch
    // and `restyled_` is empty, which would read as "nothing changed". Decline instead.
    if (!incremental) {
        return decline(LayoutGate::TreeRebuilt);
    }
    if (!layout_scheduler.valid() || !layout_scheduler.has_signature()) {
        return decline(LayoutGate::NoPreviousLayout);
    }
    // A node that asked for layout explicitly (a scroll, a virtual-list window, a SafeArea mark)
    // is a report the gate must honour even when the signature would match: the caller knows
    // something the digest cannot see.
    if (ui::has_flag(root.subtree_dirty(), ui::Dirty::Layout)) {
        return decline(LayoutGate::LayoutDirt);
    }
    if (tree == nullptr || style_shape_changed) {
        return decline(LayoutGate::ShapeChanged);
    }
    if (!sheet.subtree_local()) {
        return decline(LayoutGate::NotSubtreeLocal);
    }
    const ui::layout::LayoutViewport viewport{config.width, config.height, config.dpi_scale};
    if (viewport.width != gated_viewport.width || viewport.height != gated_viewport.height ||
        viewport.dpi_scale != gated_viewport.dpi_scale) {
        return decline(LayoutGate::ViewportChanged);
    }
    if (!same_safe_area(gated_metrics, gated_metrics_valid, safe_area)) {
        return decline(LayoutGate::SafeAreaChanged);
    }
    // A `cq*` length's input is the container's published size, which is not in any computed-style
    // digest. The settle loop marks descendants Style-dirty on a container resize without changing
    // their style, so accepting here would leave them at the old pixel length. Rebuild the input
    // instead: the signature (which does cover the units) still decides whether Yoga runs.
    if (sheet.has_container_units()) {
        return decline(LayoutGate::ContainerUnits);
    }
    // The restyle half: recompute only the restyled nodes and compare their layout digests. This
    // is also what fills the memo the sync and paint passes then read, so it is not extra work.
    if (tree->restyled_layout_changed(sheet)) {
        return decline(LayoutGate::StyleMoved);
    }
    layout_gate = LayoutGate::None;
    return true;
}

bool AppHost::Impl::verify_layout(std::string& why) {
    if (!layout_scheduler.valid()) {
        return true;
    }
    // Everything the incremental pass keeps is rebuilt here: a fresh selector tree, a whole layout
    // input (nothing reused) and a fresh engine, so a stale cache cannot reach the answer.
    ui::style::SceneStyleTree fresh_tree(root);
    ui::paint::SceneStyleProvider fresh_provider(sheet, fresh_tree);
    const ui::layout::LayoutViewport viewport{config.width, config.height, config.dpi_scale};
    ui::layout::LayoutInput scratch;
    ui::layout::LayoutSignatureBuilder signature(viewport);
    LayoutInputReuse reuse;
    reuse.force_all = true;
    static const ui::text::StubTextMeasurer stub_measurer;
    const ui::text::TextMeasurer& measurer =
        config.text_measurer != nullptr ? *config.text_measurer : stub_measurer;
    fill_layout_input(root, fresh_provider, safe_area, scratch, signature, reuse, false, false,
                      measurer, &settle.read_model(), ui::layout::ContainerUnits{});
    const ui::layout::LayoutEngine fresh_engine(config.text_measurer);
    const ui::layout::LayoutResult expected = fresh_engine.layout(scratch, viewport);
    const ui::layout::LayoutResult& actual = layout_scheduler.current();
    if (expected.boxes.size() != actual.boxes.size()) {
        why = "layout: " + std::to_string(actual.boxes.size()) + " boxes, from scratch " +
              std::to_string(expected.boxes.size());
        return false;
    }
    for (std::size_t i = 0; i < expected.boxes.size(); ++i) {
        const ui::layout::LayoutBox& want = expected.boxes[i];
        const ui::layout::LayoutBox& got = actual.boxes[i];
        // Yoga's flex arithmetic is not associative: an incremental pass and a fresh one can differ
        // in the last float bits of a size. A hundredth of a pixel is far below anything painted.
        const auto near = [](float a, float b) { return std::fabs(a - b) <= 0.01F; };
        if (want.id != got.id || !near(want.bounds.x, got.bounds.x) ||
            !near(want.bounds.y, got.bounds.y) || !near(want.bounds.width, got.bounds.width) ||
            !near(want.bounds.height, got.bounds.height) ||
            !(want.content_insets == got.content_insets) || want.text_fit != got.text_fit) {
            why = "layout: box " + std::to_string(i) + " (node id " + std::to_string(got.id) +
                  ") differs from the one computed from scratch: x/y/w/h " +
                  std::to_string(got.bounds.x) + "/" + std::to_string(got.bounds.y) + "/" +
                  std::to_string(got.bounds.width) + "/" + std::to_string(got.bounds.height) +
                  ", expected " + std::to_string(want.bounds.x) + "/" +
                  std::to_string(want.bounds.y) + "/" + std::to_string(want.bounds.width) + "/" +
                  std::to_string(want.bounds.height);
            return false;
        }
    }
    if (layout_scheduler.has_signature() && layout_scheduler.signature() != signature.value()) {
        why = "layout: the cached signature differs from the one computed from scratch";
        return false;
    }
    return true;
}

const char* AppHost::layout_gate_reason() const {
    switch (impl_->layout_gate) {
    case Impl::LayoutGate::None:
        return "None";
    case Impl::LayoutGate::NoPreviousLayout:
        return "NoPreviousLayout";
    case Impl::LayoutGate::LayoutDirt:
        return "LayoutDirt";
    case Impl::LayoutGate::ShapeChanged:
        return "ShapeChanged";
    case Impl::LayoutGate::ViewportChanged:
        return "ViewportChanged";
    case Impl::LayoutGate::SafeAreaChanged:
        return "SafeAreaChanged";
    case Impl::LayoutGate::StyleMoved:
        return "StyleMoved";
    case Impl::LayoutGate::NotSubtreeLocal:
        return "NotSubtreeLocal";
    case Impl::LayoutGate::TreeRebuilt:
        return "TreeRebuilt";
    case Impl::LayoutGate::ContainerUnits:
        return "ContainerUnits";
    }
    return "?";
}

} // namespace tessera::app
