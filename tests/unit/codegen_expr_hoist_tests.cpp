// SPDX-License-Identifier: MIT

// Expression hoisting (src/expr_hoist.hpp): a pure subtree that lowering inlined once per use is
// emitted once as a member function of the generated base. Hand-built IR: a doubling chain whose
// tree has 2^depth leaves, which the verbatim spelling would print in full.

#include "core/codegen_internal.hpp"
#include "expr/emit_expr.hpp"
#include "expr/expr_hoist.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace {

namespace ir = tessera::compiler::ir;
namespace internal = tessera::compiler::codegen::internal;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

ir::ExprPtr doubling(int depth) {
    if (depth == 0) {
        return ir::make_ref("prop::n");
    }
    return ir::make_binary("+", doubling(depth - 1), doubling(depth - 1));
}

ir::Component component_with_int_prop() {
    ir::Component component;
    component.name = "Chain";
    component.props.push_back(ir::Prop{"n", "int", nullptr, false});
    return component;
}

std::size_t count_of(std::string_view text, std::string_view needle) {
    std::size_t count = 0;
    for (std::size_t at = text.find(needle); at != std::string_view::npos;
         at = text.find(needle, at + needle.size())) {
        ++count;
    }
    return count;
}

void test_inactive_scope_spells_the_whole_tree() {
    const ir::Component component = component_with_int_prop();
    const ir::ExprPtr chain = doubling(7);
    const internal::ExprEmission plain = internal::emit_expr(*chain, component);
    check(plain.error.empty(), "the chain emits");
    check(count_of(plain.text, "prop_n_") == 128, "without a hoister every leaf is printed");
}

void test_chain_is_linear_and_shares_subtrees() {
    const ir::Component component = component_with_int_prop();
    const ir::ExprPtr chain = doubling(14);
    internal::ExprHoister hoister;
    internal::ExprEmission emitted;
    {
        const internal::ExprHoistScope scope(hoister);
        emitted = internal::emit_expr(*chain, component);
    }
    check(emitted.error.empty(), "the hoisted chain emits");
    check(emitted.text ==
              "tessera_expr_" + std::to_string(hoister.declarations().size() - 1) + "()",
          "the root is a call of the outermost function");
    internal::CppWriter writer;
    hoister.write_definitions(writer, "Chain");
    // 2^14 leaves collapse into a chain of calls: one function per level that reaches the
    // threshold, each body naming the previous level twice and nothing else.
    check(writer.text.size() < 4000, "the definitions are linear in the depth");
    check(count_of(writer.text, "prop_n_") <= 2 * 16, "no leaf is printed more than once per body");
    check(writer.text.find("-> decltype(auto)") == std::string::npos,
          "an int result is returned by value");
}

void test_equal_subtrees_share_one_function() {
    const ir::Component component = component_with_int_prop();
    const ir::ExprPtr first = doubling(6);
    const ir::ExprPtr second = doubling(6);
    internal::ExprHoister hoister;
    const internal::ExprHoistScope scope(hoister);
    const internal::ExprEmission a = internal::emit_expr(*first, component);
    const internal::ExprEmission b = internal::emit_expr(*second, component);
    check(a.text == b.text, "structurally equal trees call the same function");
    check(a.text.rfind("tessera_expr_", 0) == 0, "a 64 leaf tree is hoisted");
}

void test_small_tree_and_loop_locals_stay_inline() {
    const ir::Component component = component_with_int_prop();
    internal::ExprHoister hoister;
    const internal::ExprHoistScope scope(hoister);
    const ir::ExprPtr small = doubling(2);
    check(internal::emit_expr(*small, component).text.find("tessera_expr_") == std::string::npos,
          "a small tree stays inline");
    const ir::ExprPtr big = doubling(8);
    const internal::LocalBindings locals{internal::LocalBinding{"row", "row", "int"}};
    check(internal::emit_expr(*big, component, locals).text.find("tessera_expr_") ==
              std::string::npos,
          "an expression under loop locals is never hoisted");
    check(hoister.empty(), "nothing was registered");
}

} // namespace

int main() {
    test_inactive_scope_spells_the_whole_tree();
    test_chain_is_linear_and_shares_subtrees();
    test_equal_subtrees_share_one_function();
    test_small_tree_and_loop_locals_stay_inline();
    return failures == 0 ? 0 : 1;
}
