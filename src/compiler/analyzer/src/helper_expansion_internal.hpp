// SPDX-License-Identifier: MIT

#pragma once

#include "hook_expansion_internal.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"

#include <cstddef>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// Internals of the pure-helper expansion (ADR-128). Not installed; only src/compiler/analyzer
// includes it. `helper_inline.cpp` rewrites expressions and inlines calls; `helper_expansion.cpp`
// collects the declarations, checks and normalizes them, and walks the module.
namespace tessera::compiler::jsx::internal {

// docs/specs/pure-helpers-v1.md section 6.
inline constexpr std::size_t kMaxHelperDepth = 8;
inline constexpr std::size_t kMaxHelperNodes = 512;       // one call after inlining
inline constexpr std::size_t kMaxHelperAddedNodes = 4096; // one component, all calls
inline constexpr std::size_t kWarnHelperAddedNodes = 1024;
inline constexpr std::uint32_t kMaxHelperHeight = 128; // Limits::max_nesting_depth

// A declaration before it is normalized.
struct HelperSource {
    ModuleItem* item = nullptr;
    std::vector<std::string> params;
    std::vector<const TypeNode*> param_types;
    const TypeNode* return_type = nullptr;
};

// The names visible while one expression is rewritten.
struct Scope {
    // A helper body is closed: every name must be a parameter, a local or a module constant. A
    // component's names are its own business and are left as written.
    bool closed = false;
    bool cross_file = false;     // inside an instantiated imported body (spans move to the call)
    std::set<std::string> bound; // parameters, arrow parameters, component names
    std::map<std::string, const Expr*> locals; // a helper's `const` locals, already rewritten
};

class HelperPass {
public:
    HelperPass(Module& module, DiagnosticSink& sink, CallSiteMap& call_sites)
        : module_(module),
          sink_(sink),
          call_sites_(call_sites) {}

    // Collects the declarations and fills `module.helpers`, reporting the ones that are not pure.
    void declare();
    // Inlines every helper call of the module's components, reducers and hooks.
    void expand_module();

private:
    // Normalizes one declaration on demand; null when it was rejected.
    std::shared_ptr<const HelperTemplate> normalize(const std::string& name, Span use);
    ExprPtr fold(const std::vector<const Expr*>& statements, std::size_t first, Scope& scope,
                 Span fallback);
    bool check_signature(const HelperSource& source);
    // Rewrites `slot` in place: locals, constants and helper calls.
    void resolve(ExprPtr& slot, Scope& scope);
    void resolve_jsx(JsxNode& node, Scope& scope);
    void resolve_call(ExprPtr& slot, Scope& scope);
    void resolve_identifier(ExprPtr& slot, Scope& scope);
    void statement(Expr& statement, Scope& scope);
    ExprPtr instantiate(const HelperTemplate& helper, std::vector<ExprPtr> arguments, Span call,
                        bool cross_file);
    [[nodiscard]] bool is_helper_name(const std::string& name) const;
    void report(std::string_view code, std::string message, Span span, std::string suggestion = {});
    // Adds to the running size of the expansion; false (reported once) when it passes the cap.
    bool charge(std::size_t nodes, Span span);

    Module& module_;
    DiagnosticSink& sink_;
    CallSiteMap& call_sites_;
    std::map<std::string, HelperSource> sources_;
    std::map<std::string, const Expr*> constants_;
    // Lowercase arrow constants without a full signature: ordinary constants until one is called.
    std::set<std::string> untyped_;
    std::set<std::string> imported_names_;
    std::vector<std::string> normalizing_; // outermost first
    std::vector<std::string> inlining_constants_;
    std::size_t nodes_ = 0; // inlined in the current declaration or component
    std::size_t depth_ = 1; // of the declaration being normalized
    bool failed_ = false;   // the current declaration or expression
};

// Calls `visit` with every child slot of `expr`.
template<typename Visit> void for_children(Expr& expr, Visit&& visit) {
    for (ExprPtr& operand : expr.operands) {
        if (operand) {
            visit(operand);
        }
    }
    for (ObjectProperty& property : expr.properties) {
        if (property.value) {
            visit(property.value);
        }
    }
    if (expr.spread_base) {
        visit(expr.spread_base);
    }
    for (ExprPtr& part : expr.spread_parts) {
        if (part) {
            visit(part);
        }
    }
    for (ExprPtr& key : expr.computed_keys) {
        if (key) {
            visit(key);
        }
    }
}

// Gives `expr` and everything under it one span.
void move_to(Expr& expr, Span span);

// Node count and height of `expr`; `height` of every node is updated on the way.
std::size_t measure(Expr& expr);

// The pass over one compiled-tier module, after the shims and custom hooks were expanded.
void expand_helpers(Module& module, DiagnosticSink& sink, CallSiteMap& call_sites);

} // namespace tessera::compiler::jsx::internal
