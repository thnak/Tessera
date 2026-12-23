// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/optimize/pipeline.hpp"
#include "tessera/compiler/lowering/component_names.hpp"
#include "tessera/compiler/lowering/expression_lowering.hpp"
#include "tessera/compiler/lowering/hook_lowering.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/lowering/source_span.hpp"
#include "tessera/schema/intrinsics.hpp"
#include "tessera/schema/style.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Internal seam of node lowering (slice 7). Not installed; only src/compiler/lowering includes it.
namespace tessera::compiler::lowering::internal {

// The one implementation behind every `lower_project` and `lower_module` overload
// (module_lowering.cpp; the overloads are module_lowering_api.cpp). `optimize_report` may be null.
ModuleLoweringResult lower_files(std::span<const ModuleSource> sources,
                                 std::string_view module_name,
                                 std::span<const PackageRoot> packages,
                                 std::span<const StylesheetFile> stylesheets,
                                 const ir::optimize::PipelineConfig& optimize,
                                 ir::optimize::PipelineReport* optimize_report,
                                 std::span<const CustomElementSpec> custom_elements = {});

struct NodeState {
    NodeState(const HookLoweringContext& lowering_context, LoweredHooks& lowered_hooks)
        : context(lowering_context),
          hooks(lowered_hooks),
          names(lowering_context.analysis) {}

    const HookLoweringContext& context;
    LoweredHooks& hooks;
    ComponentNames names;
    std::optional<jsx::Diagnostic> error; // the first error; later reports are ignored
    unsigned next_node_id = 1;            // `node::N`, pre-order per component (decision 2)
    unsigned loop_depth = 0;              // enclosing `.map` loops; at most 2 (ir-v1 section 5)
    // The slots this component placed ("" is `children`); each at most once (ADR-131).
    std::vector<std::string> placed_slots;
    unsigned span_depth = 0; // inside a Text inline span (elements-basic.md section 2.1)
    // Issue #463: the `styles.<class>` reads resolved so far, collected into the lowered component
    // so the module pass can report classes no TSX reads.
    std::vector<CssModuleUse> css_module_uses;
    // ADR-081: each `<Overlay anchor={ref}>` read, so the lowering can check once the whole tree is
    // lowered that the ref is attached (the trigger may be written after the overlay).
    struct OverlayAnchorUse {
        std::string ref_id;
        jsx::Span span;
    };
    std::vector<OverlayAnchorUse> overlay_anchors;
    bool has_overlay = false;
    jsx::Span overlay_span{}; // the first `<Overlay>`: the source of the service it requires
    // Issue #1209: non-fatal findings of this component (TESSERA_JSX_HTML_DOCUMENT_TAG).
    std::vector<jsx::Diagnostic> warnings;
    // Issue #1140 item 1: enclosing library `<form>` depth. A bare `<input name>` pair synthesizes
    // a Field only inside one; the walkers bump it around a library-lowered form's slot children.
    unsigned form_depth = 0;
    // Issue #1140 item 1: while the widget of a synthesized Field is lowered, its form attributes
    // (`name`/`required`/`pattern`) are dropped instead of rejected -- they ride the Field props.
    bool native_field_widget = false;
    // ADR-139: depth inside an `AnimatePresence` wrapper; a nested one is rejected.
    unsigned presence_depth = 0;
};

// Issue #1209: reports TESSERA_JSX_HTML_DOCUMENT_TAG once per element when `element` is a document
// tag with no effect (an `ignored` alias row). Does nothing for any other element.
void note_document_tag(NodeState& state, const jsx::JsxNode& element);

// Reports a TESSERA_IR_* error at `span` unless one was already reported. The diagnostic keeps a
// string_view code, so `code` must point at a string literal.
void fail_node(NodeState& state, std::string_view code, std::string_view message, jsx::Span span,
               std::string_view suggestion = {});

// The next `node::N` id.
[[nodiscard]] std::string next_node_id(NodeState& state);

// The expression lowering context for a component node: its names, declared props, states and
// record table (used by static_type and index dispatch).
[[nodiscard]] ExpressionLoweringContext node_expression_context(NodeState& state);
// Lowers one pure expression with the component's names (slice 5 + the analysis symbol table).
[[nodiscard]] ir::ExprPtr lower_node_expression(NodeState& state, const jsx::Expr& expr,
                                                bool frame_functions = false);
// Issue #1612: the provider value of a direct handler-valued context (node_provider_handler.cpp).
[[nodiscard]] bool lower_provider_handler_value(NodeState& state,
                                                const rules::ContextInfo& declared,
                                                const jsx::Expr& value, jsx::Span span,
                                                ir::Node& node);
// The record-valued provider's object literal, including handler-typed members (issue #1612).
[[nodiscard]] bool lower_provider_record_value(NodeState& state, const ir::RecordType& record,
                                               const jsx::Expr& value, std::string_view tag,
                                               jsx::Span span, ir::Node& node);

// The intrinsic row and IR kind of a JSX element, or null after reporting why it cannot be lowered
// in this slice (component reference, custom element, no alias mapping, unknown tag).
struct ElementInfo {
    const schema::ElementRow* row = nullptr;
    ir::NodeKind kind = ir::NodeKind::View;
    bool is_component = false; // slice 9: kind is Component and `component_id` is set
    std::string component_id;  // `comp::<Name>`    // Lowercase alias resolution (issue #229, #592;
                               // ADR-039): injected props (`a` -> role=link) and
    // injected default run styles (`b` -> font-weight: 700). Both are defaults; an explicit
    // attribute/style wins. Empty for intrinsic elements.
    std::span<const schema::AliasInject> inject = {};
    std::span<const schema::AliasStyle> style_defaults = {};
    // The lowercase tag the element was written as (`h1`); becomes the `tag` prop so a type
    // selector can match it (issue #610). Empty for every other element.
    std::string_view alias_tag = {};
    // ADR-066 item 5 (issue #802): the module-scope context this `<Ctx.Provider>` provides, or
    // empty for every other element. The node lowering copies it to `Node::provider` and lowers
    // the `value` attribute to `Node::provider_value`.
    std::string provider;
    // ADR-066 item 1: `StrictMode` and `Profiler` are pass-through wrappers with no node of their
    // own, so their children are spliced where the element stood (like a fragment's). Every other
    // element builds a node.
    bool passthrough = false;
    // Issue #1041: the library lowering of a tag that resolves onto an imported library component
    // (`input type="checkbox"`, `progress`, `details`, ...); null for every other element. The
    // component attributes are rewritten through it and `summary` is read from a `details`.
    const schema::LibraryLowering* library = nullptr;
    // ADR-121: the component was bound by `lazy(() => import(...))`. Last, so the positional
    // initializers of the alias rows stay valid.
    bool lazy = false;
    // ADR-140 section 3.2 (#1797): a dynamic component tag (`<C/>`), lowered to a component node
    // whose `component_expr` evaluates the tag's value. Empty when the tag is static.
    std::string dynamic_tag{};
};
[[nodiscard]] std::optional<ElementInfo> resolve_element(NodeState& state,
                                                         const jsx::JsxNode& element);
// ADR-140 section 3.2 (#1797): a dynamic component tag (`<C/>`) resolves to a Component node
// with `component_expr`; `dynamic` is set true when the tag names a value (and the compiled tier
// reported its diagnostic), so static resolution does not also report an unknown tag.
// `assign_component_target` writes the static component id or the dynamic tag expression
// (dynamic_component_lowering.cpp).
[[nodiscard]] std::optional<ElementInfo>
resolve_dynamic_element(NodeState& state, const jsx::JsxNode& element, bool& dynamic);
[[nodiscard]] bool assign_component_target(NodeState& state, const jsx::JsxNode& element,
                                           const ElementInfo& info, ir::Node& node);
// ADR-140 section 3.2 (#1797): `{...expr}` on a dynamic component whose record fields are not
// known at lowering time. Nullopt when the attribute is not a dynamic spread; otherwise whether
// the spread lowered (false after a diagnostic).
[[nodiscard]] std::optional<bool> lower_dynamic_component_spread(NodeState& state,
                                                                 const ElementInfo& info,
                                                                 const jsx::JsxAttribute& attribute,
                                                                 ir::Node& node);
// An `onX` component attribute name: event attributes by convention (component-lowering contract).
[[nodiscard]] inline bool is_event_name(std::string_view name) {
    return name.size() > 2 && name[0] == 'o' && name[1] == 'n' && name[2] >= 'A' && name[2] <= 'Z';
}
// ADR-140 section 3.1 (#1797): an arrow written on a non-event component prop is a function value
// passed through props, not an event callback.
[[nodiscard]] bool is_interpreted_function_prop(const NodeState& state, std::string_view name,
                                                const jsx::Expr& value);

// Slice 9: attributes and children of a `Component` node. Props are accepted by name (their types
// are checked by slice 4); callback props are events; children are the caller's slot content.
[[nodiscard]] bool lower_component_attributes(NodeState& state, const jsx::JsxNode& element,
                                              const ElementInfo& info, ir::Node& node);
[[nodiscard]] bool lower_slot_children(NodeState& state, const jsx::JsxNode& element,
                                       ir::Node& node);

// Issue #1140 item 1 (node_native_field.cpp): the `label` + `<input name>` pair synthesis. True
// when `info` is a library-lowered `<form>`; `lower_native_field` builds the synthesized
// `comp::Field` node around the input widget (the widget goes through the ordinary intrinsic
// lowering copy with the form attributes stripped), and `native_field_attribute` reports an
// unpaired form attribute. `lower_native_field` returns false with no node when the input carries
// no form attributes at all (an ordinary widget, not a pair candidate).
[[nodiscard]] bool is_library_form(const ElementInfo& info);
[[nodiscard]] bool lower_native_field(NodeState& state, const jsx::JsxNode& label_node,
                                      const jsx::JsxNode& input, bool inside_form, ir::Node& node);
[[nodiscard]] bool native_field_attribute(NodeState& state, const jsx::JsxAttribute& attribute,
                                          bool inside_form);
[[nodiscard]] bool lower_sibling_native_field(NodeState& state, const jsx::JsxNode& label_node,
                                              const jsx::JsxNode& input, ir::Node& parent);

// Slice 4 (partial): the component's declared prop records, from its props type alias or inline
// object type (docs/specs/ir-v1.md section 2).
enum class DeclaredPropsKind : std::uint8_t {
    None,    // no props parameter, or the props type is not a same-file object alias (gap)
    Lowered, // `props` holds one record per declared member, in declaration order
    Error,   // a diagnostic was reported: unsupported type, duplicate name or a malformed slot
};
// `enum_like`, when given, receives the names of the string props declared as a literal union.
[[nodiscard]] DeclaredPropsKind lower_declared_props(NodeState& state, std::vector<ir::Prop>& props,
                                                     std::vector<std::string>* enum_like = nullptr);

// ADR-131 (slot_lowering.cpp): an attribute of a component reference that fills a named or indexed
// slot of the callee (JSX, a conditional of JSX, an element array, `null`, or an own slot prop
// forwarded). nullopt when the attribute is an ordinary prop; otherwise true on success and false
// after reporting. `reject_slot_literal` reports a literal given to a known slot prop.
[[nodiscard]] std::optional<bool> lower_slot_attribute(NodeState& state, std::string_view name,
                                                       const jsx::Expr& value, jsx::Span span,
                                                       ir::Node& node);
[[nodiscard]] bool reject_slot_literal(NodeState& state, std::string_view name, jsx::Span span,
                                       const ir::Node& node);
// ADR-131 (node_children_items.cpp): the slot type (`element` or `list<element>`) of the own prop
// `expr` names, with its name in `name`; empty when `expr` is not a bare slot prop reference.
[[nodiscard]] std::string_view own_slot_prop_type(const NodeState& state, const jsx::Expr& expr,
                                                  std::string& name);
// Appends a `Slot` node placing this component's slot `name` ("" is `children`), with an entry
// `index` for an indexed slot; each slot is placed once and never inside a loop template.
[[nodiscard]] bool append_slot_node(NodeState& state, std::string_view name, const jsx::Expr* index,
                                    jsx::Span span, ir::Node& parent);

// ADR-103: an object literal, or an array containing one, as the value of a prop of a component
// reference; lowered against the callee's declared prop type (record_prop_lowering.cpp).
[[nodiscard]] bool is_object_array_value(const jsx::Expr& value);
[[nodiscard]] bool lower_record_prop(NodeState& state, std::string_view name,
                                     const jsx::Expr& value, jsx::Span span, ir::Node& node);

// ADR-103: the declared props (name and IR type) of one component, for the project-wide callee
// table a caller lowers an object literal against. Empty when the props have no resolvable object
// type or do not lower; the component's own pass reports that error.
[[nodiscard]] std::vector<CalleeProp> lower_callee_props(const HookLoweringContext& context);

// One project file as the callee table sees it: its source and the names its components reference.
struct CalleeFile {
    const ModuleSource& source;
    std::span<const ComponentRef> component_refs;
    std::span<const CssModuleBinding> css_modules;
};

// The declared props of every component of `files`, by IR component id (ADR-103).
[[nodiscard]] CalleeProps
build_callee_props(std::span<const CalleeFile> files, const TypeNameTable* types,
                   const std::vector<ir::RecordType>* records,
                   const std::unordered_map<const jsx::TypeNode*, std::string>* anonymous_records);

// Forwarding a callback prop of the component as the handler of an event (issue #286). `matched`
// is false when `name` is not a prop at all (the caller reports its own "not a handler" error);
// true with an empty `handler_id` means a diagnostic was reported. `payload` is the record the
// event delivers, empty for none.
struct ForwardedCallback {
    bool matched = false;
    std::string handler_id;
};
[[nodiscard]] ForwardedCallback forward_callback_prop(NodeState& state, std::string_view name,
                                                      std::string_view event_name,
                                                      std::string_view payload, jsx::Span span,
                                                      bool component_target = false);

// What an attribute name means on one element, from the shared schema table.
struct AttributeInfo {
    enum class Kind : std::uint8_t {
        Event,
        Key,
        Ref,
        ClassName,
        Style,
        AutomationId,
        CommonProp,
        ElementProp,
        UnknownEvent,
        UnknownProp,
    };

    Kind kind = Kind::UnknownProp;
    const schema::EventRow* event = nullptr;
    const schema::PropRow* prop = nullptr; // CommonProp and ElementProp
};
[[nodiscard]] AttributeInfo resolve_attribute(const ElementInfo& element, std::string_view name);

// ADR-126 (node_stage.cpp): `<Stage>` and the catalog elements inside it. `is_stage_element` is
// true for a `Stage` tag that no component of the file shadows; `lower_stage_node` builds the whole
// subtree (a `Stage` node with `Stage3D` children), or reports and returns nothing.
[[nodiscard]] bool is_stage_element(const NodeState& state, const jsx::JsxNode& element);
[[nodiscard]] std::optional<ir::Node> lower_stage_node(NodeState& state,
                                                       const jsx::JsxNode& element);

// ADR-135 (node_flow_figure.cpp): `<FlowFigure>` and its data items. `is_flow_figure_element` is
// true for a `FlowFigure` tag that no component of the file shadows; `lower_flow_figure_node`
// builds the whole subtree (a `FlowFigure` root with `FlowFigureItem` children), or reports and
// returns nothing. `is_flow_figure_tag` answers whether a tag is any element of the closed catalog
// (the root or one item); children are checked against it by the lowering.
[[nodiscard]] bool is_flow_figure_tag(std::string_view tag);
[[nodiscard]] bool is_flow_figure_element(const NodeState& state, const jsx::JsxNode& element);
[[nodiscard]] std::optional<ir::Node> lower_flow_figure_node(NodeState& state,
                                                             const jsx::JsxNode& element);

// One attribute of a box element lowered by the generic rules (className, style, id, aria-*, ...);
// the 2D half of a `Stage`.
[[nodiscard]] bool lower_box_attribute(NodeState& state, const ElementInfo& element,
                                       const jsx::JsxAttribute& attribute, ir::Node& node);

// Builds one element (and its subtree) with the next `node::N` id. Null after reporting an error.
[[nodiscard]] std::optional<ir::Node> make_node(NodeState& state, const jsx::JsxNode& element);

// One flattened JSX child of an element: a text node, an expression container, an element, a
// conditional/loop child or the slot position (node_children_items.cpp).
struct ChildItem {
    enum class Kind : std::uint8_t { Text, Expression, Element, Conditional, Loop, Slot, Dynamic };

    Kind kind = Kind::Text;
    const jsx::JsxNode* node = nullptr; // Text node, expression container or element
    const jsx::Expr* expr = nullptr;    // Expression, Conditional and Loop kinds
    // The enclosing `<Activity>` of an Element item: the item becomes a conditional branch whose
    // condition is `mode === "visible"`.
    const jsx::JsxNode* activity = nullptr;
    // A Slot item (ADR-131): the slot it places ("" is `children`) and, for an indexed slot, the
    // entry index expression.
    std::string slot_name = {};
    const jsx::Expr* slot_index = nullptr;
    // ADR-139: the enclosing `<AnimatePresence>` options applied when this item becomes a
    // conditional or keyed-loop node.
    std::optional<ir::Presence> presence = {};
};

[[nodiscard]] bool is_run_item(const ChildItem& item);
// ADR-140 section 3.1 (#1797): a `Dynamic` child item treated as an ordinary text expression
// inside a `Text` node.
[[nodiscard]] ChildItem as_text_child(ChildItem item);
// ADR-066 item 1: `StrictMode`/`Profiler` contribute no node, so their children are spliced.
[[nodiscard]] bool is_passthrough_element(const jsx::JsxNode& element);
[[nodiscard]] bool flatten_children(NodeState& state, const jsx::JsxNode& parent,
                                    std::vector<ChildItem>& items, bool reject_fragments);
// ADR-139: `<AnimatePresence>` is a compiler-recognized wrapper with no node
// (presence_lowering.cpp).
[[nodiscard]] bool is_presence_wrapper(const jsx::JsxNode& element);
// ADR-139: `<SharedElement>` is a `View` with `view-transition-name` and part `shared`
// (shared_element_lowering.cpp).
[[nodiscard]] bool has_view_transition_name_conflict(const jsx::JsxNode& element);
[[nodiscard]] bool is_shared_element_tag(const NodeState& state, const jsx::JsxNode& element);
[[nodiscard]] std::optional<ir::Node> lower_shared_element(NodeState& state,
                                                           const jsx::JsxNode& element);
// `viewTransitionName` intrinsic attribute -> inline `view-transition-name` declaration.
[[nodiscard]] bool lower_view_transition_name(NodeState& state, const ElementInfo& element,
                                              const jsx::JsxAttribute& attribute, ir::Node& node);
[[nodiscard]] bool lower_view_transition_name_expr(NodeState& state, const ElementInfo& element,
                                                   std::string_view name, const jsx::Expr& value,
                                                   jsx::Span span, ir::Node& node);
[[nodiscard]] bool flatten_presence_children(NodeState& state, const jsx::JsxNode& element,
                                             std::vector<ChildItem>& items, bool reject_fragments);
// A returned `<AnimatePresence>` root lowers to the multi-root Fragment it wraps.
[[nodiscard]] std::optional<ir::Node> lower_presence_root(NodeState& state,
                                                          const jsx::JsxNode& element);
[[nodiscard]] jsx::Span run_span(const std::vector<const ChildItem*>& run);
// One run as an IR expression: a literal string, or a template when an expression part exists.
[[nodiscard]] ir::ExprPtr build_run(NodeState& state, const std::vector<const ChildItem*>& run,
                                    jsx::Span& span);
// Appends one run as a synthetic `Text` child.
[[nodiscard]] bool flush_run(NodeState& state, const std::vector<const ChildItem*>& run,
                             ir::Node& parent);
// Appends one element, conditional, loop or slot item to `parent`; false on error.
[[nodiscard]] bool append_node_item(NodeState& state, const ChildItem& item, ir::Node& parent);
[[nodiscard]] bool append_runs_and_elements(NodeState& state, const std::vector<ChildItem>& items,
                                            ir::Node& node);

// Attributes and children of an element already created by make_node.
// The alias rewrites that carry a static value to the scene as an `aria-*` prop (`ol start`,
// `li value`, `a href`, `label htmlFor`), the dropped `a target`/`rel` values (html-aliases.md
// section 3.5) and the `<video>`/`<audio>` media rewrites (html-aliases.md section 3.9, #1793,
// node_media.cpp). nullopt when `attribute` is not such a rewrite; otherwise true on success and
// false after reporting.
[[nodiscard]] std::optional<bool> lower_alias_attribute(NodeState& state,
                                                        const ElementInfo& element,
                                                        const jsx::JsxAttribute& attribute,
                                                        ir::Node& node);
[[nodiscard]] bool is_length_attribute(const ElementInfo& element,
                                       const jsx::JsxAttribute& attribute);
[[nodiscard]] bool lower_length_attribute(NodeState& state, const ElementInfo& element,
                                          const jsx::JsxAttribute& attribute, std::string_view name,
                                          ir::Node& node);
// #1793 (node_media.cpp): `<video>` / `<audio>` attributes. `lower_media_attribute` handles one
// attribute (nullopt when not a media rewrite); `check_media_attributes` validates the whole
// element (muted/defaultMuted conflict, autoplay needs muted); `lower_media_children` builds
// `Node::media_sources` from `<source>` children and warns for deferred `<track>` children.
[[nodiscard]] std::optional<bool> lower_media_attribute(NodeState& state,
                                                        const ElementInfo& element,
                                                        const jsx::JsxAttribute& attribute,
                                                        ir::Node& node);
[[nodiscard]] bool check_media_attributes(NodeState& state, const jsx::JsxNode& element,
                                          const ElementInfo& info);
[[nodiscard]] bool lower_media_children(NodeState& state, const jsx::JsxNode& element,
                                        const ElementInfo& info,
                                        const std::vector<ChildItem>& items, ir::Node& node);

// ADR-081 (node_overlay.cpp): the closed tokens and ranges of an `<Overlay>` literal prop (other
// elements pass), and `anchor={ref}`, which stores the ref id as a literal string prop.
[[nodiscard]] bool check_overlay_literal(NodeState& state, const ElementInfo& element,
                                         std::string_view name, const ir::Expr& value,
                                         jsx::Span span);
[[nodiscard]] bool lower_overlay_anchor(NodeState& state, const jsx::Expr& value, jsx::Span span,
                                        ir::Node& node);
// `focusScope={ref}` of an `<Overlay focus="first">`: the subtree `focusFirst()` descends
// into; stores the ref id as a literal string prop, like `anchor`.
[[nodiscard]] bool lower_overlay_focus_scope(NodeState& state, const jsx::Expr& value,
                                             jsx::Span span, ir::Node& node);
// Issue #1327 (node_overlay.cpp): `anchorPoint={{ x, y }}` of an `<Overlay>`, split into the
// `anchorPointX`/`anchorPointY` expression props (an object literal has no plain IR form).
[[nodiscard]] bool lower_overlay_anchor_point(NodeState& state, const jsx::Expr& value,
                                              jsx::Span span, ir::Node& node);

[[nodiscard]] bool lower_attributes(NodeState& state, const jsx::JsxNode& element,
                                    const ElementInfo& info, ir::Node& node);

// Issue #1615 (`node_markdown.cpp`): require `source`, map `label` to `aria-label` (default
// "Document") and prefix the host `className` with `tmd`.
[[nodiscard]] bool apply_markdown_node(NodeState& state, const jsx::JsxNode& element,
                                       ir::Node& node);
[[nodiscard]] bool lower_children(NodeState& state, const jsx::JsxNode& element,
                                  const ElementInfo& info, ir::Node& node);

// An event attribute value: a declared handler, a setter reference or an inline setter arrow
// (subset 9). Appends a `handler::N` record when the value is an arrow or a setter reference.
[[nodiscard]] bool lower_event_value(NodeState& state, const ElementInfo& info,
                                     const schema::EventRow& event, const jsx::Expr& value,
                                     jsx::Span span, ir::Node& node);

// Issue #1432 slice 6: a manifest custom event attribute (`onSelect` for manifest event `select`)
// or an input event of a custom element. `payload_record` is the generated record name in
// `state.context.records`, empty for an event with no payload.
[[nodiscard]] bool lower_custom_event_value(NodeState& state, std::string_view jsx_name,
                                            std::string_view payload_record, const jsx::Expr& value,
                                            jsx::Span span, ir::Node& node);

// Issue #1432 slice 6: one `<CustomElement>` node. `element` names the manifest entry in
// `state.context.custom_elements`; its `props` object literal is checked against the manifest's
// prop table (required props included), manifest events and declared generic input events are
// lowered as events, and common attributes delegate to the ordinary attribute lowering. Children
// are rejected by the schema's leaf rule.
[[nodiscard]] bool lower_custom_element_node(NodeState& state, const jsx::JsxNode& element,
                                             const ElementInfo& info, ir::Node& node);

// Issue #1432 slice 6: the payload record types for custom-element events that the project's TSX
// actually binds, sorted by name. `sources` are the project modules; the specs are the parsed
// manifests.
[[nodiscard]] std::vector<ir::RecordType>
collect_custom_element_records(std::span<const ModuleSource> sources,
                               std::span<const CustomElementSpec> specs);

// Issue #1432 slice 6: `base` with the custom-element event payload records appended and the
// result sorted by name. The manifest event payload records are declared types in the module
// table, so a `<CustomElement onSelect={(e) => ...}>` handler parameter names a C++ aggregate.
// Only events a JSX node actually binds become entries (an unused entry would trip the
// dead-record warning).
[[nodiscard]] std::vector<ir::RecordType>
with_custom_element_records(const std::vector<ir::RecordType>& base,
                            std::span<const ModuleSource> sources,
                            std::span<const CustomElementSpec> specs);

// `style={{...}}`: object literal only; camelCase keys become kebab-case and numbers of length
// properties become "<n>px" (decision 10). The property names are checked against the schema.
[[nodiscard]] bool lower_style(NodeState& state, const jsx::Expr& object, ir::Node& node);

// ADR-092 (#1299): an `Image` `sources` array of object literals fills `Node::image_sources`
// directly (a record-value array has no plain expression form). Defined in
// node_image_sources.cpp; the shape is checked here and again by `validate_image_sources`.
[[nodiscard]] bool try_apply_sources(NodeState& state, const jsx::Expr& value, jsx::Span span,
                                     ir::Node& node);

// Issue #463: folds a `className` expression whose `styles.<class>` references resolve to their
// scoped names (`styles.title`, a template of them, or `+` concatenation). `NotApplicable` when the
// expression reads no CSS module at all, so the ordinary expression lowering handles it; `Resolved`
// carries the folded class string; `Error` means a diagnostic was reported.
struct CssModuleClass {
    // `Expression` is a `className` that depends on run-time state (a conditional) but whose every
    // `styles.<class>` read is a compile-time constant: `expression` is its lowered IR, with each
    // read already replaced by the scoped name.
    enum class Kind : std::uint8_t { NotApplicable, Resolved, Expression, Error };

    Kind kind = Kind::NotApplicable;
    std::string text;
    ir::ExprPtr expression;
};
[[nodiscard]] CssModuleClass resolve_css_module_class(NodeState& state, const jsx::Expr& expr);

// `backgroundColor` -> `background-color` (subset 10.3).
[[nodiscard]] std::string style_property_name(std::string_view camel_case);

// A `<dashed-ident>` CSS custom property name (`--x`); such a key is not a style table row.
[[nodiscard]] bool is_custom_property_name(std::string_view name);

// The shortest text of `value` for a px value ("14", "0.5"), or null when it is not finite.
[[nodiscard]] std::optional<std::string> px_text(double value);

// Slice 8: the two control forms that a JSX child can have (docs/specs/jsx-subset-v1.md sections
// 10.4 and 10.5). `None` means an ordinary expression or element child.
enum class ControlKind : std::uint8_t { None, Conditional, Loop };
[[nodiscard]] ControlKind classify_control(const jsx::Expr& expr);

// Lowers one conditional or loop child into one or more sibling nodes, in source order:
// - `c && <A/>`                 -> A with `condition` = c
// - `c ? <A/> : <B/>`           -> A with `condition` = c, then B with `condition` = !c
// - `c ? <A/> : null|false`     -> A with `condition` = c
// - `c ? null|false : <B/>`     -> B with `condition` = !c
// - `items.map(item => <A/>)`   -> A with `loop` and the `key` expression of the element.
// Node ids are assigned in source order for every branch whether or not it is taken at run time.
[[nodiscard]] bool lower_control_child(NodeState& state, const jsx::Expr& expr,
                                       std::vector<ir::Node>& nodes);

} // namespace tessera::compiler::lowering::internal
