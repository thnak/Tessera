// SPDX-License-Identifier: MIT

// Shared helpers of node lowering: first-error reporting, node ids, tag resolution against the
// shared schema table (slice 12), attribute-name resolution and the style name/number rules.

#include "node_lowering_internal.hpp"
#include "tessera/compiler/lowering/expression_lowering.hpp"

#include <charconv>
#include <cmath>
#include <cstddef>
#include <string>
#include <system_error>
#include <utility>

namespace tessera::compiler::lowering::internal {
namespace {

bool tag_is_listed(std::span<const std::string_view> tags, std::string_view tag) {
    for (const std::string_view entry : tags) {
        if (entry == tag) {
            return true;
        }
    }
    return false;
}

const schema::PropRow* find_prop(std::span<const schema::PropRow> props, std::string_view name) {
    for (const schema::PropRow& prop : props) {
        if (prop.name == name) {
            return &prop;
        }
    }
    return nullptr;
}

// `on` followed by an uppercase letter is the event-prop shape of subset 10.6.
std::optional<ir::NodeKind> ir_node_kind(std::string_view ir_kind) {
    if (ir_kind == "View") {
        return ir::NodeKind::View;
    }
    if (ir_kind == "Text") {
        return ir::NodeKind::Text;
    }
    if (ir_kind == "Button") {
        return ir::NodeKind::Button;
    }
    if (ir_kind == "TextInput") {
        return ir::NodeKind::TextInput;
    }
    if (ir_kind == "TextArea") {
        return ir::NodeKind::TextArea;
    }
    if (ir_kind == "Image") {
        return ir::NodeKind::Image;
    }
    if (ir_kind == "Path") {
        return ir::NodeKind::Path;
    }
    if (ir_kind == "Scroll") {
        return ir::NodeKind::Scroll;
    }
    if (ir_kind == "Spacer") {
        return ir::NodeKind::Spacer;
    }
    if (ir_kind == "VirtualList") {
        return ir::NodeKind::VirtualList;
    }
    if (ir_kind == "VirtualGrid") {
        return ir::NodeKind::VirtualGrid;
    }
    if (ir_kind == "ErrorBoundary") {
        return ir::NodeKind::ErrorBoundary;
    }
    if (ir_kind == "Suspense") {
        return ir::NodeKind::Suspense;
    }
    if (ir_kind == "Overlay") {
        return ir::NodeKind::Overlay;
    }
    if (ir_kind == "CustomElement") {
        return ir::NodeKind::CustomElement;
    }
    if (ir_kind == "Canvas") {
        return ir::NodeKind::Canvas;
    }
    if (ir_kind == "Lottie") {
        return ir::NodeKind::Lottie;
    }
    if (ir_kind == "Video") {
        return ir::NodeKind::Video;
    }
    if (ir_kind == "AudioPlayer") {
        return ir::NodeKind::AudioPlayer;
    }
    if (ir_kind == "Markdown") {
        return ir::NodeKind::Markdown;
    }
    return std::nullopt;
}

// Section 3.4: a `Children` value has no expression form, so a `children` reference outside the
// dedicated `{children}` child position is rejected with the slot diagnostic (the slot itself is
// lowered before expression lowering sees it).
bool mentions_children_prop(const ir::Expr& expr) {
    if (expr.kind == ir::ExprKind::Ref) {
        return expr.id == "prop::children" || expr.id.rfind("prop::children.", 0) == 0;
    }
    for (const ir::ExprPtr& operand : expr.operands) {
        if (operand && mentions_children_prop(*operand)) {
            return true;
        }
    }
    for (const ir::TemplatePart& part : expr.parts) {
        if (part.expr && mentions_children_prop(*part.expr)) {
            return true;
        }
    }
    return false;
}

} // namespace

void fail_node(NodeState& state, std::string_view code, std::string_view message, jsx::Span span,
               std::string_view suggestion) {
    if (state.error) {
        return; // keep the first error; a later node does not replace it
    }
    state.error = jsx::Diagnostic{code,
                                  jsx::Severity::Error,
                                  std::string(message),
                                  state.context.source_map.resolve(span),
                                  std::string(suggestion),
                                  std::nullopt,
                                  std::string(state.context.file)};
}

std::string next_node_id(NodeState& state) {
    return "node::" + std::to_string(state.next_node_id++);
}

ExpressionLoweringContext node_expression_context(NodeState& state) {
    ExpressionLoweringContext context{state.context.source_map, state.context.file, &state.names};
    // Issue #1610: the declared types an index read dispatches on.
    context.props = state.context.declared_props;
    context.records = state.context.records;
    context.states = &state.hooks.state;
    context.tier = state.context.tier;
    context.type_guards = &state.context.type_guards;
    context.declared_types = &state.context.declared_types;
    context.functions = &state.context.functions;
    context.component_refs = state.context.component_refs;
    context.node_state = &state;
    return context;
}

ir::ExprPtr lower_node_expression(NodeState& state, const jsx::Expr& expr, bool frame_functions) {
    ExpressionLoweringContext context = node_expression_context(state);
    context.frame_functions = frame_functions;
    ExpressionLoweringResult lowered = lower_expression(expr, context);
    if (!lowered) {
        if (!state.error && !lowered.error().empty()) {
            state.error = lowered.error().front();
        }
        if (!state.error) {
            fail_node(state, "TESSERA_IR_MALFORMED", "the expression produced no IR", expr.span);
        }
        return nullptr;
    }
    if (mentions_children_prop(**lowered)) {
        fail_node(state, "TESSERA_IR_SLOT",
                  "`children` is the slot; it has no value expression (ir-v1 section 3.4)",
                  expr.span, "write `{children}` as a child of an element");
        return nullptr;
    }
    return std::move(*lowered);
}

namespace {

// The `type` of an `input` written as a string literal; empty when absent or not a literal (the
// ordinary input path reports a non-literal `type`).
std::string_view literal_input_type(const jsx::JsxNode& element) {
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        if (attribute.name == "type" && attribute.kind == jsx::JsxAttrKind::String) {
            return attribute.string_value;
        }
    }
    return {};
}

// Issue #1041: a tag that lowers onto a library component resolves to the component the file
// imports under that name. The import is how a project picks the styled component (or its own),
// so a missing one is reported with the line to add rather than guessed.
std::optional<ElementInfo> resolve_library_lowering(NodeState& state, const jsx::JsxNode& element,
                                                    const schema::LibraryLowering& lowering) {
    for (const ComponentRef& reference : state.context.component_refs) {
        if (reference.name == lowering.component) {
            ElementInfo info;
            info.kind = ir::NodeKind::Component;
            info.is_component = true;
            info.component_id = reference.id;
            info.library = &lowering;
            return info;
        }
    }
    fail_node(state, "TESSERA_IR_UNRESOLVED",
              "`<" + element.tag +
                  (lowering.type.empty() ? "" : " type=\"" + std::string(lowering.type) + "\"") +
                  ">` lowers onto the library `" + std::string(lowering.component) +
                  "`, which this file does not import",
              element.tag_span,
              "import { " + std::string(lowering.component) + " } from \"" +
                  std::string(lowering.import_path) + "\"");
    return std::nullopt;
}

ElementInfo component_info(const ComponentRef& reference) {
    ElementInfo info;
    info.kind = ir::NodeKind::Component;
    info.is_component = true;
    info.component_id = reference.id;
    info.lazy = reference.lazy;
    return info;
}

} // namespace

std::optional<ElementInfo> resolve_element(NodeState& state, const jsx::JsxNode& element) {
    if (element.kind != jsx::JsxKind::Element) {
        fail_node(state, "TESSERA_IR_MALFORMED", "only an element node has attributes and children",
                  element.span);
        return std::nullopt;
    }
    // ADR-066 item 5 (issue #802): `<Ctx.Provider>` is a provider wrapper when `Ctx` names a
    // module-scope `createContext` const. The node is a View wrapper in the IR — the generated
    // base evaluates the provider's value and pushes it to the consumers below — with the
    // provider fields naming the context. A `Provider` suffix on a name that is not a context
    // keeps the ordinary resolution, which reports the unknown tag.
    if (const std::size_t dot = element.tag.find('.');
        dot != std::string::npos && element.tag.substr(dot + 1) == "Provider") {
        const std::string context_name(element.tag.substr(0, dot));
        if (state.context.analyzed != nullptr &&
            state.context.analyzed->find_context(context_name) != nullptr) {
            ElementInfo info;
            info.provider = context_name;
            return info;
        }
    }
    // ADR-066 item 1: `StrictMode` and `Profiler` are pass-through wrappers. There is no
    // development double-render and no profiler in this model, so the element contributes nothing
    // of its own and its children are spliced where it stood, exactly as a fragment's are.
    // `Passthrough` is how the child walker learns to splice rather than build a node.
    if (element.tag == "StrictMode" || element.tag == "Profiler") {
        ElementInfo info;
        info.passthrough = true;
        return info;
    }
    // ADR-139: `AnimatePresence` is recognized by the child walker (presence_lowering.cpp), which
    // gives it no node; reaching element resolution means it was placed somewhere a wrapper has no
    // position (as an attribute value or a single-child-only element child).
    if (element.tag == "AnimatePresence") {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`<AnimatePresence>` has no node; place it directly in an element's children",
                  element.tag_span);
        return std::nullopt;
    }
    // A name the file binds to a component, imported or declared here, shadows the built-in of that
    // name (issue #291), as in JavaScript. A component's own name stays the built-in inside its
    // body, so a wrapper `Button` can render `<Button>`.
    bool dynamic = false;
    if (auto info = resolve_dynamic_element(state, element, dynamic)) {
        return info;
    }
    if (dynamic) {
        return std::nullopt;
    }
    for (const ComponentRef& reference : state.context.component_refs) {
        if (reference.name == element.tag && reference.name != state.context.component.name) {
            return component_info(reference);
        }
    }
    if (const schema::ElementRow* row = schema::find_element(element.tag); row != nullptr) {
        const std::optional<ir::NodeKind> kind = ir_node_kind(row->ir_kind);
        if (!kind) {
            fail_node(state, "TESSERA_IR_MALFORMED",
                      "the schema row of `" + std::string(row->tag) + "` has no IR node kind",
                      element.tag_span);
            return std::nullopt;
        }
        ElementInfo info;
        info.row = row;
        info.kind = *kind;
        return info;
    }
    if (const schema::LibraryLowering* lowering = schema::find_library_lowering(
            element.tag, element.tag == "input" ? literal_input_type(element) : std::string_view());
        lowering != nullptr) {
        return resolve_library_lowering(state, element, *lowering);
    }
    if (element.tag == "option") {
        fail_node(state, "TESSERA_IR_UNSUPPORTED", "`<option>` is only a child of a `<select>`",
                  element.tag_span, "write it as a child of `<select>`");
        return std::nullopt;
    }
    if (element.tag == "summary") {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`<summary>` is only the summary of a `<details>`", element.tag_span,
                  "write it as a child of `<details>`, or use a `<Text>`");
        return std::nullopt;
    }
    if (const schema::AliasRow* alias = schema::find_alias(element.tag); alias != nullptr) {
        // Issue #1209: an `ignored` document tag contributes no node, like StrictMode.
        if (alias->status == schema::AliasStatus::Ignored) {
            ElementInfo info;
            info.passthrough = true;
            return info;
        }
        // ADR-039 decision 3, ADR-059 section 1, html-aliases.md section 6: a `planned` or
        // `rejected` row keeps TESSERA_JSX_SUBSET_HTML_TAG with the alternative of its row; the
        // message names the issue of a planned tag and the reason of a rejected one.
        if (alias->status == schema::AliasStatus::Planned ||
            alias->status == schema::AliasStatus::Rejected) {
            const std::string tag = std::string(element.tag);
            const std::string detail =
                alias->status == schema::AliasStatus::Planned
                    ? " is not supported yet (planned, #" + std::to_string(alias->issue) + ")"
                    : " is not supported: " + std::string(alias->note);
            fail_node(state, "TESSERA_JSX_SUBSET_HTML_TAG", "HTML tag `<" + tag + ">`" + detail,
                      element.tag_span, alias->alternative);
            return std::nullopt;
        }
        // A rewrite tag is folded by the front end into the node it stands for; one that reaches
        // lowering was written outside its container (html-aliases.md section 5.1, #1159).
        if (schema::find_alias_rewrite(alias->tag) != nullptr) {
            if (element.tag == "source") {
                fail_node(state, "TESSERA_JSX_SUBSET_HTML_TAG",
                          "`<source>` is only supported inside a `<picture>`", element.tag_span,
                          "wrap it in `<picture>` with an `<img>` fallback, or use `<Image>`");
            } else if (element.tag == "picture") {
                fail_node(state, "TESSERA_JSX_SUBSET_HTML_TAG",
                          "`<picture>` is rewritten by the front end; write `<img>` with "
                          "`srcSet`/`sources` or use `Image`",
                          element.tag_span, "write `<img>` with `srcSet` or use `<Image>`");
            } else {
                fail_node(state, "TESSERA_JSX_SUBSET_HTML_TAG",
                          "`<" + std::string(element.tag) +
                              ">` is only supported inside an "
                              "`<svg>`",
                          element.tag_span,
                          "wrap it in `<svg viewBox=\"0 0 24 24\">` or use `Path`");
            }
            return std::nullopt;
        }
        // Issue #592 / ADR-039: an alias resolves wherever it is written, inside a `Text` span or
        // as a node of its own; only a `Text` child becomes an inline run (html-aliases.md 3.6).
        const schema::ElementRow* row = schema::find_element(alias->target);
        if (row == nullptr) {
            fail_node(state, "TESSERA_IR_MALFORMED",
                      "the alias row of `<" + std::string(element.tag) +
                          ">` targets an unknown "
                          "intrinsic",
                      element.tag_span);
            return std::nullopt;
        }
        const std::optional<ir::NodeKind> kind = ir_node_kind(row->ir_kind);
        if (!kind) {
            fail_node(state, "TESSERA_IR_MALFORMED",
                      "the alias target `" + std::string(row->tag) + "` has no IR node kind",
                      element.tag_span);
            return std::nullopt;
        }
        ElementInfo info;
        info.row = row;
        info.kind = *kind;
        info.inject = alias->inject;
        info.style_defaults = schema::alias_style_defaults(alias->tag);
        info.alias_tag = alias->tag;
        return info;
    }
    for (const ComponentRef& reference : state.context.component_refs) {
        if (reference.name == element.tag) {
            return component_info(reference);
        }
    }
    const bool component = !element.tag.empty() && element.tag[0] >= 'A' && element.tag[0] <= 'Z';
    const bool lowercase = !element.tag.empty() && element.tag[0] >= 'a' && element.tag[0] <= 'z';
    if (component) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`<" + element.tag +
                      ">` is neither an intrinsic element nor a component declared or imported in "
                      "this file (slice 9)",
                  element.tag_span, "declare or import the component, or fix the tag");
    } else if (lowercase) {
        // ADR-039 decision 3, html-aliases.md section 1: a lowercase tag that is neither an element
        // nor an alias row is still TESSERA_JSX_SUBSET_HTML_TAG, with the generic alternative.
        fail_node(state, "TESSERA_JSX_SUBSET_HTML_TAG",
                  "HTML tag `<" + element.tag + ">` is not supported", element.tag_span,
                  "use an intrinsic such as `<View>` or `<Text>`");
    } else {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`<" + element.tag + ">` is not an intrinsic element", element.tag_span,
                  "use an intrinsic element of jsx-intrinsics-v1");
    }
    return std::nullopt;
}

AttributeInfo resolve_attribute(const ElementInfo& element, std::string_view name) {
    for (const schema::EventRow& event : element.row->events) {
        if (event.name == name) {
            return AttributeInfo{AttributeInfo::Kind::Event, &event, nullptr};
        }
    }
    if (name == "key") {
        return AttributeInfo{AttributeInfo::Kind::Key, nullptr, nullptr};
    }
    if (name == "ref") {
        return AttributeInfo{AttributeInfo::Kind::Ref, nullptr, nullptr};
    }
    if (name == "className") {
        return AttributeInfo{AttributeInfo::Kind::ClassName, nullptr, nullptr};
    }
    if (name == "style") {
        return AttributeInfo{AttributeInfo::Kind::Style, nullptr, nullptr};
    }
    if (name == "automationId") {
        return AttributeInfo{AttributeInfo::Kind::AutomationId, nullptr, nullptr};
    }
    // A common attribute a tag hides may still be an element's own prop of the same name (the
    // `id` of an Overlay is the content root id, not the common selector id).
    if (const schema::PropRow* prop = find_prop(schema::common_props(), name);
        prop != nullptr && !tag_is_listed(prop->not_on, element.row->tag)) {
        return AttributeInfo{AttributeInfo::Kind::CommonProp, nullptr, prop};
    }
    if (const schema::PropRow* prop = find_prop(element.row->props, name); prop != nullptr) {
        if (!prop->only_on.empty() && !tag_is_listed(prop->only_on, element.row->tag)) {
            return AttributeInfo{AttributeInfo::Kind::UnknownProp, nullptr, nullptr};
        }
        return AttributeInfo{AttributeInfo::Kind::ElementProp, nullptr, prop};
    }
    if (is_event_name(name)) {
        return AttributeInfo{AttributeInfo::Kind::UnknownEvent, nullptr, nullptr};
    }
    return AttributeInfo{AttributeInfo::Kind::UnknownProp, nullptr, nullptr};
}

// A CSS `<dashed-ident>` custom property name: `--` followed by ident characters. The check is
// local because the lowering must not depend on the UI style module, which has the runtime twin
// (src/ui/style/properties/ui_misc_values.cpp). Custom properties are an opaque token stream, so
// they are not rows of the style table and never get the px rule.
bool is_custom_property_name(std::string_view name) {
    if (name.size() <= 2 || name[0] != '-' || name[1] != '-') {
        return false;
    }
    for (const char c : name.substr(2)) {
        const bool ident = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                           (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (!ident) {
            return false;
        }
    }
    return true;
}

std::string style_property_name(std::string_view camel_case) {
    std::string name;
    name.reserve(camel_case.size());
    for (const char c : camel_case) {
        if (c >= 'A' && c <= 'Z') {
            name.push_back('-');
            name.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            name.push_back(c);
        }
    }
    return name;
}

std::optional<std::string> px_text(double value) {
    if (!std::isfinite(value)) {
        return std::nullopt;
    }
    char buffer[64];
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof buffer, value);
    if (result.ec != std::errc()) {
        return std::nullopt;
    }
    return std::string(buffer, result.ptr);
}

} // namespace tessera::compiler::lowering::internal
