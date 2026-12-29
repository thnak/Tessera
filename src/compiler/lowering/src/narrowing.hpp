// SPDX-License-Identifier: MIT

// TypeScript-like narrowing of nullable values (issue #1533, jsx-subset-v1.md section 8.2). The
// pass runs over a lowered component and does two things: a nullable value used as a condition
// becomes an explicit test (`!= null`, or the JavaScript truthiness of a nullable scalar), and a
// read that a condition proves present is marked in `ir::Expr::present`, which codegen turns into
// an access through the optional. A read that no condition proves keeps no mark, so codegen keeps
// its named error.

#pragma once

#include "tessera/compiler/ir/component.hpp"
#include "tessera/compiler/ir/types.hpp"

#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::lowering::internal {

void narrow_nullables(ir::Component& component, std::span<const ir::RecordType> records);

// The reference paths (`prop::user`, `prop::user.address`) known to hold a value.
using Facts = std::set<std::string, std::less<>>;
// The IR types of the names bound inside the component: loop items, list-operation items and
// handler parameters.
using LocalTypes = std::map<std::string, std::string, std::less<>>;

enum class Position : std::uint8_t {
    Condition, // a boolean: nullable operands become explicit tests
    Value,
    Text, // a text binding, where `a && b` renders nothing for a falsy `a`
};

// The expression half of the pass, in narrowing_expr.cpp.
class Narrower {
public:
    Narrower(const ir::Component& component, std::span<const ir::RecordType> records)
        : component_(component),
          records_(records) {}

    void rewrite(ir::ExprPtr& expr, const Facts& facts, Position position);
    void rewrite(ir::Expr& expr, const Facts& facts, Position position);
    // `facts` plus what holds when `expr` is truthy (`when`) or falsy. Call it on the expression
    // as lowered, before `rewrite`.
    [[nodiscard]] Facts assume(const ir::Expr& expr, const Facts& facts, bool when) const;
    // The IR type of `expr`, or empty when the pass cannot tell (nothing is narrowed then).
    [[nodiscard]] std::string type_of(const ir::Expr& expr) const;

    LocalTypes locals;

private:
    // `expr` stands where an optional is wanted (a null test, `?.`, `??`): only the optionals
    // on the way to it are accessed.
    void rewrite_optional(ir::Expr& expr, const Facts& facts);
    void rewrite_logical(ir::ExprPtr& expr, const Facts& facts, Position position);
    // True when `expr` holds a nullable value in a boolean position.
    [[nodiscard]] bool tests_nullable(const ir::Expr& expr) const;
    [[nodiscard]] std::uint32_t mask_of(std::string_view id, const Facts& facts) const;
    [[nodiscard]] std::string path_type(std::string_view id) const;
    [[nodiscard]] std::string member_type(std::string_view record, std::string_view name) const;
    [[nodiscard]] std::vector<std::string> prefixes(const ir::Expr& expr) const;
    [[nodiscard]] Facts holds(const ir::Expr& expr, bool when) const;

    const ir::Component& component_;
    std::span<const ir::RecordType> records_;
};

} // namespace tessera::compiler::lowering::internal
