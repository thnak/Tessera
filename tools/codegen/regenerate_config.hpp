// SPDX-License-Identifier: MIT
//
// The project's `config` section (docs/specs/config-v1.md section 5, issue #1898): validation of
// the declared keys and the `<module>_config.hpp` header that hands them to `appfw::Config`.

#pragma once

#include "project_identity.hpp"
#include "tessera/compiler/codegen/codegen.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {

// Reads the optional `config` object into `identity`. False with `why` for a malformed one.
[[nodiscard]] bool read_config_section(const tessera::harness::JsonValue& config,
                                       ProjectIdentity& identity, std::string& why);

// Reads the optional `net` object (`allowCleartext`, `overrides`) into `identity`.
[[nodiscard]] bool read_net_section(const tessera::harness::JsonValue& config,
                                    ProjectIdentity& identity, std::string& why);

// Appends `<module>_config.hpp` when the project has a `config` object, and
// `<module>_net.hpp` when it has a `net` object; else nothing.
void add_config_file(std::string_view module_name, const ProjectIdentity& identity,
                     std::vector<tessera::compiler::codegen::GeneratedFile>& files);

} // namespace tessera::compiler::codegen::cli::internal
