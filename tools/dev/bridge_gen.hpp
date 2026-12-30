// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/services/manifest_types.hpp"

#include <string>
#include <vector>

// The text of `<app>_dev_bridge.cpp`: one registration per service of `ui/services.json` and per
// store of the program, converting between the interpreter's values and the C++ types by field
// name. C++ types are deduced by the compiler, so the text names only the services.
namespace tessera::dev {

struct BridgeSource {
    std::string text;
    std::vector<std::string> skipped; // members whose types have no conversion, and why
};

[[nodiscard]] BridgeSource generate_bridge(const compiler::ir::IrModule& module,
                                           const compiler::services::ServicesManifest& manifest);

} // namespace tessera::dev
