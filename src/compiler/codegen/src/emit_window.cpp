// SPDX-License-Identifier: MIT

// Generated windowed keyed lists (ADR-087 amendment 1). A list the compiler marked windowed keeps
// the node tree the author wrote but realizes only the rows [lo, hi) that the nearest scrolling
// ancestor's committed viewport can show; two spacer Views stand in for the rest so the parent
// keeps its extent. `apply_list_<n>` (emit_list.cpp) reconciles the window by key; the post-layout
// `sync_windowed_lists()` here measures the realized rows, re-anchors the scroller and moves the
// window. Any run-time condition that makes a window useless or wrong falls back to realizing every
// row and is counted, never reported as an error.

#include "emit_dynamic.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

std::string member(const ListTemplate& list, std::string_view suffix) {
    return "list_" + std::to_string(list.ordinal) + "_" + std::string(suffix);
}

constexpr const char* kSmall =
    "static_cast<std::uint8_t>(tessera::ui::WindowingFallback::SmallList)";

} // namespace

bool list_is_windowed(const ListTemplate& list) {
    // ADR-139: a presence-controlled keyed list keeps its exiting rows in the eager table; the
    // windowed row-recycling emit is a separate shape.
    return !list.is_virtual && !list.presence && list.node != nullptr &&
           list.node->loop.has_value() && !list.node->loop->windowing.empty();
}

bool plan_has_windowed_lists(const DynamicPlan& plan) {
    for (const ListTemplate& list : plan.lists) {
        if (list_is_windowed(list)) {
            return true;
        }
    }
    return false;
}

void emit_window_members(CppWriter& writer, const ListTemplate& list) {
    const auto line = [&](const std::string& text) { writer.line(text); };
    line("// `node::" + std::to_string(list.ordinal) +
         "` is windowed: rows [lo, hi) exist, two spacers stand in for the rest.");
    line("tessera::ui::Node* " + member(list, "parent_") + " = nullptr;");
    line("std::size_t " + member(list, "insert_at_") + " = 0;");
    line("std::size_t " + member(list, "lo_") + " = 0;");
    line("std::size_t " + member(list, "hi_") + " = 0;");
    line("std::size_t " + member(list, "first_") + " = 0; // source index of table slot 0");
    line("bool " + member(list, "win_") + " = true;    // false after a run-time fallback");
    line("bool " + member(list, "active_") + " = false; // the last apply realized a window");
    line("std::uint8_t " + member(list, "fallback_") + " = 0;");
    line("bool " + member(list, "seeded_") + " = false;");
    line("float " + member(list, "estimate_") +
         " = tessera::ui::virtualization::kItemEstimateMain;");
    line("float " + member(list, "gap_") + " = 0.0f;");
    line("std::unique_ptr<tessera::ui::virtualization::ItemGeometry> " + member(list, "geom_") +
         ";");
    line("std::unique_ptr<tessera::ui::Node> " + member(list, "before_owned_") + ";");
    line("tessera::ui::Node* " + member(list, "before_") + " = nullptr;");
    line("float " + member(list, "before_px_") + " = -1.0f;");
    line("std::string " + member(list, "before_text_") + ";");
    line("std::unique_ptr<tessera::ui::Node> " + member(list, "after_owned_") + ";");
    line("tessera::ui::Node* " + member(list, "after_") + " = nullptr;");
    line("float " + member(list, "after_px_") + " = -1.0f;");
    line("std::string " + member(list, "after_text_") + ";");
    line("// A row asked for through ensure_list_" + std::to_string(list.ordinal) +
         "_row stays realized until the user scrolls.");
    line("std::size_t " + member(list, "pin_") + " = static_cast<std::size_t>(-1);");
    line("// Text behind each realized slot's aria-posinset/-setsize (the node borrows it).");
    line("std::vector<std::unique_ptr<tessera::ui::RowPositionText>> " + member(list, "pos_text_") +
         ";");
    line("float " + member(list, "pin_scroll_") + " = -1.0f;");
}

void emit_window_method_declarations(CppWriter& writer, const DynamicPlan& plan) {
    for (const ListTemplate& list : plan.lists) {
        if (!list_is_windowed(list)) {
            continue;
        }
        const std::string n = std::to_string(list.ordinal);
        writer.line("// Windowed list `node::" + n +
                    "`: scroll row `index` to `align` (0 top, 1 bottom) of");
        writer.line(
            "// the viewport through the geometry, so it works for a row that is not realized.");
        writer.line("bool scroll_list_" + n + "_to(std::size_t index, float align = 0.0f);");
        writer.line(
            "// The row's node when it exists; otherwise nullptr, and the row is realized by the");
        writer.line("// next layout (ask again then, and request focus on it).");
        writer.line("tessera::ui::Node* ensure_list_" + n + "_row(std::size_t index);");
    }
}

void emit_window_helper(CppWriter& writer) {
    writer.line(
        "// A windowed list's spacer: a View with a fixed height that stands in for the rows");
    writer.line("// outside the window. True when it was attached, detached or resized.");
    writer.open("bool apply_window_spacer(tessera::ui::Node& parent, std::size_t at, bool present, "
                "float px, tessera::ui::NodeId id, std::unique_ptr<tessera::ui::Node>& owned, "
                "tessera::ui::Node*& live, float& applied_px, std::string& height_text)");
    writer.open("if (!present)");
    writer.open("if (live == nullptr)");
    writer.line("return false;");
    writer.close("");
    writer.line("detach_child(parent, owned, live);");
    writer.line("applied_px = -1.0f;");
    writer.line("return true;");
    writer.close("");
    writer.line("bool changed = live == nullptr;");
    writer.open("if (live == nullptr && !owned)");
    writer.line("owned = std::make_unique<tessera::ui::Node>(id);");
    writer.line("owned->set_element_kind(\"View\");");
    writer.line("owned->set_aria(\"aria-hidden\", \"true\");");
    writer.line("(void)owned->set_inline_style(\"flex-shrink\", \"0\");");
    writer.line("(void)owned->set_inline_style(\"pointer-events\", \"none\");");
    writer.close("");
    writer.line("attach_child_at(parent, at, owned, live);");
    writer.open("if (live != nullptr && px != applied_px)");
    writer.line(
        "// The node borrows the string, so it lives in the list's member (see interpolation).");
    writer.line("height_text = std::to_string(static_cast<double>(px)) + \"px\";");
    writer.line("(void)live->set_inline_style(\"height\", height_text);");
    writer.line("live->mark_dirty(tessera::ui::Dirty::Style);");
    writer.line("applied_px = px;");
    writer.line("changed = true;");
    writer.close("");
    writer.line("return changed;");
    writer.close("");
    writer.line("");
}

void emit_window_prelude(CppWriter& writer, const ListTemplate& list) {
    const bool always = list.node->loop->windowing == "on";
    writer.line("// Windowed list: the rows that exist are [lo, hi) of the source.");
    writer.line("const std::size_t tessera_total = tessera_position;");
    writer.line(std::string("const bool tessera_small = ") +
                (always ? "tessera_total == 0;"
                        : "tessera_total <= tessera::ui::virtualization::kWindowedListThreshold;"));
    writer.line("std::size_t tessera_lo = 0;");
    writer.line("std::size_t tessera_hi = tessera_total;");
    writer.line("bool tessera_windowed = false;");
    writer.open("if (" + member(list, "win_") + ")");
    writer.open("if (tessera_small)");
    writer.open("if (" + member(list, "fallback_") + " != " + kSmall + ")");
    writer.line(member(list, "fallback_") + " = " + kSmall + ";");
    writer.line(
        "tessera::ui::count_windowing_fallback(tessera::ui::WindowingFallback::SmallList);");
    writer.close("");
    writer.close("");
    writer.line("else {");
    ++writer.indent;
    writer.open("if (" + member(list, "fallback_") + " == " + kSmall + ")");
    writer.line(member(list, "fallback_") + " = 0;");
    writer.close("");
    writer.line("tessera_windowed = true;");
    writer.open("if (!" + member(list, "geom_") + " || " + member(list, "geom_") +
                "->capacity() < tessera_total)");
    writer.line(member(list, "geom_") +
                " = std::make_unique<"
                "tessera::ui::virtualization::ItemGeometry>("
                "tessera::ui::virtualization::ItemGeometry::Config{tessera_total + "
                "tessera_total / 2 + 16, " +
                member(list, "estimate_") + ", " + member(list, "gap_") + "});");
    writer.close("");
    writer.open("if (" + member(list, "geom_") + "->item_count() != tessera_total)");
    writer.line("(void)" + member(list, "geom_") + "->set_count(tessera_total);");
    writer.close("");
    writer.open("if (" + member(list, "hi_") + " > " + member(list, "lo_") + ")");
    writer.line("tessera_lo = " + member(list, "lo_") + " < tessera_total ? " +
                member(list, "lo_") + " : tessera_total;");
    writer.line("tessera_hi = " + member(list, "hi_") + " < tessera_total ? " +
                member(list, "hi_") + " : tessera_total;");
    writer.open("if (tessera_hi < tessera_lo)");
    writer.line("tessera_hi = tessera_lo;");
    writer.close("");
    writer.close("");
    writer.line("else {");
    writer.line(
        "    tessera_hi = tessera_total < tessera::ui::virtualization::kWindowedInitialRows");
    writer.line("                     ? tessera_total");
    writer.line("                     : tessera::ui::virtualization::kWindowedInitialRows;");
    writer.line("}");
    --writer.indent;
    writer.line("}");
    writer.close("");
    writer.line(member(list, "active_") + " = tessera_windowed;");
    writer.line(member(list, "lo_") + " = tessera_windowed ? tessera_lo : 0;");
    writer.line(member(list, "hi_") + " = tessera_windowed ? tessera_hi : 0;");
    writer.line("float tessera_before_px = 0.0f;");
    writer.line("float tessera_after_px = 0.0f;");
    writer.open("if (tessera_windowed)");
    writer.line("const auto tessera_spacers = tessera::ui::virtualization::windowed_spacers(*" +
                member(list, "geom_") + ", {tessera_lo, tessera_hi});");
    writer.line("tessera_before_px = tessera_spacers.before;");
    writer.line("tessera_after_px = tessera_spacers.after;");
    writer.close("");
    writer.line("const std::size_t tessera_lead = tessera_windowed && tessera_lo > 0 ? 1 : 0;");
    writer.line("tessera_order = tessera::ui::effect_hash(tessera_order, "
                "static_cast<int>(tessera_lo));");
    writer.line("tessera_order = tessera::ui::effect_hash(tessera_order, "
                "static_cast<int>(tessera_hi));");
    writer.line("tessera_order = tessera::ui::effect_hash(tessera_order, tessera_windowed);");
}

namespace {

std::string spacer_call(const ListTemplate& list, bool before, const std::string& at,
                        const std::string& present, const std::string& px,
                        const std::string& parent = "parent") {
    const std::string which = before ? "before" : "after";
    const std::string id = "static_cast<tessera::ui::NodeId>(node_id_base_ + " +
                           std::to_string(2 * list.ordinal + (before ? 1 : 2)) +
                           "ull * kItemIdStride)";
    return "apply_window_spacer(" + parent + ", " + at + ", " + present + ", " + px + ", " + id +
           ", " + member(list, which + "_owned_") + ", " + member(list, which + "_") + ", " +
           member(list, which + "_px_") + ", " + member(list, which + "_text_") + ")";
}

} // namespace

void emit_window_spacer_before_rows(CppWriter& writer, const ListTemplate& list) {
    writer.line("// The spacer before the rows goes in first, so the rows land after it.");
    writer.line("(void)" +
                spacer_call(list, true, "insert_at", "tessera_lead != 0", "tessera_before_px") +
                ";");
}

void emit_window_spacers_after_rows(CppWriter& writer, const ListTemplate& list) {
    writer.line("// Spacer extents follow the geometry even when the range did not move.");
    writer.line("(void)" +
                spacer_call(list, true, "insert_at", "tessera_lead != 0", "tessera_before_px") +
                ";");
    writer.line("(void)" +
                spacer_call(list, false, "insert_at + tessera_lead + " + member(list, "count_"),
                            "tessera_windowed && tessera_hi < tessera_total", "tessera_after_px") +
                ";");
}

bool emit_window_sync(CppWriter& writer, const ir::Component& component, const DynamicPlan& plan,
                      std::string& error) {
    if (!plan_has_windowed_lists(plan)) {
        return true;
    }
    writer.open("bool " + component.name + "::sync_windowed_lists()");
    writer.line("bool tessera_changed = false;");
    for (const ListTemplate& list : plan.lists) {
        if (!list_is_windowed(list)) {
            continue;
        }
        std::string source;
        if (!list_source_text(list, component, source, error)) {
            return false;
        }
        const std::string ordinal = std::to_string(list.ordinal);
        const auto m = [&](std::string_view suffix) { return member(list, suffix); };
        writer.open("if (" + m("parent_") + " != nullptr && " + m("active_") + " && " + m("geom_") +
                    ")");
        writer.line("tessera::ui::Node& tessera_parent = *" + m("parent_") + ";");
        writer.line("tessera::ui::WindowingProbe tessera_probe = "
                    "tessera::ui::probe_windowing(tessera_parent);");
        writer.open("if (tessera_probe.fallback == tessera::ui::WindowingFallback::NoViewport)");
        writer.line(
            "// The scroller has no extent yet (hidden, or not laid out): keep the window.");
        writer.close("");
        writer.line("else if (tessera_probe.fallback != tessera::ui::WindowingFallback::None) {");
        ++writer.indent;
        writer.line(m("win_") + " = false;");
        writer.line(m("fallback_") + " = static_cast<std::uint8_t>(tessera_probe.fallback);");
        writer.line("tessera::ui::count_windowing_fallback(tessera_probe.fallback);");
        writer.line("apply_list_" + ordinal + "(tessera_parent, " + m("insert_at_") + ");");
        writer.line("tessera_changed = true;");
        --writer.indent;
        writer.line("} else {");
        ++writer.indent;
        writer.line("auto& tessera_geom = *" + m("geom_") + ";");
        writer.line("const tessera::ui::Node* tessera_head = " + m("before_") + " != nullptr ? " +
                    m("before_") + " : (" + m("count_") + " > 0 ? " + m("items_") +
                    "[0].root : " + m("after_") + ");");
        writer.open("if (tessera_head != nullptr)");
        writer.line(
            "const float tessera_origin = tessera::ui::content_top_in(*tessera_probe.scroller, "
            "*tessera_head) - (" +
            m("before_") +
            " != nullptr ? 0.0f : "
            "tessera_geom.item_offset(" +
            m("first_") + "));");
        writer.line("const float tessera_view_start = tessera_probe.scroll > tessera_origin ? "
                    "tessera_probe.scroll - tessera_origin : 0.0f;");
        writer.line(
            "const std::size_t tessera_anchor = tessera_geom.index_at_offset(tessera_view_start);");
        writer.line("float tessera_anchor_before = tessera_geom.item_offset(tessera_anchor);");
        writer.line("// The reference row is read from the committed layout (the first realized "
                    "row that ends");
        writer.line(
            "// below the viewport top), not from the estimates: it is where the user is looking.");
        writer.line("std::size_t tessera_anchor_row = tessera_anchor;");
        writer.open("for (std::size_t tessera_k = 0; tessera_k < " + m("count_") +
                    "; ++tessera_k)");
        writer.line("const tessera::ui::Node& tessera_surface = tessera::ui::row_surface(*" +
                    m("items_") + "[tessera_k].root);");
        writer.line(
            "const float tessera_top = tessera::ui::content_top_in(*tessera_probe.scroller, "
            "tessera_surface) - tessera_origin;");
        writer.open("if (tessera_surface.bounds().height > 0.0f && tessera_top + "
                    "tessera_surface.bounds().height > tessera_view_start)");
        writer.line("tessera_anchor_row = " + m("first_") + " + tessera_k;");
        writer.line("tessera_anchor_before = tessera_top;");
        writer.line("break;");
        writer.close("");
        writer.close("");
        writer.open("if (tessera_probe.gap != tessera_geom.gap())");
        writer.line("(void)tessera_geom.reseed(tessera_geom.estimate_main(), tessera_probe.gap);");
        writer.line(m("gap_") + " = tessera_probe.gap;");
        writer.close("");
        writer.open("for (std::size_t tessera_k = 0; tessera_k < " + m("count_") +
                    "; ++tessera_k)");
        writer.line("const float tessera_h = tessera::ui::row_surface(*" + m("items_") +
                    "[tessera_k].root).bounds().height;");
        writer.open("if (!(tessera_h > 0.0f))");
        writer.line("continue;");
        writer.close("");
        writer.open("if (!" + m("seeded_") + ")");
        writer.line("// The first measured row is the estimate for every row not measured yet.");
        writer.line(m("seeded_") + " = true;");
        writer.line(m("estimate_") + " = tessera_h;");
        writer.line("(void)tessera_geom.reseed(tessera_h, tessera_geom.gap());");
        writer.close("");
        writer.line("(void)tessera_geom.refine_measure(" + m("first_") +
                    " + tessera_k, tessera_h);");
        writer.close("");
        writer.line("const float tessera_shift = tessera_geom.item_offset(tessera_anchor_row) - "
                    "tessera_anchor_before;");
        writer.open("if (tessera_view_start > 0.0f && tessera_shift != 0.0f)");
        writer.line(
            "// A row above the viewport measured differently: keep the anchor row in place.");
        writer.line("(void)tessera::ui::shift_scroll_y(*tessera_probe.scroller, tessera_shift);");
        writer.line("tessera_probe.scroll += tessera_shift;");
        writer.close("");
        writer.line("const auto tessera_window = tessera::ui::virtualization::windowed_range("
                    "tessera_geom, {tessera_probe.scroll, tessera_probe.viewport, "
                    "tessera_origin, tessera::ui::virtualization::kWindowedOverscanPx});");
        writer.open("if (tessera_window.valid)");
        writer.line("auto tessera_range = tessera_window.range;");
        writer.line("const std::size_t tessera_all = " + source + ".size();");
        writer.open("if (" + m("pin_") + " != static_cast<std::size_t>(-1))");
        writer.line("// A row asked for by ensure_list_" + ordinal +
                    "_row stays until the user scrolls.");
        writer.line("const bool tessera_have = " + m("pin_") + " >= " + m("first_") + " && " +
                    m("pin_") + " < " + m("first_") + " + " + m("count_") + ";");
        writer.open("if (tessera_have && " + m("pin_scroll_") + " < 0.0f)");
        writer.line(m("pin_scroll_") + " = tessera_probe.scroll;");
        writer.close("");
        writer.open("else if (tessera_have && (tessera_probe.scroll - " + m("pin_scroll_") +
                    " > 1.0f || " + m("pin_scroll_") + " - tessera_probe.scroll > 1.0f))");
        writer.line(m("pin_") + " = static_cast<std::size_t>(-1);");
        writer.line(m("pin_scroll_") + " = -1.0f;");
        writer.close("");
        writer.open("if (" + m("pin_") + " != static_cast<std::size_t>(-1))");
        writer.line(
            "const auto tessera_pin = tessera::ui::virtualization::pin_row(tessera_range, " +
            m("pin_") + ", tessera_all);");
        writer.line("tessera_range = tessera_pin.range;");
        writer.open("if (!tessera_pin.pinned && !(" + m("pin_") + " >= tessera_range.first && " +
                    m("pin_") + " < tessera_range.last))");
        writer.line("// Out of the list, or too far to realize everything in between.");
        writer.line(m("pin_") + " = static_cast<std::size_t>(-1);");
        writer.close("");
        writer.close("");
        writer.close("");
        writer.open("if (tessera_range.first != " + m("lo_") +
                    " || tessera_range.last != " + m("hi_") + ")");
        writer.line(
            "// A row that is about to leave the window keeps its node while it holds focus.");
        writer.open("for (std::size_t tessera_k = 0; tessera_k < " + m("count_") +
                    "; ++tessera_k)");
        writer.line("const std::size_t tessera_idx = " + m("first_") + " + tessera_k;");
        writer.open(
            "if ((tessera_idx < tessera_range.first || tessera_idx >= tessera_range.last) && "
            "tessera::ui::subtree_holds_focus(*" +
            m("items_") + "[tessera_k].root))");
        writer.line("tessera_range = tessera::ui::virtualization::pin_row(tessera_range, "
                    "tessera_idx, tessera_all).range;");
        writer.line("break;");
        writer.close("");
        writer.close("");
        writer.close("");
        writer.line(
            "const auto tessera_sp = tessera::ui::virtualization::windowed_spacers(tessera_geom, "
            "tessera_range);");
        writer.open("if (tessera_range.first != " + m("lo_") +
                    " || tessera_range.last != " + m("hi_") + ")");
        writer.line(m("lo_") + " = tessera_range.first;");
        writer.line(m("hi_") + " = tessera_range.last;");
        writer.line("apply_list_" + ordinal + "(tessera_parent, " + m("insert_at_") + ");");
        writer.line("tessera_changed = true;");
        writer.close("");
        writer.line("else {");
        ++writer.indent;
        writer.line("const std::size_t tessera_lead = " + m("lo_") + " > 0 ? 1 : 0;");
        writer.line("const bool tessera_a = " +
                    spacer_call(list, true, m("insert_at_"), "tessera_lead != 0",
                                "tessera_sp.before", "tessera_parent") +
                    ";");
        writer.line("const bool tessera_b = " +
                    spacer_call(list, false, m("insert_at_") + " + tessera_lead + " + m("count_"),
                                m("hi_") + " < " + source + ".size()", "tessera_sp.after",
                                "tessera_parent") +
                    ";");
        writer.line("tessera_changed = tessera_changed || tessera_a || tessera_b;");
        --writer.indent;
        writer.line("}");
        writer.close("");
        writer.close("");
        --writer.indent;
        writer.line("}");
        writer.close("");
    }
    writer.line("return tessera_changed;");
    writer.close("");
    writer.line("");
    for (const ListTemplate& list : plan.lists) {
        if (!list_is_windowed(list)) {
            continue;
        }
        const std::string n = std::to_string(list.ordinal);
        const auto m = [&](std::string_view suffix) { return member(list, suffix); };
        writer.open("bool " + component.name + "::scroll_list_" + n +
                    "_to(std::size_t index, float align)");
        writer.line("if (" + m("parent_") + " == nullptr || !" + m("active_") + " || !" +
                    m("geom_") + " || index >= " + m("geom_") + "->item_count())");
        writer.line("    return false;");
        writer.line("auto& tessera_geom = *" + m("geom_") + ";");
        writer.line("const tessera::ui::WindowingProbe tessera_probe = "
                    "tessera::ui::probe_windowing(*" +
                    m("parent_") + ");");
        writer.line("if (tessera_probe.fallback != tessera::ui::WindowingFallback::None)");
        writer.line("    return false;");
        writer.line("const tessera::ui::Node* tessera_head = " + m("before_") + " != nullptr ? " +
                    m("before_") + " : (" + m("count_") + " > 0 ? " + m("items_") +
                    "[0].root : " + m("after_") + ");");
        writer.line("if (tessera_head == nullptr)");
        writer.line("    return false;");
        writer.line(
            "const float tessera_origin = tessera::ui::content_top_in(*tessera_probe.scroller, "
            "*tessera_head) - (" +
            m("before_") +
            " != nullptr ? 0.0f : "
            "tessera_geom.item_offset(" +
            m("first_") + "));");
        writer.line(
            "const float tessera_target = tessera::ui::virtualization::windowed_scroll_target("
            "tessera_geom, index, tessera_origin, tessera_probe.viewport, align);");
        writer.line("return tessera::ui::shift_scroll_y(*tessera_probe.scroller, "
                    "tessera_target - tessera_probe.scroll);");
        writer.close("");
        writer.line("");
        writer.open("tessera::ui::Node* " + component.name + "::ensure_list_" + n +
                    "_row(std::size_t index)");
        writer.open("if (index >= " + m("first_") + " && index < " + m("first_") + " + " +
                    m("count_") + ")");
        writer.line("return " + m("items_") + "[index - " + m("first_") + "].root;");
        writer.close("");
        writer.open("if (" + m("active_") + " && " + m("parent_") + " != nullptr)");
        writer.line(m("pin_") + " = index;");
        writer.line(m("pin_scroll_") + " = -1.0f;");
        writer.line(m("parent_") + "->mark_dirty(tessera::ui::Dirty::Layout);");
        writer.close("");
        writer.line("return nullptr;");
        writer.close("");
        writer.line("");
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
