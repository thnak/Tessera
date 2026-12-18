// SPDX-License-Identifier: MIT

#pragma once

#include "emit_line_map.hpp"
#include "inline_style_scope.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/action.hpp"
#include "tessera/compiler/ir/component.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/ir/node.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Internal seam of the codegen slice. Not installed; only src/compiler/codegen includes it.
namespace tessera::compiler::codegen::internal {

// Deterministic line-oriented C++ writer: two-space indent, LF only, one trailing newline. It never
// runs clang-format, so output depends only on the IR (docs/design/codegen.md).
struct CppWriter {
    std::string text;
    int indent = 0;

    void line(std::string_view text);
    void open(std::string_view text);         // line + "{"
    void close(std::string_view suffix = {}); // "}" or "};"
};

// A C++ type for an IR type (docs/specs/ir-v1.md section 2). Null when the type needs a runtime
// type this slice does not have; the caller reports TESSERA_CODEGEN_UNSUPPORTED.
//
// `records` is the module's record type table (ADR-051): a name declared there maps to its
// generated aggregate struct, which is what makes a record-typed prop or `useState` cell a *value*.
// With an empty table (the default) every record name keeps returning null, which is how a callback
// prop is still recognized as a non-value.
[[nodiscard]] std::optional<std::string> cpp_type(std::string_view ir_type,
                                                  std::span<const ir::RecordType> records = {});

// C++ literal text for one IR literal (string literals are escaped).
[[nodiscard]] std::string
literal_text(const ir::LiteralValue& literal); // The generated member name for a reference id
                                               // (`state::count` -> `state_count_`).
[[nodiscard]] std::string member_name(std::string_view ir_id);

// A C++ string literal for `text`, with quotes, backslash and control characters escaped. Shared by
// the expression emitter and the action emitter (issue #327 split them into separate TUs).
[[nodiscard]] std::string escape_string(std::string_view text);

// The C++ member prefix of a reference namespace (`state::` -> `state_`). Null for a namespace that
// has no member form, which is how a bare id is rejected as unsupported.
[[nodiscard]] std::optional<std::string> member_prefix(std::string_view prefix);

// The reference namespaces that resolve to generated members: `state::`, `prop::`, `ref::`,
// `anim::` and `env::`. Declared here because both the expression and the action emitter ask.
inline constexpr std::string_view kStatePrefix = "state::";
inline constexpr std::string_view kAnimPrefix = "anim::";
inline constexpr std::string_view kEnvPrefix = "env::";

// A `callProp` action as C++ statements appended to `body` (issue #286); false with `error` set.
[[nodiscard]] bool emit_call_prop(const ir::Action& action, const ir::Component& component,
                                  std::span<const ir::Param> params, std::string& body,
                                  std::string& error);

// The `AnimatedScalar` controller behind an animated cell (`anim::x` -> `anim_x_scalar_`). The
// plain `anim_x_` field keeps the sampled value every expression reads.
[[nodiscard]] std::string animated_controller_name(std::string_view ir_id);

// The member that remembers which handler to run when the animated cell's current set completes
// (`anim::x` -> `anim_x_on_complete_`): the 1-based index into `Component::handlers`, 0 for none.
[[nodiscard]] std::string animated_on_complete_name(std::string_view ir_id);

// True when any handler action of `component` carries an `onComplete` for the animated cell.
[[nodiscard]] bool animated_has_completion(const ir::Component& component, std::string_view ir_id);

// One loop local (`item`, `index`) visible inside a generated list-item builder: the IR reference
// id the template expressions use, the C++ expression that names the value, and its IR element
// type. Generated item bodies bind the item by `const T&` and the index as `std::size_t`; the C++
// form is what expression emission substitutes for the IR reference.
struct LocalBinding {
    std::string name;
    std::string cpp;
    std::string ir_type;
};
using LocalBindings = std::vector<LocalBinding>;

// The handler parameters a handler body can read by name: scalar callback payloads (`v`), and the
// fields of KeyEvent, PointerEvent/ClickEvent and SizeChangeEvent parameters (`e.x`, `e.width`).
[[nodiscard]] std::vector<LocalBinding> payload_field_locals(std::span<const ir::Param> params);

// The binding for an IR reference id inside a list template, or nullptr outside one.
[[nodiscard]] const LocalBinding* find_local(const LocalBindings& locals, std::string_view id);

// Emits one IR expression as C++ source; `locals` supplies the loop item/index of a list template.
// A nullopt `text` carries the error message in `error`.
struct ExprEmission {
    std::string text;
    std::string error;
};
[[nodiscard]] ExprEmission emit_expr(const ir::Expr& expr, const ir::Component& component,
                                     const LocalBindings& locals = {},
                                     std::span<const ir::RecordType> records = {});

// The conditional/optional/coalesce tail of `emit_expr`, split out at the size budget
// (`emit_expr_tail.cpp`). `emit_expr` dispatches here for those kinds only.
[[nodiscard]] ExprEmission emit_expr_tail(const ir::Expr& expr, const ir::Component& component,
                                          const LocalBindings& locals,
                                          std::span<const ir::RecordType> records);

// True when `expr` is a string in generated C++, for the `+` concatenation rule (issue #1250): a
// string literal, a template or catalog message, or a reference whose declared text family is
// `String`. Defined in `emit_expr_operand.cpp`.
[[nodiscard]] bool string_operand(const ir::Expr& expr, const ir::Component& component,
                                  const LocalBindings& locals);

// True when the component holds a mixed string `+` whose number operand formats through the
// per-file `format_value` helpers (issue #1745), so `needs_format` must emit them. Defined in
// `emit_mixed_concat.cpp`.
[[nodiscard]] bool component_mixed_concat(const ir::Component& component);

// The id (`obs::<name>`) of the component's locale-epoch observable (the `epoch_changed` member of
// `tessera::appfw::LocaleService`, bound by the i18n shim), or empty. A catalog message depends on
// it. Defined in emit_message.cpp.
[[nodiscard]] std::string locale_epoch_observable(const ir::Component& component);

// Emits an IR `message` (docs/design/message-format.md section 5) as one full-expression over the
// cached `LocaleService` pointer. Defined in emit_message.cpp.
[[nodiscard]] ExprEmission emit_message(const ir::Expr& expr, const ir::Component& component,
                                        const LocalBindings& locals,
                                        std::span<const ir::RecordType> records = {});

// Emits `[...a, x]` (ADR-111 item 3) over `tessera::ui::concat_list`. Defined in
// emit_list_concat.cpp.
[[nodiscard]] ExprEmission emit_list_concat(const ir::Expr& expr, const ir::Component& component,
                                            const LocalBindings& locals,
                                            std::span<const ir::RecordType> records);

// `length(prop::panels)` of an indexed slot (ADR-131, issue #1610): the entry count member the
// generated build() records, or empty when `expr` is not a `list<element>` prop ref.
[[nodiscard]] std::string slot_entries_count(const ir::Expr& expr, const ir::Component& component);

// Emits `list[i]` (issue #1610, ADR-134) over `tessera::ui::list_at` (a zero fallback, no copy),
// `list_at_or` or `list_member_or`. Defined in emit_list_sort.cpp.
[[nodiscard]] ExprEmission emit_list_index(const ir::Expr& expr, const ir::Component& component,
                                           const LocalBindings& locals,
                                           std::span<const ir::RecordType> records);

// Emits `list.sort(...)` (issue #1625) over `tessera::ui::sorted_list`, `sort_by` or `sort_list`.
// Defined in emit_list_sort.cpp.
[[nodiscard]] ExprEmission emit_list_sort(const ir::Expr& expr, const ir::Component& component,
                                          const LocalBindings& locals,
                                          std::span<const ir::RecordType> records);

// Emits `list.map(item => <value>)` in a value position (issue #1533) over
// `tessera::ui::map_list` (or `map_list_indexed` when the arrow names an index). Defined in
// emit_list_sort.cpp.
[[nodiscard]] ExprEmission emit_list_map(const ir::Expr& expr, const ir::Component& component,
                                         const LocalBindings& locals,
                                         std::span<const ir::RecordType> records);

// Emits `list.reduce((acc, item) => <value>, init)` (issue #1533) over
// `tessera::ui::reduce_list`. Defined in emit_list_sort.cpp.
[[nodiscard]] ExprEmission emit_list_reduce(const ir::Expr& expr, const ir::Component& component,
                                            const LocalBindings& locals,
                                            std::span<const ir::RecordType> records);

// Emits an IR template: folded text when no part substitutes, else one immediately invoked lambda
// that appends each part with the formatting of the text bindings (#1222). Defined in
// emit_message.cpp.
[[nodiscard]] ExprEmission emit_template(const ir::Expr& expr, const ir::Component& component,
                                         const LocalBindings& locals);

// Emits an initializer expression: a state/prop/animated initial value position, where an IR array
// literal becomes a braced C++ list (`std::vector<std::string> items_ = {"a", "b"};`). Everywhere
// else `emit_expr` rejects an array literal loudly.
// `records` (ADR-103) is the module's record table: a record value names the C++ type of an
// optional list member from it. Empty keeps every caller that has no table as it was.
[[nodiscard]] ExprEmission emit_initializer_expr(const ir::Expr& expr,
                                                 const ir::Component& component,
                                                 std::span<const ir::RecordType> records = {});

// True when `expr` reads a prop of its component (a `prop::` ref anywhere in the tree). A state
// whose initial reads a prop cannot take it in a member initializer: the owner writes the prop in
// its apply_props() after the callee is constructed (issue #1055).
[[nodiscard]] bool reads_prop(const ir::Expr& expr);

// The seeded-once flag of a state whose initial reads a prop.
[[nodiscard]] std::string state_seeded_name(std::string_view state_id);

// Emits the body of an inline handler or preview: one line per action. `records` is the module's
// record type table (ADR-056 decision 1, #834): a `set` of a record-typed state splits its dirty
// bit into one per changed field. The default empty table keeps every record-free handler's bytes.
[[nodiscard]] std::optional<std::string> emit_actions(std::span<const ir::Action> actions,
                                                      const ir::Component& component,
                                                      std::span<const ir::Param> params,
                                                      std::span<const ir::RecordType> records,
                                                      std::string& error);

// ADR-111 item 4: `map<string,V>` calls (emit_map_ops.cpp). `is_map_call` is also true for an
// `includes` whose receiver is a map-typed state or prop.
[[nodiscard]] bool is_map_call(const ir::Expr& expr, const ir::Component& component);
[[nodiscard]] ExprEmission emit_map_call(const ir::Expr& expr, const ir::Component& component,
                                         const LocalBindings& locals,
                                         std::span<const ir::RecordType> records);
// `mapOf(k, v, ...)` as a braced `StringMap` initializer, for a position that knows its type.
[[nodiscard]] ExprEmission emit_map_initializer(const ir::Expr& expr,
                                                const ir::Component& component,
                                                const LocalBindings& locals,
                                                std::span<const ir::RecordType> records);

// `If` and `ForEach` actions as C++ statements appended to `body` (emit_control.cpp). Issue
// #1533: `emit_jump_action` is the `break`/`continue`/`return` spelling, true only for those
// kinds, so `emit_one_action` delegates to it.
[[nodiscard]] bool emit_jump_action(const ir::Action& action, std::string& body);

// `If` and `ForEach` actions as C++ statements appended to `body` (emit_control.cpp).
[[nodiscard]] bool emit_control_action(const ir::Action& action, const ir::Component& component,
                                       std::span<const ir::Param> params,
                                       std::span<const ir::RecordType> records, std::string& body,
                                       std::string& error);

// One interpolated text node: ordinal matches the generated node_N variables.
struct DynamicText {
    unsigned ordinal = 0;
    const ir::Expr* text = nullptr;
    // The node's `wrap` prop when it is a TextArea (issue #1252): -1 = absent, 0 = "none",
    // 1 = "word". Paint rebuilds the payload every apply_state, so the flag rides along here.
    int wrap_mode = -1;
};

// One generated component instance: a `Component` node of the emitted component (pre-order ordinal
// matches the generated node_N variables) and the referenced component.
struct ComponentInstance;

// One prop passed to an instance (`docs/specs/component-model-v1.md` section 3): an ordinary value
// prop (`value`), or a record-typed callback prop resolved to a handler (`callback`).
struct PropBinding {
    std::string name;                // declared prop name
    std::string type;                // declared IR type
    const ir::Expr* value = nullptr; // value prop
    std::string callback;            // generated callable name of a callback prop
    // Issue #1196: the loop names the bound handler reads (`Handler::captures`). Non-empty only for
    // a callback prop of an instance inside a list template; the lambda passes their current
    // values and the per-item refresh rebinds it when they change. Issue #1239: for a record loop
    // item read only through dotted leaves the per-item emitter expands this to the leaf paths.
    std::vector<std::string> captures{};

    [[nodiscard]] bool is_callback() const {
        return value == nullptr;
    }
};

struct ComponentInstance {
    unsigned ordinal = 0;
    std::string component_id; // IR id, `comp::<Name>`
    std::string type_name;    // generated C++ struct name (the component name)
    bool takes_children = false;
    std::vector<PropBinding> props; // declared prop order, then callback props
    // Non-zero when the instance is inside a list template: the ordinal of that template's loop
    // node. Such an instance is owned by the keyed item record (`Item_<n>`), one per item, instead
    // of by a caller struct member (docs/design/compiler-node-state.md section 3).
    unsigned template_ordinal = 0;
    // True when the referenced component (or one nested under it) declares a behavior, so the
    // owner's attach/refresh/detach_behaviors must recurse into this instance (issue #1174).
    bool behaviors = false;
    // True when the referenced component (or one nested under it) declares a `useService`, so the
    // owner's mount(context) must hand the context to this instance (issue #1216).
    bool services = false;
    // True when the referenced component (or one nested under it) uses `ref.focus()` / `ref.blur()`
    // / `focusFirst()`, so the owner's attach_behaviors must lend it the router's FocusManager
    // through `set_focus_manager` (the actions are silent no-ops without one).
    bool focus = false;
    // A conditional instance whose subtree is built on the first show instead of in build()
    // (docs/design/compiler-node-state.md, "lazy branch"); see mark_lazy_branches.
    bool lazy = false;
    // A multi-root instance (ADR-133): it has no node, so the owner applies it in its own pass.
    bool hostless = false;

    [[nodiscard]] bool in_template() const {
        return template_ordinal != 0;
    }
};

struct NodeEmitState; // emit_node.hpp

// The generated form-state binding of one component (form_binding.hpp). The node emitter consults
// it to store a bound Field's slot widget and to bind the generated edit event.
struct FormPlan;

// The generated `node_N` id expression for a node (the IR `uiId` when numeric, otherwise the
// pre-order placeholder; inside a list item the template id is offset by the item index).
[[nodiscard]] std::string node_id_text(const ir::Node& node, NodeEmitState& state,
                                       std::string& error);

// True when the component declares the static `children` slot (ir-v1.md section 3.4).
[[nodiscard]] bool component_takes_children(const ir::Component& component);

// True when the callee must record where it placed its Slot: some component of `module` puts a
// conditional or list node directly in the slot content of an instance of `component` (#1171,
// #1179), or the callee's own Slot has conditional or list siblings (#1180).
[[nodiscard]] bool component_needs_slot_position(const ir::IrModule& module,
                                                 const ir::Component& component);

// The module's component record for an IR component id, or nullptr when the id is unknown.
[[nodiscard]] const ir::Component* find_module_component(const ir::IrModule& module,
                                                         std::string_view id);

// The generated struct member that owns a referenced component instance.
[[nodiscard]] std::string instance_member(unsigned ordinal);

// The shared unsupported-diagnostic sink of the composition emitters.
[[nodiscard]] bool fail_unsupported(std::string& error, std::string message);

// Finds `id` among the module's components, or null.
[[nodiscard]] const ir::Component* find_component(const ir::IrModule& module, std::string_view id);

// Collects the `Component` nodes of one component's tree in pre-order; sets `error` for the
// deferred forms (a conditional or looped instance, component props, an instance inside a list
// template) and returns false.
[[nodiscard]] bool collect_component_instances(const ir::IrModule& module,
                                               const ir::Component& component,
                                               std::vector<ComponentInstance>& instances,
                                               std::string& error);

// The generated component headers a component's source/header must include, sorted by name.
[[nodiscard]] std::vector<std::string> component_includes(const ir::IrModule& module,
                                                          const ir::Component& component);

// Emits one `Component` node: its host node, the caller's slot content, and the instance's
// build() call (emit_composition.cpp).
[[nodiscard]] bool emit_component_node(CppWriter& writer, const ir::Node& node,
                                       NodeEmitState& state, std::string& variable,
                                       std::string& error);

// Rejects a reference cycle in the component graph before any file is emitted (a cycle would make
// the generated structs infinitely recursive); true when a cycle was reported.
[[nodiscard]] bool reject_component_cycle(const ir::IrModule& module, std::string& error);

// An interpolated element metadata value (`id`, `className`, `role`, `focusGroup`, `aria-*`,
// `automationId`).
// The generated component owns the current string (node metadata stays a borrowed view) and only
// re-applies it when the hash changes; id/className mark Dirty::Style through the node setters.
enum class MetadataField : std::uint8_t {
    ElementId,
    ClassName,
    Role,
    FocusGroup,
    Aria,
    Style,
    ImageSrc,
    MarkdownSource,
};

struct ControlledInput;
struct DynamicPlan;

struct DynamicMetadata {
    unsigned ordinal = 0;
    MetadataField field = MetadataField::ElementId;
    std::string name; // the aria attribute name, for MetadataField::Aria
    const ir::Expr* value = nullptr;
};

// ADR-066 item 3: whether the component needs `tessera/ui/scene/list_ops.hpp` (emit_list_ops.cpp).
// The header include is emitted only when it does, so every other component keeps its exact
// previous bytes.
[[nodiscard]] bool uses_list_ops(const ir::Component& component);

// Whether a handler holds `ref.focus()` / `ref.blur()`, also inside an `if` branch
// (emit_focus.cpp): the generated base then declares `focus_manager_`.
[[nodiscard]] bool component_uses_focus_actions(const ir::Component& component);
// True when a component instance in the subtree of `node` uses a focus action, directly or through
// its own instances (the transitive half of `component_uses_focus_actions`, for forwarding).
[[nodiscard]] bool node_instances_use_focus(const ir::IrModule& module, const ir::Node& node,
                                            unsigned depth);
// `r.scrollIntoView()` (ADR-110): the header then includes the scroll system.
[[nodiscard]] bool component_uses_scroll_actions(const ir::Component& component);
// The scene-action includes of the header: `scroll.hpp` and `focus.hpp` (emit_focus.cpp).
void emit_scene_action_includes(CppWriter& writer, const ir::Component& component);
// True when mount()/unmount() have service work to do beyond instances and overlays: an
// observable subscription or a persisted state (emit_storage.cpp).
[[nodiscard]] bool uses_mount_services(const ir::Component& component);
// ADR-110: the statement that stores a persisted state after a `set` of `target`; empty otherwise.
[[nodiscard]] std::string storage_write_line(const ir::Component& component,
                                             const std::string& target);
// #1236: a `set` of a writable environment value asks the host (emit_environment.cpp).
[[nodiscard]] bool emit_environment_set(const ir::Action& action, const ir::Component& component,
                                        const std::string& value, std::string& body,
                                        std::string& error);

// ADR-100 (emit_focus.cpp): whether a handler holds `e.stopPropagation()`, also inside an `if`
// branch; the owner then declares `stop_propagation_requested_` and each scene-event adapter that
// calls such a handler reads it back to end the dispatch.
[[nodiscard]] bool handler_stops_propagation(const ir::Handler& handler);
[[nodiscard]] bool component_uses_stop_actions(const ir::Component& component);
void emit_stop_propagation_field(CppWriter& writer, const ir::Component& component);
// Issue #1327 (emit_focus.cpp): the same pair for `e.preventDefault()`.
[[nodiscard]] bool handler_prevents_default(const ir::Handler& handler);
void emit_prevent_default_field(CppWriter& writer, const ir::Component& component);

// Emits the component header/source (emit_header.cpp / emit_component.cpp). `module` supplies the
// referenced components for composition and the `children` slot.
[[nodiscard]] bool emit_component_header(const ir::Component& component, const ir::IrModule& module,
                                         const std::vector<const ir::Binding*>& bindings,
                                         const std::vector<DynamicText>& dynamic_text,
                                         const std::vector<DynamicMetadata>& dynamic_metadata,
                                         const std::vector<ControlledInput>& controlled_inputs,
                                         const DynamicPlan& plan, const FormPlan& forms,
                                         const std::vector<ComponentInstance>& instances,
                                         GeneratedFile& file, std::string& error);

// Emits the effect deps-hash helpers, mount/update_effects/unmount and the child-instance
// lifecycle propagation (emit_lifecycle.cpp). Per-item component instances follow the owner's
// lifecycle: they mount when the owner mounts (or when their item is created afterwards), update
// with it, and unmount before their item is dropped.
[[nodiscard]] bool emit_lifecycle(const ir::Component& component, const ir::IrModule& module,
                                  const std::vector<const ir::Binding*>& bindings,
                                  const std::vector<ComponentInstance>& instances,
                                  const DynamicPlan& plan,
                                  const std::vector<ControlledInput>& controlled_inputs,
                                  bool has_image_loads, CppWriter& writer, std::string& error);

// Appends the one header-only `<Component>.g.hpp` of the ADR-040 generated base to `files`, or sets
// `error` and returns false. `options` carries the emission switches; the only one today is the
// `#line` map, which is off by default so the committed goldens stay byte-identical.
[[nodiscard]] bool emit_component(const ir::Component& component, const ir::IrModule& module,
                                  std::vector<GeneratedFile>& files, std::string& error,
                                  CodegenOptions options = {});

// One stylesheet of the module that the caller supplied a blob for, in `module.stylesheets` order.
struct ResolvedStylesheet {
    std::string_view id;
    std::string_view path;
    std::span<const std::uint8_t> bytes;
    std::string_view table_source; // ADR-120 constexpr tables; empty when the caller sent none
};

// The C++ identifier suffix of a `StylesheetRef::id` (`css::ui/app` -> `css_ui_app`): every run of
// non-alphanumeric characters becomes one `_` (emit_stylesheet_embed.cpp).
[[nodiscard]] std::string stylesheet_identifier(std::string_view id);

// Emits `<module.name>_stylesheets.hpp` (docs/specs/compiled-stylesheet-v1.md section 9): one
// `inline constexpr` array per resolved sheet, then the `kEmbeddedStylesheets` table of the
// engine's `tessera::ui::style::EmbeddedStylesheet` records, in `sheets` order. Deterministic: same
// sheets, same bytes.
[[nodiscard]] std::string emit_stylesheet_header(std::string_view module_name,
                                                 std::span<const ResolvedStylesheet> sheets);

// Emits `<module.name>_style_tables.hpp` (ADR-120): each sheet's constexpr tables in the namespace
// `style_tables_<id>` and the `kStaticStylesheets` table of `tessera::ui::style::StaticStylesheet`.
[[nodiscard]] std::string emit_style_tables_header(std::string_view module_name,
                                                   std::span<const ResolvedStylesheet> sheets);

// Emits `<module.name>_theme.hpp` (docs/specs/compiled-stylesheet-v1.md "Theme asset blob"): one
// `inline constexpr` byte array named `kThemeBlob` and the `kEmbeddedTheme` record of the engine's
// `tessera::ui::style::EmbeddedTheme`. Deterministic: same bytes, same file.
[[nodiscard]] std::string emit_theme_header(std::string_view module_name,
                                            std::span<const std::uint8_t> bytes);

// `Path` -> `PaintKind::Vector` (emit_vector.hpp): the synthesized SVG asset of every `Path` node
// and the `<module.name>_vector_assets.hpp` file that embeds them as an `AssetBundle`.
struct VectorAsset;
[[nodiscard]] bool collect_vector_assets(const ir::IrModule& module,
                                         std::vector<VectorAsset>& assets, std::string& error);
[[nodiscard]] std::string emit_vector_assets_header(std::string_view module_name,
                                                    std::span<const VectorAsset> assets);

// An injective C++ identifier fragment for a CSS custom property name (`--pad-x`): letters and
// digits stay, every other byte becomes `_` plus a code (`-` is `_d`, `_` is `_u`, anything
// else `_xHH`). The older `-`/`:` to `_` fold maps `--pad-x` and `--pad_x` to one member, which
// is a duplicate-declaration compile error in generated code (ADR-113).
[[nodiscard]] inline std::string custom_property_fragment(std::string_view name) {
    constexpr std::string_view kHex = "0123456789ABCDEF";
    std::string out;
    for (const char raw : name) {
        const auto c = static_cast<unsigned char>(raw);
        if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
            out += raw;
        } else if (c == '-') {
            out += "_d";
        } else if (c == '_') {
            out += "_u";
        } else {
            out += "_x";
            out += kHex[c >> 4];
            out += kHex[c & 0xF];
        }
    }
    return out;
}

} // namespace tessera::compiler::codegen::internal
