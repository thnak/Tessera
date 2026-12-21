// SPDX-License-Identifier: MIT

// Slice 7 entry point: the returned JSX element of one analysed component becomes the IR node tree
// of docs/specs/ir-v1.md section 3, on top of the slice 6 hook and binding data.

#include "node_lowering_internal.hpp"
#include "record_internal.hpp"
#include "tessera/compiler/ir/handler_type.hpp"
#include "tessera/compiler/lowering/source_span.hpp"
#include "windowing.hpp"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

// ADR-151: whether any action in `actions`, at any depth, starts a view transition.
bool starts_view_transition(const std::vector<ir::Action>& actions) {
    for (const ir::Action& action : actions) {
        if (action.kind == ir::ActionKind::ViewTransition) {
            return true;
        }
        bool nested = false;
        ir::for_each_child_list(action, [&](const std::vector<ir::Action>& list) {
            nested = nested || starts_view_transition(list);
        });
        if (nested) {
            return true;
        }
    }
    return false;
}

// ADR-151: an inline handler is lowered in its own state, so the implicit `ViewTransitionHost`
// requirement of a `startViewTransition` in one is added here, once the handlers are final.
void add_view_transition_host_for_handlers(std::vector<ir::Service>& services,
                                           const std::vector<ir::Handler>& handlers) {
    for (const ir::Service& service : services) {
        if (service.id == "svc::view_transition_host") {
            return;
        }
    }
    for (const ir::Handler& handler : handlers) {
        if (starts_view_transition(handler.actions)) {
            services.push_back(ir::Service{"svc::view_transition_host", "view_transition_host",
                                           "tessera::appfw::ViewTransitionHost",
                                           "tessera/appfw/view_transition_host.hpp", handler.source,
                                           "tessera.view_transitions"});
            return;
        }
    }
}

// A name comes from `aria-label`, or from text anywhere in the subtree (the accessible name of a
// button-like role is its content, docs/specs/accessibility-v1.md section 2 name precedence).
bool has_accessible_name(const ir::Node& node) {
    if (node.props.find("aria-label") != node.props.end() || node.text != nullptr) {
        return true;
    }
    return std::any_of(node.children.begin(), node.children.end(),
                       [](const ir::Node& child) { return has_accessible_name(child); });
}

// Issue #226: a focusable `View`/`Text` (`tabIndex`) must declare semantics, because inference is
// allowed only for text and labels (accessibility-v1 G-18). `autoFocus` has no meaning without a
// focusable node.
bool check_focusable_semantics(NodeState& state, const jsx::JsxNode& element,
                               const ir::Node& node) {
    const bool focusable = node.props.find("tabIndex") != node.props.end();
    if (node.props.find("autoFocus") != node.props.end() && !focusable) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED", "`autoFocus` needs `tabIndex` on the same node",
                  element.span, "add `tabIndex={0}`");
        return false;
    }
    if (!focusable) {
        return true;
    }
    if (node.props.find("role") == node.props.end()) {
        fail_node(state, "TESSERA_JSX_FOCUSABLE_NO_ROLE",
                  "a focusable node must declare its role: inference is allowed only for text and "
                  "labels",
                  element.span, "add `role=\"button\"` (or the role that matches the control)");
        return false;
    }
    if (!has_accessible_name(node)) {
        fail_node(state, "TESSERA_JSX_FOCUSABLE_NO_NAME",
                  "a focusable node must have an accessible name", element.span,
                  "add `aria-label=\"...\"` or put text inside the node");
        return false;
    }
    return true;
}

// True when a whitespace-separated class list holds a token of the reserved `tsr-` prefix
// (ADR-059 section 2): that prefix names the tag classes the analysis adds, not author classes.
bool has_reserved_class(std::string_view list) {
    std::size_t at = 0;
    while (at < list.size()) {
        while (at < list.size() && (list[at] == ' ' || list[at] == '\t' || list[at] == '\n')) {
            ++at;
        }
        const std::size_t begin = at;
        while (at < list.size() && list[at] != ' ' && list[at] != '\t' && list[at] != '\n') {
            ++at;
        }
        if (list.substr(begin, at - begin).starts_with("tsr-")) {
            return true;
        }
    }
    return false;
}

// ADR-059 section 2 (issue #1211): a node resolved from a lowercase HTML tag carries the reserved
// class `tsr-<tag>`, first in its list, so a stylesheet can target the tag the way a browser's
// user-agent sheet does. A literal list is extended at compile time; a dynamic one is prefixed by a
// string concatenation, so the class is present whatever the expression yields.
void add_reserved_tag_class(const ElementInfo& info, ir::Node& node) {
    if (info.alias_tag.empty() || info.row == nullptr || !info.row->accepts_class_name) {
        return;
    }
    const std::string reserved = "tsr-" + std::string(info.alias_tag);
    const auto found = node.props.find("className");
    if (found == node.props.end() || !found->second) {
        node.props["className"] = ir::make_literal(reserved);
        return;
    }
    if (found->second->kind == ir::ExprKind::Literal) {
        if (const auto* text = std::get_if<std::string>(&found->second->literal)) {
            found->second = ir::make_literal(text->empty() ? reserved : reserved + " " + *text);
            return;
        }
    }
    found->second =
        ir::make_binary("+", ir::make_literal(reserved + " "), std::move(found->second));
}

// An author `className` literal may not use the reserved `tsr-` prefix.
bool check_reserved_class(NodeState& state, const ir::Node& node, jsx::Span span) {
    const auto found = node.props.find("className");
    if (found == node.props.end() || !found->second ||
        found->second->kind != ir::ExprKind::Literal) {
        return true;
    }
    const auto* text = std::get_if<std::string>(&found->second->literal);
    if (text == nullptr || !has_reserved_class(*text)) {
        return true;
    }
    fail_node(state, "TESSERA_JSX_RESERVED_CLASS",
              "the `tsr-` class prefix is reserved for the classes the compiler adds to HTML tags",
              span,
              "rename the class; `.tsr-<tag>` may be written in a stylesheet to target a tag");
    return false;
}

// Alias defaults inside a Text span (issue #229): injected props (`a` -> role=link) and the
// injected run style (`b` -> font-weight: 700). Explicit attributes and inline style declarations
// win, so a default is only added when the slot is still empty.
void apply_alias_defaults(const ElementInfo& info, ir::Node& node) {
    if (!info.alias_tag.empty() && node.props.find("tag") == node.props.end()) {
        node.props.emplace("tag", ir::make_literal(std::string(info.alias_tag)));
    }
    add_reserved_tag_class(info, node);
    for (const schema::AliasInject& inject : info.inject) {
        const std::string name(inject.name);
        if (node.props.find(name) == node.props.end()) {
            node.props.emplace(name, ir::make_literal(std::string(inject.value)));
        }
    }
    for (const schema::AliasStyle& style : info.style_defaults) {
        const std::string name(style.property);
        if (node.style.find(name) == node.style.end()) {
            node.style.emplace(name, ir::make_literal(std::string(style.value)));
        }
    }
}

} // namespace

std::optional<ir::Node> make_node(NodeState& state, const jsx::JsxNode& element) {
    // Issue #1140 item 1: the wrapped pair. A `<label>` inside a form whose ONE element child is a
    // bare `<input>` carrying form attributes becomes the synthesized Field directly, before the
    // label's Text/span rules see the input. Anything else about the label (a second input, text
    // after it) is not a pair and keeps the ordinary lowering, which reports the attribute.
    if (element.tag == "label" && state.span_depth == 0) {
        const jsx::JsxNode* input = nullptr;
        std::size_t element_children = 0;
        for (const jsx::JsxPtr& child : element.children) {
            if (child && child->kind == jsx::JsxKind::Element) {
                ++element_children;
                if (child->tag == "input") {
                    input = child.get();
                }
            }
        }
        if (element_children == 1 && input != nullptr) {
            ir::Node field;
            if (lower_native_field(state, element, *input, state.form_depth > 0, field)) {
                return field;
            }
            if (state.error) {
                return std::nullopt;
            }
            // No form attributes: an ordinary label holding an input keeps the span rejection.
        }
    }
    if (is_shared_element_tag(state, element)) {
        return lower_shared_element(state, element);
    }
    // ADR-126: `<Stage>` owns its whole subtree of catalog elements.
    if (is_stage_element(state, element)) {
        return lower_stage_node(state, element);
    }
    // ADR-135: `<FlowFigure>` owns its whole subtree of data items.
    if (is_flow_figure_element(state, element)) {
        return lower_flow_figure_node(state, element);
    }
    std::optional<ElementInfo> info = resolve_element(state, element);
    if (!info) {
        return std::nullopt;
    }
    ir::Node node;
    node.kind = info->kind;
    node.id = next_node_id(state);
    node.source = to_source_span(state.context.source_map, element.span, state.context.file);
    // Issue #1432 slice 6: `<CustomElement>` has its own attribute and children lowering (the
    // manifest supplies the props and events, not the schema row).
    if (info->kind == ir::NodeKind::CustomElement) {
        if (!lower_custom_element_node(state, element, *info, node)) {
            return std::nullopt;
        }
        return node;
    }
    if (!info->provider.empty()) {
        // ADR-066 item 5 (issue #802): a `<Ctx.Provider value={...}>` wrapper. The node is a View
        // holding the provided subtree; the provider fields name the context and carry the value,
        // which must be a pure expression of this component's props and state. No other attribute
        // exists on a provider, and the wrapper has no style or key of its own.
        node.provider = info->provider;
        const jsx::JsxAttribute* value = nullptr;
        for (const jsx::JsxAttribute& attribute : element.attributes) {
            if (attribute.name == "value") {
                value = &attribute;
                break;
            }
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "a `<" + element.tag + ">` provider carries only `value`", attribute.span);
            return std::nullopt;
        }
        if (value == nullptr) {
            fail_node(state, "TESSERA_IR_MALFORMED",
                      "a `<" + element.tag + ">` provider needs its `value`", element.tag_span);
            return std::nullopt;
        }
        if (value->kind != jsx::JsxAttrKind::Expression || value->expr == nullptr) {
            fail_node(state, "TESSERA_IR_MALFORMED",
                      "the `value` of a `<" + element.tag +
                          ">` provider is an expression attribute",
                      value->span);
            return std::nullopt;
        }
        // The value's type is the context's: a record-typed context takes an object literal, which
        // lowers to an `ir::Record` â€” the same rule a record-typed prop default follows (ADR-051
        // slice 3) â€” and a primitive context takes an ordinary pure expression.
        const rules::ContextInfo* declared =
            state.context.analyzed != nullptr ? state.context.analyzed->find_context(info->provider)
                                              : nullptr;
        const ir::RecordType* record = nullptr;
        if (declared != nullptr && state.context.records != nullptr) {
            if (const std::optional<std::string_view> name =
                    record_name_of(*state.context.records, declared->ir_type)) {
                record = find_record(*state.context.records, *name);
            }
        }
        if (record != nullptr) {
            if (!lower_provider_record_value(state, *record, *value->expr, element.tag, value->span,
                                             node)) {
                return std::nullopt;
            }
        } else if (declared != nullptr && ir::is_handler_type(declared->ir_type)) {
            if (!lower_provider_handler_value(state, *declared, *value->expr, value->span, node)) {
                return std::nullopt;
            }
        } else {
            ir::ExprPtr lowered = lower_node_expression(state, *value->expr);
            if (!lowered) {
                return std::nullopt;
            }
            node.provider_value = std::move(lowered);
        }
        // The provider wrapper's children are the provided subtree: any elements, in order —
        // `Multiple` semantics, but built directly because a provider has no schema row to read
        // the children kind from.
        std::vector<ChildItem> items;
        if (!flatten_children(state, element, items, false)) {
            return std::nullopt;
        }
        if (!append_runs_and_elements(state, items, node)) {
            return std::nullopt;
        }
        return node;
    }
    if (info->is_component) {
        if (!assign_component_target(state, element, *info, node)) {
            return std::nullopt;
        }
        if (!lower_component_attributes(state, element, *info, node)) {
            return std::nullopt;
        }
        // Issue #1140 item 1: a library `<form>`'s slot content may synthesize Fields, so the
        // children walk runs with the form scope open; every other component closes it.
        const unsigned saved_form_depth = state.form_depth;
        if (is_library_form(*info)) {
            ++state.form_depth;
        }
        const bool children_ok = lower_slot_children(state, element, node);
        state.form_depth = saved_form_depth;
        if (!children_ok) {
            return std::nullopt;
        }
        return node;
    }
    if (!lower_attributes(state, element, *info, node)) {
        return std::nullopt;
    }
    if (info->kind == ir::NodeKind::Markdown && !apply_markdown_node(state, element, node)) {
        return std::nullopt;
    }
    if (!check_reserved_class(state, node, element.span)) {
        return std::nullopt;
    }
    apply_alias_defaults(*info, node);
    if (!lower_children(state, element, *info, node)) {
        return std::nullopt;
    }
    if (!apply_windowing_attribute(state, element, node)) {
        return std::nullopt;
    }
    if (!check_focusable_semantics(state, element, node)) {
        return std::nullopt;
    }
    return node;
}

} // namespace tessera::compiler::lowering::internal

namespace tessera::compiler::lowering {
namespace {

NodeLoweringErrors single_error(const jsx::Diagnostic& diagnostic) {
    NodeLoweringErrors errors;
    errors.push_back(diagnostic);
    return errors;
}

} // namespace

LoweredComponentResult lower_component(const HookLoweringContext& base_context) {
    // The declared props come first (issue #286): forwarding or calling a callback prop needs its
    // type, in the handlers of the hooks as well as in the nodes.
    std::vector<ir::Prop> declared_props;
    std::vector<std::string> enum_like_props;
    LoweredHooks props_hooks;
    internal::NodeState props_state{base_context, props_hooks};
    const internal::DeclaredPropsKind declared =
        internal::lower_declared_props(props_state, declared_props, &enum_like_props);
    if (declared == internal::DeclaredPropsKind::Error) {
        return std::unexpected(single_error(*props_state.error));
    }
    HookLoweringContext context = base_context;
    if (declared == internal::DeclaredPropsKind::Lowered) {
        context.declared_props = &declared_props;
        context.enum_like_props = &enum_like_props;
    }
    HookLoweringResult hooks = lower_hooks(context);
    if (!hooks) {
        return std::unexpected(std::move(hooks.error()));
    }
    context.states = &hooks->state; // issue #1610: handlers lowered with the nodes see them
    internal::NodeState state{context, *hooks};
    for (jsx::Diagnostic& warning : hooks->warnings) {
        state.warnings.push_back(std::move(warning));
    }
    if (!context.component.returned) {
        internal::fail_node(state, "TESSERA_IR_MALFORMED", "the component has no returned element",
                            context.component.span);
        return std::unexpected(single_error(*state.error));
    }
    const jsx::JsxNode& returned = *context.component.returned;
    // ADR-066 item 1: a `StrictMode`/`Profiler` root is a pass-through wrapper, so the component
    // returns its single child instead (a multi-child wrapper has the fragment-root rule).
    const jsx::JsxNode* root_element = &returned;
    while (internal::is_passthrough_element(*root_element)) {
        internal::note_document_tag(state, *root_element);
        if (root_element->children.size() != 1 || !root_element->children.front() ||
            root_element->children.front()->kind != jsx::JsxKind::Element) {
            internal::fail_node(state, "TESSERA_IR_UNSUPPORTED",
                                "a component must return exactly one element; `" +
                                    root_element->tag +
                                    "` is a pass-through wrapper, so it must hold one element",
                                root_element->span, "wrap the children in one element");
            return std::unexpected(single_error(*state.error));
        }
        root_element = root_element->children.front().get();
    }
    std::optional<ir::Node> root;
    if (internal::is_presence_wrapper(*root_element)) {
        root = internal::lower_presence_root(state, *root_element);
        if (!root) {
            return std::unexpected(single_error(*state.error));
        }
    } else if (root_element->kind == jsx::JsxKind::Fragment) {
        // ADR-133: a returned fragment is a multi-root component. Its roots follow the View child
        // rules (text runs become Text nodes, conditionals and lists stay in place, a nested
        // fragment splices), and an instance places them in the caller's parent, unwrapped.
        ir::Node fragment;
        fragment.kind = ir::NodeKind::Fragment;
        fragment.id = internal::next_node_id(state);
        fragment.source = to_source_span(context.source_map, root_element->span, context.file);
        if (!internal::lower_slot_children(state, *root_element, fragment)) {
            return std::unexpected(single_error(*state.error));
        }
        if (fragment.children.empty()) {
            internal::fail_node(state, "TESSERA_IR_UNSUPPORTED",
                                "a component that returns a fragment needs at least one root",
                                root_element->span, "return the element, or null in a parent");
            return std::unexpected(single_error(*state.error));
        }
        for (const ir::Node& child : fragment.children) {
            if (child.kind == ir::NodeKind::Slot || child.kind == ir::NodeKind::Overlay ||
                child.kind == ir::NodeKind::Suspense) {
                internal::fail_node(state, "TESSERA_IR_UNSUPPORTED",
                                    "a root of a multi-root component is an element, a "
                                    "conditional, a list or an instance, not `" +
                                        std::string(ir::node_kind_name(child.kind)) + "`",
                                    root_element->span, "wrap it in a container element");
                return std::unexpected(single_error(*state.error));
            }
        }
        root = std::move(fragment);
    } else if (root_element->kind != jsx::JsxKind::Element) {
        internal::fail_node(state, "TESSERA_IR_UNSUPPORTED",
                            "a component must return one element or a fragment (jsx-subset-v1.md "
                            "section 10.1)",
                            root_element->span, "wrap the children in one element");
        return std::unexpected(single_error(*state.error));
    } else {
        root = internal::make_node(state, *root_element);
    }
    if (!root) {
        return std::unexpected(single_error(*state.error));
    }
    if (state.has_overlay) {
        // ADR-081: an overlay needs a parent to sit under, an anchor ref attached in this
        // component (the trigger may be written after the overlay, so this runs on the whole
        // tree), and the window's OverlayHost as a built-in service.
        if (root->kind == ir::NodeKind::Overlay) {
            internal::fail_node(state, "TESSERA_IR_UNSUPPORTED",
                                "an `<Overlay>` cannot be the component root", root_element->span,
                                "wrap it in a container element");
            return std::unexpected(single_error(*state.error));
        }
        for (const internal::NodeState::OverlayAnchorUse& use : state.overlay_anchors) {
            const bool attached =
                std::any_of(hooks->refs.begin(), hooks->refs.end(), [&](const ir::Ref& ref) {
                    return ref.id == use.ref_id && !ref.target.empty();
                });
            if (!attached) {
                internal::fail_node(state, "TESSERA_IR_UNRESOLVED",
                                    "the `anchor` ref of an `<Overlay>` is not attached to an "
                                    "element of this component",
                                    use.span, "put `ref={name}` on the trigger element");
                return std::unexpected(single_error(*state.error));
            }
        }
        hooks->services.push_back(
            ir::Service{"svc::overlay_host", "overlay_host", "tessera::appfw::OverlayService",
                        "tessera/appfw/overlay_service.hpp",
                        to_source_span(context.source_map, state.overlay_span, context.file),
                        "tessera.overlay"});
    }
    LoweredComponent lowered;
    ir::Component& component = lowered.component;
    component.props = std::move(declared_props);
    component.id = "comp::" + context.component.name;
    component.name = context.component.name;
    component.source = to_source_span(context.source_map, context.component.span, context.file);
    // Slice 4: the declared prop records come from the props parameter's type, inline or through a
    // type alias. The alias may be declared in another project file (issue #70): `types` resolves
    // imports, renames and re-export chains. Without a resolvable object type only the static
    // `children` slot is recorded, which is the pre-slice-4 behavior for the component-level entry
    // points.
    if (declared == internal::DeclaredPropsKind::None) {
        for (const jsx::PropBinding& binding : context.component.props_bindings) {
            if (binding.name != "children") {
                continue;
            }
            if (binding.default_value) {
                internal::fail_node(state, "TESSERA_IR_SLOT",
                                    "the `children` prop has no default value", binding.span);
                return std::unexpected(single_error(*state.error));
            }
            component.props.push_back(ir::Prop{"children", "children", nullptr});
        }
    }
    component.state = std::move(hooks->state);
    component.handlers = std::move(hooks->handlers);
    component.effects = std::move(hooks->effects);
    component.refs = std::move(hooks->refs);
    component.animated_values = std::move(hooks->animated_values);
    // ADR-064 item 7: the behavior hook calls. Without this the lowering produced `behaviors` and
    // dropped them on the floor, so no component ever carried one and the whole behavior path --
    // code generation, the preview, the generated accessors -- was unreachable.
    component.behaviors = std::move(hooks->behaviors);
    // `environment` hook values (docs/specs/jsx-subset-v1.md section 7.1): the same rule as
    // `behaviors` above. Without this the lowering produced them and dropped them, so no component
    // ever carried one and `useBreakpoint`/`useTheme` were unreachable.
    component.environment = std::move(hooks->environment);
    // ADR-050 section 3.1 (issue #177): the `useService<T>()` requirements. Codegen resolves each
    // once at mount, and a `callService` action names one by its `svc::` id.
    internal::add_view_transition_host_for_handlers(hooks->services, component.handlers);
    component.services = std::move(hooks->services);
    component.resources = std::move(hooks->resources);
    component.observables = std::move(hooks->observables);
    component.mutations = std::move(hooks->mutations);
    component.root = std::move(*root);
    lowered.bindings = std::move(hooks->bindings);
    // Issue #463: the CSS module reads belong to the module pass, which compares them against every
    // scanned sheet to report a class no TSX reads.
    lowered.css_module_uses = std::move(state.css_module_uses);
    lowered.warnings = std::move(state.warnings);
    return lowered;
}

} // namespace tessera::compiler::lowering
