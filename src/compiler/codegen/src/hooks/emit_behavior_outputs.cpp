// SPDX-License-Identifier: MIT

#include "emit_behavior_outputs.hpp"

namespace tessera::compiler::codegen::internal {

void emit_output_hash(CppWriter& writer, const std::vector<std::string>& reads,
                      const std::string& variable) {
    if (reads.empty()) {
        return;
    }
    writer.line("std::uint64_t " + variable + " = tessera::ui::kEffectHashSeed;");
    for (const std::string& read : reads) {
        writer.line(variable + " = tessera::ui::effect_hash(" + variable + ", " + read + ");");
    }
}

void emit_output_change_check(CppWriter& writer, const std::vector<std::string>& reads) {
    if (reads.empty()) {
        return;
    }
    emit_output_hash(writer, reads, "outputs_after");
    writer.line("if (outputs_after != outputs_before) {");
    writer.line("    this->mark_all_dirty();");
    writer.line("    this->schedule_update();");
    writer.line("}");
}

} // namespace tessera::compiler::codegen::internal
