// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/component.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/compiler/ir/types.hpp"
#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/front_end_options.hpp"
#include "tessera/compiler/jsx/source_map.hpp"
#include "tessera/compiler/lowering/name_resolver.hpp"

#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::lowering {

// ADR-140 section 2 (#1796): a module-scope user type guard helper available to a call
// (`function isDog(v: unknown): v is Dog { return <predicate>; }`). The predicate is lowered with
// `param` bound to the call argument and wrapped in an IR `typeGuard` expression.
struct TypeGuardBinding {
    std::string name;
    std::string param;
    const jsx::Expr* predicate = nullptr;
};

// ADR-140 section 3.1 (#1797): a module-scope helper function in the interpreted tier. `body` is
// the parsed `Block` expression (const locals and a final `return`).
struct FunctionBinding {
    std::string name;
    std::vector<std::string> params;
    const jsx::Expr* body = nullptr;
};

// Slice 9: a component tag that the component being lowered may reference (declared in the same
// file, or imported from another project file). `id` is the IR component id of the declaration.
// ADR-140 section 3.2 (#1797): the same bindings make a component name a first-class value in
// the interpreted tier (a dynamic component or a higher-order component argument).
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

// Everything lowering needs that the AST does not carry: the source map for spans, the
// project-relative path for `SourceSpan.file`, and the reference resolver.
struct ExpressionLoweringContext {
    const jsx::SourceMap& source_map;
    std::string_view file;               // project-relative, POSIX separators
    const NameResolver* names = nullptr; // null: every reference is TESSERA_IR_UNRESOLVED
    // ADR-126: the props of a Stage3D element are frame expressions. There `Math.sin(x)` (and the
    // bare `sin(x)`) lowers to the frame functions of ir::is_frame_function; elsewhere those names
    // stay unsupported.
    bool frame_functions = false;
    // Issue #1610 (ADR-134): the declared types an index read dispatches on. `a[i]` over a declared
    // `list<T>` is a list read whose out-of-range value is T's zero value; over a `map<string,V>`
    // it is a map read. Null when unknown (the single-expression entry points).
    const std::vector<ir::Prop>* props = nullptr;
    const std::vector<ir::State>* states = nullptr;
    const std::vector<ir::RecordType>* records = nullptr;
    // ADR-140 section 1: the tier of the unit being lowered. Dynamic expressions and checked
    // casts lower only for the interpreted tier.
    jsx::Tier tier = jsx::Tier::Compiled;
    // ADR-140 section 2: the module-scope type guard helpers, and the type names the module
    // declares (so a checked cast to one is recognised). Empty in the single-expression entry
    // points.
    const std::vector<TypeGuardBinding>* type_guards = nullptr;
    const std::vector<std::string>* declared_types = nullptr;
    // ADR-140 section 3.1/3.2 (#1797): the interpreted tier's module helpers and component
    // declarations, usable as function values.
    const std::vector<FunctionBinding>* functions = nullptr;
    std::span<const ComponentRef> component_refs{};
    // ADR-140 section 3.1/3.2 (#1797): internal node-lowering state, when a function body's JSX is
    // lowered inside a component node (null for the single-expression entry points). The lowerer
    // reads it only to lower a JSX element value through the node rules.
    void* node_state = nullptr;
};

// The lowerer stops at the first error, so this holds exactly one entry today. It is a vector so
// the collecting pass of a later slice can report more without changing the signature.
using ExpressionLoweringErrors = std::vector<jsx::Diagnostic>;
using ExpressionLoweringResult = std::expected<ir::ExprPtr, ExpressionLoweringErrors>;

// Lowers one pure expression (docs/specs/jsx-subset-v1.md section 8) to the expression shape of
// docs/specs/ir-v1.md section 4: literal, ref, unary, binary, conditional, template and call.
// Anything else is a TESSERA_IR_* error, and a failing subtree yields no IR at all: the expected
// holds diagnostics, never a partially built tree.
//
// `expr` must be non-null and outlive the call; nothing in `context` is retained.
ExpressionLoweringResult lower_expression(const jsx::Expr& expr,
                                          const ExpressionLoweringContext& context);

} // namespace tessera::compiler::lowering
