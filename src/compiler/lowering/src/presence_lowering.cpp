// SPDX-License-Identifier: MIT

// ADR-139 / element-transitions-v1 section 3.1-3.2: `AnimatePresence` is a library component the
// compiler recognizes. It owns no node and no layout box; it marks each direct conditional or
// keyed-loop child with the additive IR `presence: {layout, initial}` field, warns for a direct
// child that can never leave (`TESSERA_PRESENCE_CHILD`), and falls `mode="wait"` back to `sync`
// with `TESSERA_PRESENCE_WAIT` when the children are not alternatives.

#include "node_lowering_internal.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

bool is_presence_tag(std::string_view tag) {
    return tag == "AnimatePresence";
}

void note_presence_warning(NodeState& state, std::string_view code, std::string message,
                           jsx::Span span) {
    for (const jsx::Diagnostic& seen : state.warnings) {
        if (seen.code == code && seen.span.span.offset == span.offset) {
            return;
        }
    }
    state.warnings.push_back(jsx::Diagnostic{code,
                                             jsx::Severity::Warning,
                                             std::move(message),
                                             state.context.source_map.resolve(span),
                                             {},
                                             std::nullopt,
                                             std::string(state.context.file)});
}

// A string prop value written as `"x"` or `{"x"}`. Null after reporting; `flag_ok` allows a bare
// boolean prop (`initial`).
std::optional<std::string> presence_string_prop(NodeState& state,
                                                const jsx::JsxAttribute& attribute, bool flag_ok) {
    if (attribute.kind == jsx::JsxAttrKind::String) {
        return attribute.string_value;
    }
    if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr != nullptr &&
        attribute.expr->kind == jsx::ExprKind::String) {
        return attribute.expr->text;
    }
    if (flag_ok && attribute.kind == jsx::JsxAttrKind::Flag) {
        return std::nullopt;
    }
    fail_node(state, "TESSERA_IR_UNSUPPORTED",
              "`" + attribute.name + "` of `<AnimatePresence>` must be a literal", attribute.span);
    return std::nullopt;
}

bool parse_presence_attributes(NodeState& state, const jsx::JsxNode& element,
                               ir::Presence& presence) {
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        if (attribute.kind == jsx::JsxAttrKind::Spread) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`<AnimatePresence>` does not accept spread attributes", attribute.span);
            return false;
        }
        if (attribute.name == "initial") {
            if (attribute.kind == jsx::JsxAttrKind::Flag) {
                presence.initial = true;
                continue;
            }
            if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr != nullptr &&
                attribute.expr->kind == jsx::ExprKind::Boolean) {
                presence.initial = attribute.expr->boolean;
                continue;
            }
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`initial` of `<AnimatePresence>` must be a boolean literal", attribute.span,
                      "write `initial={true}` or `initial={false}`");
            return false;
        }
        if (attribute.name == "layout") {
            const std::optional<std::string> value = presence_string_prop(state, attribute, false);
            if (state.error) {
                return false;
            }
            if (!value || (*value != "keep" && *value != "pop")) {
                fail_node(state, "TESSERA_IR_UNSUPPORTED",
                          "`layout` of `<AnimatePresence>` must be `keep` or `pop`",
                          attribute.span);
                return false;
            }
            presence.layout = *value == "pop" ? ir::PresenceLayout::Pop : ir::PresenceLayout::Keep;
            continue;
        }
        if (attribute.name == "mode") {
            const std::optional<std::string> value = presence_string_prop(state, attribute, false);
            if (state.error) {
                return false;
            }
            if (!value || (*value != "sync" && *value != "wait")) {
                fail_node(state, "TESSERA_IR_UNSUPPORTED",
                          "`mode` of `<AnimatePresence>` must be `sync` or `wait`", attribute.span);
                return false;
            }
            presence.wait = *value == "wait";
            continue;
        }
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`<AnimatePresence>` takes only `initial`, `layout` and `mode`, not `" +
                      attribute.name + "`",
                  attribute.name_span);
        return false;
    }
    return true;
}

bool is_whitespace_text(const jsx::JsxNode& node) {
    if (node.text.empty()) {
        return true;
    }
    for (const char c : node.text) {
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
            return false;
        }
    }
    return true;
}

void note_non_leaving_child(NodeState& state, const ChildItem& item) {
    jsx::Span span = item.node != nullptr ? item.node->span : jsx::Span{};
    std::string what = "a child";
    if (item.kind == ChildItem::Kind::Element && item.node != nullptr) {
        span = item.node->tag_span;
        what = "`<" + item.node->tag + ">`";
    } else if (item.kind == ChildItem::Kind::Text && item.node != nullptr) {
        if (is_whitespace_text(*item.node)) {
            return;
        }
        what = "text";
    } else if (item.kind == ChildItem::Kind::Slot) {
        what = "a slot";
    } else if (item.kind == ChildItem::Kind::Expression) {
        what = "an expression";
    }
    note_presence_warning(state, "TESSERA_PRESENCE_CHILD",
                          "`<AnimatePresence>` child " + what +
                              " has neither a condition nor a loop, so it is never removed",
                          span);
}

} // namespace

bool is_presence_wrapper(const jsx::JsxNode& element) {
    return element.kind == jsx::JsxKind::Element && is_presence_tag(element.tag);
}

bool flatten_presence_children(NodeState& state, const jsx::JsxNode& element,
                               std::vector<ChildItem>& items, bool reject_fragments) {
    if (state.presence_depth > 0) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`<AnimatePresence>` cannot nest inside another `<AnimatePresence>`",
                  element.tag_span, "use one presence at the level whose children enter and leave");
        return false;
    }
    ir::Presence presence;
    if (!parse_presence_attributes(state, element, presence)) {
        return false;
    }
    std::vector<ChildItem> inner;
    ++state.presence_depth;
    const bool ok = flatten_children(state, element, inner, reject_fragments);
    --state.presence_depth;
    if (!ok) {
        return false;
    }
    // `mode="wait"` sequences alternatives: exactly one conditional child expression. Several
    // simultaneous children, a keyed loop or a static child fall back to `sync` with a warning.
    if (presence.wait &&
        !(inner.size() == 1 && inner.front().kind == ChildItem::Kind::Conditional)) {
        note_presence_warning(state, "TESSERA_PRESENCE_WAIT",
                              "`mode=\"wait\"` needs alternative conditional children; falling "
                              "back to `sync`",
                              element.tag_span);
        presence.wait = false;
    }
    for (ChildItem& item : inner) {
        if (item.kind == ChildItem::Kind::Conditional || item.kind == ChildItem::Kind::Loop) {
            item.presence = presence;
        } else {
            note_non_leaving_child(state, item);
        }
        items.push_back(std::move(item));
    }
    return true;
}

std::optional<ir::Node> lower_presence_root(NodeState& state, const jsx::JsxNode& element) {
    // A returned `<AnimatePresence>` is the multi-root Fragment of the nodes it controls: it has
    // no box of its own (ADR-133 + ADR-139).
    ir::Node fragment;
    fragment.kind = ir::NodeKind::Fragment;
    fragment.id = next_node_id(state);
    fragment.source = to_source_span(state.context.source_map, element.span, state.context.file);
    std::vector<ChildItem> items;
    if (!flatten_presence_children(state, element, items, false)) {
        return std::nullopt;
    }
    if (!append_runs_and_elements(state, items, fragment)) {
        return std::nullopt;
    }
    if (fragment.children.empty()) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`<AnimatePresence>` root needs at least one conditional or looped child",
                  element.span);
        return std::nullopt;
    }
    for (const ir::Node& child : fragment.children) {
        if (child.kind == ir::NodeKind::Slot || child.kind == ir::NodeKind::Overlay ||
            child.kind == ir::NodeKind::Suspense) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "an `<AnimatePresence>` root cannot hold a `" +
                          std::string(ir::node_kind_name(child.kind)) + "`",
                      element.span);
            return std::nullopt;
        }
    }
    return fragment;
}

} // namespace tessera::compiler::lowering::internal
