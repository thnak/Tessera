// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/action.hpp"
#include "tessera/compiler/ir/component.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/ir/types.hpp"
#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"
#include "tessera/compiler/jsx/source_map.hpp"
#include "tessera/compiler/lowering/custom_element.hpp"
#include "tessera/compiler/lowering/expression_lowering.hpp"
#include "tessera/compiler/lowering/type_alias.hpp"
#include "tessera/compiler/rules/analyzed_module.hpp"
#include "tessera/compiler/rules/component_analysis.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Slice 6 of docs/design/jsx-ir-lowering.md: lower the hook declarations and `bind::` bindings of
// one analysed component to the IR component data of docs/specs/ir-v1.md sections 2, 2.1 and 6.
// JSX nodes, props and cross-file components are later slices; this API never reads the returned
// element.
namespace tessera::compiler::lowering {

// Slice 9: a component tag that the component being lowered may reference (declared in the same
// file, or imported from another project file). `id` is the IR component id of the declaration.
struct ComponentRef {
    std::string name; // tag as written
    std::string id;   // `comp::<Name>`
    // True for a component bound by an `import` statement. An imported name shadows an intrinsic
    // element of the same name in that file (issue #291, jsx-subset-v1.md section 4); a component
    // declared in the same file does not.
    bool imported = false;
    // True for a component bound by `lazy(() => import("./X"))` (ADR-121): its instances carry
    // `ir::Node::lazy`, a commitment to build on the first show.
    bool lazy = false;
};

// Issue #463: a CSS module bound in one file by `import styles from "./X.module.css"`. `classes` is
// the scan's class map (sorted by `local`, unique), so a `styles.<ident>` resolves without a second
// read of the CSS file; `path` is the project-relative path its diagnostics name.
struct CssModuleBinding {
    std::string binding; // the local name the class map is bound to (`styles`)
    std::string path;    // project-relative POSIX path of the module sheet
    std::vector<ir::StylesheetClass> classes;
};

// Issue #463: one class a component read through a binding. The module pass compares the union of
// these against each module sheet's class map to report `TESSERA_CSS_MODULE_UNUSED_CLASS`.
struct CssModuleUse {
    std::string path;  // project-relative POSIX path of the module sheet
    std::string local; // the authored class name
};

// ADR-103: one declared prop of a component, as an instance of it sees it: the name and the IR type
// (`options`, `ChartOptions`). A caller needs only these to lower an object literal passed to the
// prop, so the table does not carry defaults or the callee's AST.
struct CalleeProp {
    std::string name;
    std::string type;
};

// The declared props of every project component, by IR component id (`comp::<Name>`). Built by
// `lower_project` before any component is lowered, so a caller reaches the type of a callee in
// another file. Null in the single-component entry points, where an object literal on a component
// reference stays unsupported.
using CalleeProps = std::unordered_map<std::string, std::vector<CalleeProp>>;

// One component: its AST item, the analysis of that item, and where its spans live. The analysis
// must be the one produced from `component`; `source_map` must be the map of the same source.
struct HookLoweringContext {
    const jsx::ModuleItem& component;
    const rules::ComponentAnalysis& analysis;
    const jsx::SourceMap& source_map;
    std::string_view file; // project-relative, POSIX separators
    // Slice 9: the component tags this component may reference, local first and imported after.
    // Empty for the single-component entry points, where any component tag is rejected.
    std::span<const ComponentRef> component_refs{};
    // Slice 4: the module the component was parsed from, used to resolve its props type alias
    // (`props: Props` -> `type Props = {...}`). Null in the single-component entry points, where a
    // component's declared prop records then stay unlowered (the documented gap).
    const jsx::Module* module = nullptr;
    // Slice 4 (cross-file): every type name visible in the project files, resolved through imports
    // and re-exports by `lower_project` (issue #70). Null keeps the same-file-only alias walk.
    const TypeNameTable* types = nullptr;
    // ADR-051 slice 3: the module's record type table (docs/specs/ir-v1.md section 2.2). A
    // `useState` initial or a prop default whose declared type names a record here is an object
    // literal that becomes an `ir::Record`. Null in the single-component entry points, where an
    // object literal in such a position stays unsupported.
    const std::vector<ir::RecordType>* records = nullptr;
    // Issue #804 (owner decision): an anonymous object type in a props value position names the
    // record the collection pass synthesized for it. Keyed by node pointer, valid for the lifetime
    // of the parsed ASTs. Empty in the single-component entry points, where an anonymous object
    // type stays unsupported exactly as before.
    const std::unordered_map<const jsx::TypeNode*, std::string>* anonymous_records = nullptr;
    // Issue #463: the CSS modules this file imports, so `className={styles.title}` can resolve the
    // authored class against that file's own map. Empty when the file imports no module sheet.
    std::span<const CssModuleBinding> css_modules{};
    // ADR-066 item 5 (issue #802): the module's `createContext` consts, so a `useContext` call can
    // name its context's IR type, default and id. Null in the single-component entry points, where
    // a `useContext` stays the unsupported API it was.
    const rules::AnalyzedModule* analyzed = nullptr;
    // The component's declared prop records, lowered before its handlers and nodes so a callback
    // prop can be forwarded or called with its declared type (issue #286). Null when the props type
    // has no resolvable object type.
    const std::vector<ir::Prop>* declared_props = nullptr;
    // The names of the string props among them that are declared as a literal union (an enum-like
    // value): a prop's IR type is plain `string`, so `useDeferredValue` needs this (#960).
    const std::vector<std::string>* enum_like_props = nullptr;
    // ADR-103: the declared props of every project component, so an object literal (or an array of
    // them) on a component reference lowers against the callee's record-typed prop.
    const CalleeProps* callee_props = nullptr;
    // Issue #1610: the component's lowered states, once the hooks are lowered, so an index read
    // in a node or a handler knows a state list's element type. Null while the hooks lower.
    const std::vector<ir::State>* states = nullptr;
    // The project's custom-element manifests (issue #1432 slice 6): `<CustomElement>` resolves its
    // literal `element` against this table. Empty when no manifest was supplied.
    std::span<const CustomElementSpec> custom_elements{};
    // ADR-140 sections 1 and 2 (#1796): the unit's tier, its module-scope type guard helpers and
    // its declared type names (checked-cast targets).
    jsx::Tier tier = jsx::Tier::Compiled;
    std::vector<TypeGuardBinding> type_guards{};
    std::vector<std::string> declared_types{};
};

// ADR-140 sections 1 and 2 (#1796): fill the tier, declared type names and module-scope type
// guard helpers of `context` from the module the component was parsed from.
void configure_module_context(HookLoweringContext& context, const jsx::Module& module);

// What an event attribute value resolves to (docs/specs/ir-v1.md sections 2.1 and 6).
enum class HandlerRefKind : std::uint8_t {
    Binding,       // a `// Note: bind::<id>` native handler: `bind::<id>`
    InlineHandler, // a declared setter-call arrow: `handler::N`
};

struct HandlerRef {
    HandlerRefKind kind = HandlerRefKind::InlineHandler;
    std::string id;
};

// A declared name and the IR id it resolves to. The slices after 6 look these up instead of
// rebuilding the analysis.
struct NamedRef {
    std::string name;
    std::string id;
};

struct NamedSetter {
    std::string setter;   // as written, `setCount`
    std::string state_id; // `state::count`
};

struct NamedHandler {
    std::string name;
    HandlerRef ref;
};

// Issue #1612: the declared handler a context value names, resolved to its IR id and signature.
struct HandlerShape {
    std::string id;
    std::vector<ir::Param> params;
    bool returns_void = true;
    bool async = false;
};

// The IR data of one component's hooks and bindings. Everything is in the order
// docs/specs/ir-v1.md section 11 requires: declarations in source order, `bindings` sorted by id.
struct LoweredHooks {
    std::string component_id; // `comp::<Name>`
    std::vector<ir::State> state;
    std::vector<ir::Handler> handlers; // inline setter handlers, `handler::N` from 1
    std::vector<ir::Effect> effects;
    // ADR-064 item 7: behavior calls, in declaration order. Empty for a component that calls none.
    std::vector<ir::Behavior> behaviors;
    // `environment` hook values (docs/specs/jsx-subset-v1.md section 7.1), in declaration order.
    // Empty for a component that reads none.
    std::vector<ir::Environment> environment;
    // ADR-050 section 3.1 (issue #177): `useService<T>()` requirements, in declaration order. Empty
    // for a component that calls none.
    std::vector<ir::Service> services;
    // ADR-067 item 1: `useResource` reads, in declaration order. Empty for a component with none.
    std::vector<ir::Resource> resources;
    // ADR-050 open question 6: `useObservable` reads, in declaration order. Empty for none.
    std::vector<ir::Observable> observables;
    // ADR-115: `useMutation` writes, in declaration order. Empty for a component with none.
    std::vector<ir::Mutation> mutations;
    std::vector<ir::Ref> refs; // `target` stays empty until the node lowering of slice 7
    std::vector<ir::AnimatedValue> animated_values;
    std::vector<ir::Binding> bindings; // event, effect and `_cleanup` bindings, sorted by id
    // Non-fatal findings of the hooks (ADR-104: a literal timer delay below the interval clamp).
    // The node lowering carries them into the component's warnings.
    std::vector<jsx::Diagnostic> warnings;

    // Seams for the node lowering of slice 7 (attributes `ref`, `onX` and `handler::N` numbering).
    std::vector<NamedRef> ref_index;         // `useRef` names
    std::vector<NamedRef> animated_index;    // `useAnimatedValue` names
    std::vector<NamedSetter> setter_index;   // `useState` setters
    std::vector<NamedHandler> handler_index; // declared handler names

    // The next `handler::N` number; slice 7 may build records itself and keep this in step.
    unsigned next_handler_number = 1;

    [[nodiscard]] const NamedRef* find_ref(std::string_view name) const;
    [[nodiscard]] const NamedRef* find_animated(std::string_view name) const;
    [[nodiscard]] const NamedSetter* find_setter(std::string_view name) const;
    [[nodiscard]] const HandlerRef* find_handler(std::string_view name) const;
    // Issue #1612: resolve a declared handler by component name or IR id to its signature.
    [[nodiscard]] std::optional<HandlerShape> handler_shape_by_name(std::string_view name) const;
    [[nodiscard]] std::optional<HandlerShape> handler_shape(std::string_view id) const;

    // Fills the `target` of the ref declared as `name` after slice 7 has assigned the node id.
    // False when no `useRef` with that name was lowered.
    [[nodiscard]] bool set_ref_target(std::string_view name, std::string node_id);

    // Appends an inline handler record for a handler written directly in JSX (slice 7) and
    // returns its `handler::N` id. The numbering continues the source-order sequence started by
    // the declared handlers, which is safe because declarations precede the returned element.
    [[nodiscard]] std::string add_handler(std::vector<ir::Param> params,
                                          std::vector<ir::Action> actions, ir::SourceSpan source,
                                          std::vector<std::string> captures = {});
};

using HookLoweringErrors = std::vector<jsx::Diagnostic>;
using HookLoweringResult = std::expected<LoweredHooks, HookLoweringErrors>;
using HandlerActionsResult = std::expected<std::vector<ir::Action>, HookLoweringErrors>;

// Lowers one component. Preconditions: `analysis.item == &component` and `analysis.ok`; calling
// it for a component the analysis rejected returns one TESSERA_IR_MALFORMED and no IR. Any error
// stops the lowering, so the result is either complete component data or diagnostics, never a
// partially built component.
[[nodiscard]] HookLoweringResult lower_hooks(const HookLoweringContext& context);

// Lowers the statements of a setter-call arrow (docs/specs/jsx-subset-v1.md section 9.2) to IR
// actions. `lower_hooks` uses it for declared inline handlers; slice 7 uses it for an arrow
// written directly as an event value. The arrow's parameters resolve to themselves, so a value
// may read them. A statement that is not a setter call or an animated-value `.set(...)` is a
// TESSERA_IR_UNSUPPORTED.
[[nodiscard]] HandlerActionsResult lower_handler_actions(const jsx::Expr& arrow,
                                                         const HookLoweringContext& context);

// Issue #1196: the same, for an arrow written inside a `.map` list template. `loop_locals` are the
// template's item and index names; they resolve to themselves, so the handler may read them.
// `captures` (optional) receives the subset the actions actually read, in `loop_locals` order;
// the caller stores it on the handler record.
[[nodiscard]] HandlerActionsResult lower_handler_actions(const jsx::Expr& arrow,
                                                         const HookLoweringContext& context,
                                                         std::span<const std::string> loop_locals,
                                                         std::vector<std::string>* captures);

// Checks every `callProp` action of one handler against the declared props: the prop exists and is
// a callback, a `() => void` prop is called with no argument, and a payload prop is called with the
// handler's own parameter of that record type. `params` are the handler's typed parameters.
// Returns the first violation.
[[nodiscard]] std::optional<jsx::Diagnostic>
check_callback_calls(const HookLoweringContext& context, std::span<const ir::Param> params,
                     std::span<const ir::Action> actions, jsx::Span span);

} // namespace tessera::compiler::lowering
