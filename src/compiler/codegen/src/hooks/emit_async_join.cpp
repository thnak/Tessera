// SPDX-License-Identifier: MIT

#include "emit_async_join.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {

std::string awaited_local(std::string_view ir_type, const std::string& name,
                          const std::string& value) {
    if (ir_type == "int" || ir::is_floating_type(ir_type)) {
        const std::optional<std::string> cpp = cpp_type(ir_type);
        if (cpp) {
            return "const " + *cpp + " " + name + " = static_cast<" + *cpp + ">(" + value + ");";
        }
    }
    return "const auto " + name + " = " + value + ";";
}

bool emit_join_step(CppWriter& writer, const ir::Action& join, int index,
                    const JoinCallText& call_text, std::vector<ir::Param>& scope,
                    std::string& error) {
    const std::string tag = std::to_string(index);
    const std::string joined = "tessera_join_" + tag;
    const bool race = join.method == "race";
    const bool settled = join.method == "allSettled";
    std::string context = "tessera_context";
    if (race) {
        // The losers share a token the winner cancels; the run's own token is untouched.
        writer.line("tessera::appfw::JoinScope tessera_join_scope_" + tag + "(tessera_context);");
        context = "tessera_join_scope_" + tag + ".context()";
    }
    std::string children;
    for (const ir::Action& child : join.then_actions) {
        std::string call;
        if (!call_text(child, context, call)) {
            return false;
        }
        if (settled) {
            call = "tessera::appfw::settle(tessera_context, " + call + ")";
        }
        children += (children.empty() ? "" : ", ") + call;
    }
    if (race) {
        writer.line("const auto " + joined +
                    " = co_await tessera::runtime::when_any_value(tessera_context, " + children +
                    ");");
        writer.line("tessera_join_scope_" + tag + ".cancel();");
        if (join.result.empty()) {
            writer.line("(void)" + joined + ";");
        } else {
            writer.line(awaited_local(join.result_type, join.result, joined));
            writer.line("(void)" + join.result + ";");
            scope.push_back(ir::Param{join.result, join.result_type});
        }
        return true;
    }
    writer.line("[[maybe_unused]] auto " + joined +
                " = co_await tessera::appfw::join_all(tessera_context, " + children + ");");
    for (std::size_t i = 0; i < join.then_actions.size(); ++i) {
        const ir::Action& child = join.then_actions[i];
        if (child.result.empty()) {
            continue;
        }
        const std::string member = "std::move(std::get<" + std::to_string(i) + ">(" + joined + "))";
        writer.line(settled ? "const auto " + child.result + " = " + member + ";"
                            : awaited_local(child.result_type, child.result, member));
        writer.line("(void)" + child.result + ";");
        scope.push_back(ir::Param{child.result, settled ? "settled<" + child.result_type + ">"
                                                        : child.result_type});
    }
    (void)error;
    return true;
}

} // namespace tessera::compiler::codegen::internal
