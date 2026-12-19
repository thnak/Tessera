// SPDX-License-Identifier: MIT

// Expression hoisting (the codegen half of the "locals are linear" rule). Lowering inlines every
// component-body `const` into each use (Decision 8), so a chain of locals that read each other
// reaches the IR as a tree whose printed form grows exponentially with the chain length. Emitting
// that tree verbatim produced single generated lines of 100k+ characters. The hoister keeps the
// IR as it is and changes the spelling: a large pure subtree is emitted once as a private member
// function of the generated base and every structurally equal occurrence calls it. Dependency
// reads (`binding_reads`) work on the IR, so they still see every cell the subtree reads, and a
// binding that is not dirty still never evaluates it because the call sits where the text was.

#pragma once

#include "core/codegen_internal.hpp"
#include "value_ops.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace tessera::compiler::codegen::internal {

// A subtree with fewer nodes than this stays inline: the text it adds is bounded by this constant
// per occurrence, so the output stays linear in the TSX size.
inline constexpr std::size_t kHoistMinNodes = 20;

class ExprHoister {
public:
    // Hoists `expr` when it is a keyable pure tree of at least `kHoistMinNodes` nodes. `emit`
    // spells the node itself (its operands recurse through `emit_expr`, so inner subtrees are
    // hoisted first). `type_of` gives its text family: a number or bool is returned by value (a
    // call such as `std::clamp` yields a reference into its own temporaries, which must not
    // outlive the full expression), a string keeps whatever the expression yields so a member read
    // is not copied. A conditional is the exception: it returns an owning std::string, because one
    // branch may be a std::string converted to the other branch's view type. An unknown type stays
    // inline. Nullopt means "emit inline"; an emission error is returned as is.
    [[nodiscard]] std::optional<ExprEmission>
    hoist(const ir::Expr& expr, const std::function<ExprEmission()>& emit,
          const std::function<std::optional<TextValueType>()>& type_of);

    [[nodiscard]] bool empty() const {
        return functions_.empty();
    }

    // `auto Name::tessera_expr_N() const` definitions, inner functions first.
    void write_definitions(CppWriter& writer, const std::string& class_name) const;

    // The in-class declarations, one per line and without indentation.
    [[nodiscard]] std::vector<std::string> declarations() const;

private:
    struct Info {
        std::uint64_t id = 0; // 0: not keyable
        std::size_t nodes = 0;
    };
    struct Function {
        std::string name;
        std::string body;
        bool by_value = true;
        // Emit the body into a std::string local and return that: a string conditional can mix an
        // owning branch with a view branch, and the ternary's view would otherwise outlive the
        // temporary it points at.
        bool materialize_string = false;
    };

    Info analyze(const ir::Expr& expr);

    std::unordered_map<std::string, std::uint64_t> interned_;
    std::unordered_map<std::uint64_t, std::size_t> function_of_;
    std::vector<Function> functions_;
};

// Makes `hoister` the active one for this thread until destruction. Hoisting only applies to
// `emit_expr` calls with no loop/payload locals, inside member functions of the generated base.
class ExprHoistScope {
public:
    explicit ExprHoistScope(ExprHoister& hoister);
    ~ExprHoistScope();
    ExprHoistScope(const ExprHoistScope&) = delete;
    ExprHoistScope& operator=(const ExprHoistScope&) = delete;

private:
    ExprHoister* previous_;
};

[[nodiscard]] ExprHoister* active_hoister();

} // namespace tessera::compiler::codegen::internal
