// SPDX-License-Identifier: MIT

#pragma once

#include "emit_line_map.hpp"
#include "emit_locals.hpp"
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

// Resolves an effect dependency on a behavior output (`beh::<name>.<field>`) to the generated
// output accessor member and C++ type (ADR-144, behavior-hooks-v1.md section 5). Defined in
// emit_expr_names.cpp. False with `error` set when the behavior/output does not exist or the type
// has no C++ form.
[[nodiscard]] bool behavior_dep_member(const ir::Component& component, const ir::IrModule& module,
                                       std::string_view dep, std::string& member, std::string& type,
                                       bool& is_record, std::string& error);

// The reference namespaces that resolve to generated members: `state::`, `prop::`, `ref::`,
// `anim::` and `env::`. Declared here because both the expression and the action emitter ask.
inline constexpr std::string_view kStatePrefix = "state::";
inline constexpr std::string_view kAnimPrefix = "anim::";
inline constexpr std::string_view kEnvPrefix = "env::";

// The `AnimatedScalar` controller behind an animated cell (`anim::x` -> `anim_x_scalar_`). The
// plain `anim_x_` field keeps the sampled value every expression reads.
[[nodiscard]] std::string animated_controller_name(std::string_view ir_id);

// The member that remembers which handler to run when the animated cell's current set completes
// (`anim::x` -> `anim_x_on_complete_`): the 1-based index into `Component::handlers`, 0 for none.
[[nodiscard]] std::string animated_on_complete_name(std::string_view ir_id);

// True when any handler action of `component` carries an `onComplete` for the animated cell.
[[nodiscard]] bool animated_has_completion(const ir::Component& component, std::string_view ir_id);

// Emits one IR expression as C++ source; `locals` supplies the loop item/index of a list template.
// A nullopt `text` carries the error message in `error`.
struct ExprEmission {
    std::string text;
    std::string error;
};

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
    // How many values the bound handler takes. A scalar callback's handler may take a prefix of
    // the prop's parameters; the rest are dropped.
    std::size_t passed_values = 0;

    [[nodiscard]] bool is_callback() const {
        return value == nullptr;
    }
};

// One context value a per-item instance takes: the owner keeps the last value in `member` and
// hands it to every live item through `setter`, and to each item built or revived later.
struct ItemContext {
    std::string context;
    std::string setter; // `set_environment_<name>` or `set_forwarded_<Ctx>`
    std::string member;
    std::string cpp_type;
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
    // The contexts a per-item instance consumes or forwards; see fill_item_contexts.
    std::vector<ItemContext> item_contexts{};

    [[nodiscard]] bool in_template() const {
        return template_ordinal != 0;
    }
};

struct NodeEmitState; // emit_node.hpp

// The generated form-state binding of one component (form_binding.hpp). The node emitter consults
// it to store a bound Field's slot widget and to bind the generated edit event.
struct FormPlan;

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
    PathData,
    MarkdownSource,
    TabIndex,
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

// Emits the component header/source (emit_header.cpp / emit_component.cpp). `module` supplies the
// referenced components for composition and the `children` slot. `custom_elements` holds the
// static `<CustomElement>` sites collected for the component (issue #1432).
struct CustomElementSite;

// One stylesheet of the module that the caller supplied a blob for, in `module.stylesheets` order.
struct ResolvedStylesheet {
    std::string_view id;
    std::string_view path;
    std::span<const std::uint8_t> bytes;
    std::string_view table_source; // ADR-120 constexpr tables; empty when the caller sent none
};

// `Path` -> `PaintKind::Vector` (emit_vector.hpp): the synthesized SVG asset of every `Path` node
// and the `<module.name>_vector_assets.hpp` file that embeds them as an `AssetBundle`.
struct VectorAsset;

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
