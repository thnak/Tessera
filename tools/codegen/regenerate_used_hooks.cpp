// SPDX-License-Identifier: MIT

#include "project_identity.hpp"
#include "regenerate_used_hooks.hpp"

#include <fstream>
#include <string>

namespace tessera::compiler::codegen::cli::internal {

void write_used_hooks(const std::string& path, Outcome& outcome) {
    std::string text;
    for (const std::string& hook : outcome.used_hooks) {
        text += hook;
        text += '\n';
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
    if (!out) {
        report(outcome, true, "tessera_codegen: cannot write `" + path + "`");
        outcome.exit_code = 2;
    }
}

} // namespace tessera::compiler::codegen::cli::internal
