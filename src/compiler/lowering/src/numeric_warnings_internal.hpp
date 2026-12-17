// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/lowering/numeric_warnings.hpp"

#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {

// The walk of numeric_warnings(): one component at a time, with the declared types of its props,
// state and the locals in scope (handler parameters, loop item and index, `for...of` item).
class NumericWalker {
public:
    explicit NumericWalker(const LoweredModule& module)
        : module_(module) {}

    void walk_component(const ir::Component& component);
    [[nodiscard]] std::vector<LoweringWarning> take() {
        return std::move(warnings_);
    }

private:
    void walk_actions(const std::vector<ir::Action>& actions, const ir::SourceSpan& at);
    void walk_node(const ir::Node& node);
    void visit(const ir::Expr& expr, const ir::SourceSpan& at);
    void check_binary(const ir::Expr& expr, const ir::SourceSpan& at);
    void check_store(const ir::Expr& value, std::string_view target_type, std::string_view what,
                     const ir::SourceSpan& at);
    void warn(const char* code, std::string message, std::string suggestion,
              const ir::SourceSpan& at);

    [[nodiscard]] std::string declared_type(std::string_view id) const;
    [[nodiscard]] std::string member_type(std::string type, std::string_view path) const;
    [[nodiscard]] std::string type_of(const ir::Expr& expr, bool lenient = false) const;

    const LoweredModule& module_;
    const ir::Component* component_ = nullptr;
    std::vector<std::pair<std::string, std::string>> locals_;
    std::vector<LoweringWarning> warnings_;
    std::set<std::string> seen_;
};

} // namespace tessera::compiler::lowering::internal
