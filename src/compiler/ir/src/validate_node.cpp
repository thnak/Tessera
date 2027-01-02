// SPDX-License-Identifier: MIT

// Node tree checks (docs/specs/ir-v1.md sections 3, 3.1, 3.2, 3.3, 3.4, 5 and 5.1).

#include "tessera/compiler/ir/handler_type.hpp"
#include "tessera/compiler/ir/node_kind_traits.hpp"
#include "validate_internal.hpp"

#include <map>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <variant>

namespace tessera::compiler::ir {
namespace {

constexpr int kMaxLoopDepth = 2; // section 5
// Section 3.6: a Text node carries at most this many inline spans and this many bytes of span text.
constexpr std::size_t kMaxInlineSpans = 16;
constexpr std::size_t kMaxSpanTextBytes = 256;

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

// A loop item or index is an action-style local name (subset 10.5 callback parameter).
bool valid_local_name(std::string_view name) {
    if (name.empty()) {
        return false;
    }
    const auto word_start = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$';
    };
    const auto word = [&](char c) { return word_start(c) || (c >= '0' && c <= '9'); };
    if (!word_start(name.front())) {
        return false;
    }
    for (const char c : name) {
        if (!word(c)) {
            return false;
        }
    }
    return true;
}

// --- section 3.6 inline spans ----------------------------------------------------------------

// A span may not change line boxes or advances beyond a smaller font size (elements-basic.md
// section 2.1). `font-size` is allowed: a span below the paragraph's size is a size run
// (docs/design/inline-size-runs.md), which is what `sub`, `sup` and `small` inject. `font-family`
// is inert in V1 (one app face), so it is not a metric override either.
bool is_metric_style(std::string_view name) {
    return name == "letter-spacing" || name == "white-space";
}

bool is_span_prop(std::string_view name) {
    return name == "id" || name == "className" || name == "role" || name == "tag" ||
           starts_with(name, "aria-");
}

struct NodeWalker {
    ValidationContext& context;
    ComponentScope& scope;
    // ADR-066 item 5 (issue #802): context name -> the type its environment entries declare. A
    // provider node's value is validated as a record value when its context is record-typed.
    const std::map<std::string, std::string>* provider_types = nullptr;
    // Section 3.4 and ADR-131: the slots this component placed, by name ("" is `children`).
    std::unordered_set<std::string> placed_slots;

    void walk(const Node& node, const LocalNames& outer, int loop_depth, bool slot_content,
              bool is_root);
    void check_identity(const Node& node);
    void check_shape(const Node& node);
    void check_spans(const Node& node);
    void check_events(const Node& node, const LocalNames& locals);
    void check_condition(const Node& node);
    void check_loop(const Node& node, const LocalNames& outer, int loop_depth);
};

void NodeWalker::check_identity(const Node& node) {
    if (node.id.empty()) {
        context.report("TESSERA_IR_MISSING_ID", "a node has no id", node.source);
    } else if (!scope.node_ids.insert(node.id).second) {
        context.report("TESSERA_IR_DUPLICATE_ID", "duplicate node id `" + node.id + "`",
                       node.source);
    }
    if (node.ui_id.empty()) {
        context.report("TESSERA_IR_MISSING_ID", "node `" + node.id + "` has no uiId", node.source);
    } else if (!context.ui_ids.insert(node.ui_id).second) {
        context.report("TESSERA_IR_DUPLICATE_ID", "uiId `" + node.ui_id + "` is used twice",
                       node.source);
    }
    if (!node.automation_id.empty() && node.automation_id != node.ui_id) {
        context.report("TESSERA_IR_AUTOMATION_ID",
                       "automationId `" + node.automation_id + "` must equal uiId", node.source);
    }
    validate_span(context, node.source, "node `" + node.id + "`");
}

void NodeWalker::check_shape(const Node& node) {
    validate_image_sources(context, node);
    validate_media_sources(context, node);
    // Every per-kind question is answered by the traits table (section 4.3), keyed by the enum, so
    // a kind added to the enum cannot leave a check behind and a missing row is a compile error.
    const NodeKindTraits& traits = node_kind_traits(node.kind);
    const bool custom = traits.has_element;
    const bool component = traits.has_component;
    if (custom && node.element.empty()) {
        context.report("TESSERA_IR_UNRESOLVED",
                       "a CustomElement or Stage3D needs a literal `element`", node.source);
    }
    if (!custom && !node.element.empty()) {
        context.report("TESSERA_IR_MALFORMED", "only a CustomElement or a Stage3D has `element`",
                       node.source);
    }
    validate_node_function_shape(context, node);
    if (component && !node.children.empty()) {
        // Section 3.4 and ADR-131: the caller's content fills slots the target declares.
        validate_slot_content(context, node);
    }
    if (node.kind != NodeKind::Slot && (!node.name.empty() || node.slot_index)) {
        context.report("TESSERA_IR_MALFORMED", "only a Slot has a slot `name` or `index`",
                       node.source);
    }
    if (!node.mount.empty()) {
        if (node.mount != "eager" && node.mount != "idle") {
            context.report("TESSERA_IR_MALFORMED",
                           "`mount` is `eager` or `idle`, not `" + node.mount + "`", node.source);
        } else if (!component || !node.condition) {
            context.report("TESSERA_IR_MALFORMED",
                           "`mount` applies to a Component node with a `condition`", node.source);
        }
    }
    if (!component && !node.component.empty()) {
        context.report("TESSERA_IR_MALFORMED", "only a Component node has `component`",
                       node.source);
    }
    // ADR-066 item 5 (issue #802): a provider is a wrapper the generated base evaluates at build
    // time, so it carries the context name and the value expression and nothing else of its own.
    // The value's type is the context's; the lowering checked it against the context's declared
    // type (a record-typed context takes an object literal, which it lowers to a `record` value),
    // so this position allows a record value exactly as a prop default of the same type is one.
    if (!node.provider.empty()) {
        if (node.provider_value == nullptr) {
            context.report("TESSERA_IR_MALFORMED", "a provider needs its `value` expression",
                           node.source);
        } else if (node.provider_value->kind == ExprKind::HandlerRef ||
                   (node.provider_value->kind == ExprKind::Literal &&
                    std::holds_alternative<Null>(node.provider_value->literal))) {
            // Issue #1612: a direct handler context carries a compile-time handler reference (or
            // null for the no-op handler). The consumer's environment names the context type; the
            // handler reference also carries the spelling, so a provider component with no consumer
            // in the same file still validates.
            std::string expected = node.provider_value->type;
            if (provider_types != nullptr) {
                if (const auto found = provider_types->find(node.provider);
                    found != provider_types->end() && is_handler_type(found->second)) {
                    expected = found->second;
                }
            }
            if (node.provider_value->kind == ExprKind::HandlerRef) {
                validate_handler_ref(context, scope, *node.provider_value, expected, node.source);
            }
        } else {
            validate_expr(context, scope, LocalNames{}, node.provider_value.get(), node.source,
                          true);
        }
    } else if (node.provider_value != nullptr) {
        context.report("TESSERA_IR_MALFORMED", "only a provider node has a `providerValue`",
                       node.source);
    }
    if (component && !node.style.empty()) {
        context.report("TESSERA_IR_MALFORMED",
                       "a Component node carries props, not style (section 3.4)", node.source);
    }
    if (node.text && !traits.has_text) {
        context.report("TESSERA_IR_MALFORMED", "only a Text node has `text`", node.source);
    }
    if (node.presence && !node.condition && !node.loop) {
        context.report("TESSERA_IR_MALFORMED",
                       "`presence` applies to a node with a `condition` or a `loop`", node.source);
    }
    if (node.presence && node.presence->wait && node.loop) {
        context.report("TESSERA_IR_MALFORMED",
                       "`presence.wait` applies to a conditional presence, not a looped node",
                       node.source);
    }
    // A CustomElement, TextInput and TextArea are leaves; a Component node may carry the caller's
    // slot children (section 3.4), validated against the target props by the type pass.
    const bool leaf = traits.is_leaf;
    if (leaf && !node.children.empty()) {
        context.report("TESSERA_IR_LEAF",
                       std::string(node_kind_name(node.kind)) + " must not have children",
                       node.source);
    }
    if (node.kind == NodeKind::ErrorBoundary || node.kind == NodeKind::Suspense) {
        // ADR-067 item 2: a Suspense boundary has the ErrorBoundary shape (one fallback, one child
        // subtree), so the two share one rule instead of drifting apart.
        const std::string kind = std::string(node_kind_name(node.kind));
        if (!node.fallback) {
            context.report("TESSERA_IR_ERROR_BOUNDARY", "an " + kind + " needs a fallback",
                           node.source);
        } else if (node.fallback->condition || node.fallback->loop) {
            context.report("TESSERA_IR_ERROR_BOUNDARY",
                           "an " + kind +
                               " fallback is a static element, not conditional or "
                               "looped (section 5.1)",
                           node.fallback->source);
        }
        if (node.children.size() != 1) {
            context.report("TESSERA_IR_ERROR_BOUNDARY",
                           "an " + kind + " needs exactly one child subtree", node.source);
        }
    } else if (node.fallback) {
        context.report("TESSERA_IR_MALFORMED", "only an ErrorBoundary or a Suspense has a fallback",
                       node.source);
    }
    const bool collection = traits.is_collection;
    if (collection) {
        // Section 3.5: one static template; the data source is the template's loop source.
        if (!node.item_template) {
            context.report("TESSERA_IR_VIRTUAL", "a virtual collection needs an itemTemplate",
                           node.source);
        } else if (!node.item_template->loop) {
            context.report("TESSERA_IR_VIRTUAL",
                           "an itemTemplate carries the loop that names the item and the data",
                           node.item_template->source);
        } else if (node.item_template->condition) {
            context.report("TESSERA_IR_VIRTUAL", "an itemTemplate is static, not conditional",
                           node.item_template->source);
        }
        if (!node.children.empty()) {
            context.report("TESSERA_IR_VIRTUAL",
                           "a virtual collection has an itemTemplate, not children", node.source);
        }
        if (node.loop) {
            context.report("TESSERA_IR_VIRTUAL", "a virtual collection is not itself looped",
                           node.source);
        }
    } else if (node.item_template) {
        context.report("TESSERA_IR_MALFORMED",
                       "only VirtualList and VirtualGrid have an itemTemplate", node.source);
    }
}

void NodeWalker::check_spans(const Node& node) {
    if (!node_kind_traits(node.kind).is_inline_span || node.children.empty()) {
        return;
    }
    if (node.text) {
        context.report("TESSERA_IR_SPAN",
                       "a Text with inline spans carries no `text` of its own (section 3.6)",
                       node.source);
    }
    if (node.children.size() > kMaxInlineSpans) {
        context.report("TESSERA_IR_SPAN",
                       "a Text has at most " + std::to_string(kMaxInlineSpans) + " inline spans",
                       node.source);
    }
    std::size_t text_bytes = 0;
    for (const Node& child : node.children) {
        if (child.kind != NodeKind::Text) {
            context.report("TESSERA_IR_SPAN",
                           "the children of a Text with spans are all spans (section 3.6)",
                           child.source);
            continue;
        }
        std::string_view span_text;
        if (!child.text || !is_literal_string(*child.text, span_text)) {
            context.report("TESSERA_IR_SPAN",
                           "a span has a literal string `text` (V1 has no dynamic span text)",
                           child.source);
        } else {
            text_bytes += span_text.size();
        }
        if (!child.children.empty()) {
            context.report("TESSERA_IR_SPAN", "a span may not contain another span", child.source);
        }
        if (child.condition || child.loop || child.presence || child.key || child.fallback ||
            child.item_template || !child.component.empty() || !child.element.empty()) {
            context.report("TESSERA_IR_SPAN",
                           "a span is a static run: it has no condition, loop, key, fallback, item "
                           "template, component or element",
                           child.source);
        }
        for (const auto& [name, value] : child.props) {
            (void)value;
            if (!is_span_prop(name) &&
                !(name == "tabIndex" && child.props.count("aria-href") != 0)) {
                context.report("TESSERA_IR_SPAN",
                               "`" + name + "` is not a span attribute (section 3.6)",
                               child.source);
            }
        }
        for (const auto& [name, target] : child.events) {
            (void)target;
            if (name != "onClick") {
                context.report("TESSERA_IR_SPAN",
                               "a span supports `onClick` only, not `" + name + "`", child.source);
            }
        }
        for (const auto& [name, value] : child.style) {
            (void)value;
            if (is_metric_style(name)) {
                context.report("TESSERA_IR_SPAN",
                               "a span may not override the metric property `" + name + "`",
                               child.source);
            }
        }
    }
    if (text_bytes > kMaxSpanTextBytes) {
        context.report("TESSERA_IR_SPAN",
                       "inline span text exceeds " + std::to_string(kMaxSpanTextBytes) + " bytes",
                       node.source);
    }
}

void NodeWalker::check_events(const Node& node, const LocalNames& locals) {
    for (const auto& [name, target] : node.events) {
        if (starts_with(target, "bind::")) {
            const auto found = context.bindings.find(target);
            if (found == context.bindings.end() ||
                found->second->component != scope.component->id) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "event `" + name + "` names unknown binding `" + target + "`",
                               node.source);
            } else if (found->second->kind != BindingKind::Event) {
                context.report("TESSERA_IR_BINDING",
                               "event `" + name + "` names `" + target +
                                   "`, which is not an event binding (section 6)",
                               node.source);
            } else {
                context.used_bindings.insert(target);
            }
        } else if (starts_with(target, "handler::")) {
            if (scope.handlers.count(target) == 0) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "event `" + name + "` names unknown handler `" + target + "`",
                               node.source);
            } else {
                validate_handler_captures(context, scope, node, name, target, locals);
            }
        } else if (target == "form::submit" || target == "form::reset") {
            // #1134: the click action of `<button type="submit"|"reset">`; codegen binds it to the
            // controller of the enclosing Form instance.
            if (node.kind != NodeKind::Button || name != "onClick") {
                context.report("TESSERA_IR_MALFORMED",
                               "`" + target + "` is the `onClick` action of a Button only",
                               node.source);
            }
        } else {
            context.report("TESSERA_IR_MALFORMED",
                           "event `" + name + "` must name a bind::, handler:: or form:: action",
                           node.source);
        }
    }
}

void NodeWalker::check_loop(const Node& node, const LocalNames& outer, int loop_depth) {
    const Loop& loop = *node.loop;
    if (loop_depth + 1 > kMaxLoopDepth) {
        context.report("TESSERA_IR_LOOP", "dynamic loops nest at most 2 deep", node.source);
    }
    if (loop.item.empty()) {
        context.report("TESSERA_IR_MALFORMED", "a loop needs an item name", node.source);
    } else if (!valid_local_name(loop.item)) {
        context.report("TESSERA_IR_LOOP", "a loop item must be a local name", node.source);
    }
    if (!loop.index.empty() && (!valid_local_name(loop.index) || loop.index == loop.item)) {
        context.report("TESSERA_IR_LOOP",
                       "a loop index must be a local name different from the item", node.source);
    }
    if (!loop.windowing.empty() && loop.windowing != "auto" && loop.windowing != "on") {
        context.report("TESSERA_IR_LOOP", "a loop's windowing is `auto` or `on` when present",
                       node.source);
    }
    // Section 5: a source is a list `Ref`, or a list-preserving derivation of one (`listFilter`,
    // `listSlice`, `listSort`, `listMap`, `listConcat`, `unique`), or `mapKeys` (a `list<string>`
    // with no innermost ref). A derived source's element type comes from its innermost list or
    // its own expression type; codegen derives it the same way (`loop_source_type`).
    if (!loop.source || !is_list_source(*loop.source)) {
        context.report("TESSERA_IR_UNSUPPORTED",
                       "a loop source must be a list reference or a `filter`/`slice`/`sort`/`map` "
                       "chain, a spread, a Set or `Object.keys`/`Object.values` of one",
                       node.source);
    } else {
        // A constant table of rows, or a filter or slice of one, is the one other place a record
        // value appears.
        const Expr* base = loop.source.get();
        while ((base->kind == ExprKind::ListFilter || base->kind == ExprKind::ListSlice) &&
               !base->operands.empty() && base->operands.front()) {
            base = base->operands.front().get();
        }
        validate_expr(context, scope, outer, loop.source.get(), node.source,
                      !constant_list_element(*base).empty());
    }
    if (!node.key) {
        context.report("TESSERA_IR_LIST_KEY", "a node that carries a loop needs a key",
                       node.source);
    }
}

// Section 3: `condition` is a boolean-valued expression. Types are the type pass; the structural
// part is that a template (always a string) or a non-bool literal cannot be a condition.
void NodeWalker::check_condition(const Node& node) {
    if (!node.condition) {
        return;
    }
    if (node.condition->kind == ExprKind::Template) {
        context.report("TESSERA_IR_CONDITION",
                       "a condition is boolean-valued; a template is a string", node.source);
    } else if (node.condition->kind == ExprKind::Literal &&
               !std::holds_alternative<bool>(node.condition->literal)) {
        context.report("TESSERA_IR_CONDITION", "a condition literal must be a bool", node.source);
    }
}

// `slot_content` is true for a direct child of a Component node: the caller's slot content.
void NodeWalker::walk(const Node& node, const LocalNames& outer, int loop_depth, bool slot_content,
                      bool is_root) {
    check_identity(node);
    check_shape(node);
    check_spans(node);
    validate_fragment_node(context, node, is_root);
    if (node.kind == NodeKind::Overlay) {
        validate_overlay_node(context, scope, node, loop_depth, is_root);
    }
    if (node.kind == NodeKind::Slot) {
        // Section 3.4 and ADR-131: each slot placed once, never the root or in a loop template.
        // A Slot inside another component's slot content forwards this component's slot.
        validate_slot_node(context, scope, node, SlotWalk{outer, loop_depth, is_root, slot_content},
                           placed_slots);
    } else if (!node.slot.empty() && !slot_content) {
        context.report("TESSERA_IR_SLOT",
                       "only a child of a Component node fills a named slot (`slot`)", node.source);
    }
    validate_stage_node(context, node);
    validate_flow_figure_node(context, node);

    LocalNames locals = outer;
    if (node.loop) {
        check_loop(node, outer, loop_depth);
        locals.push_back(node.loop->item);
        if (!node.loop->index.empty()) {
            locals.push_back(node.loop->index);
        }
        ++loop_depth;
    } else if (node.key && node.key->kind != ExprKind::Literal) {
        context.report("TESSERA_IR_MALFORMED", "a key outside a loop must be a literal",
                       node.source);
    }
    // After the loop names are in scope: a template root's own events read its item and index.
    check_events(node, locals);
    if (node.key) {
        validate_expr(context, scope, locals, node.key.get(), node.source);
    }
    for (const auto& [name, value] : node.props) {
        if (value != nullptr && node_kind_traits(node.kind).has_component &&
            validate_component_record_prop(context, scope, locals, node, name, *value)) {
            continue;
        }
        context.stage_props = node.kind == NodeKind::Stage3D;
        require_expr(context, scope, locals, value.get(), node.source, "prop `" + name + "`",
                     node.kind == NodeKind::Image && name == "sources");
        context.stage_props = false;
    }
    for (const auto& [name, value] : node.style) {
        require_expr(context, scope, locals, value.get(), node.source, "style `" + name + "`");
    }
    validate_expr(context, scope, locals, node.text.get(), node.source);
    check_condition(node);
    validate_expr(context, scope, locals, node.condition.get(), node.source);
    validate_node_function_exprs(context, scope, locals, node);
    // The children of a Component node are the caller's slot content (section 3.4).
    const bool children_are_content = node_kind_traits(node.kind).takes_slot_children;
    for (const auto& child : node.children) {
        walk(child, locals, loop_depth, children_are_content, false);
    }
    if (node.fallback) {
        walk(*node.fallback, locals, loop_depth, false, false);
    }
    if (node.item_template) {
        walk(*node.item_template, locals, loop_depth, false, false);
    }
}

} // namespace

void validate_node_tree(ValidationContext& context, ComponentScope& scope, const Node& root,
                        const std::map<std::string, std::string>& provider_types) {
    NodeWalker walker{context, scope, &provider_types, {}};
    walker.walk(root, {}, 0, false, true);
}

} // namespace tessera::compiler::ir
