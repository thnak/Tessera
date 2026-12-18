// SPDX-License-Identifier: MIT

#pragma once

#include "genui_compile.hpp"
#include "genui_gaps.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Test and benchmark inputs of the spike: the three measured sources, the generated minimal usage
// of every tessera-ui component, and the file helpers both executables share. Host-side code only.
namespace tessera::genui_spike {

[[nodiscard]] std::optional<std::string> read_text_file(const std::string& path);

// A fixture under tools/poc/genui_spike/fixtures (`card`, `form`, `dashboard`, `model_written`,
// `server_widget`); empty when missing.
[[nodiscard]] std::string fixture(std::string_view name);

// The tessera-ui package of this checkout, loaded once per process.
[[nodiscard]] const PackageSources& repository_package();

// One component of the package and what a minimal use of it needs.
struct ComponentCase {
    std::string name;
    std::string source; // a complete TSX source that renders one `<Name ... />`
    std::vector<std::string>
        skipped; // required props of a type the generator cannot write a value for
};

// Writes the minimal usage of `name` from its props type: every required prop with a literal of its
// type, callbacks as setters of one state cell, children as a `<Text>`. Null when the file declares
// no `export type <Name>Props`.
[[nodiscard]] std::optional<ComponentCase> component_case(const PackageSources& package,
                                                          std::string_view name);

// The component names of the package: every `packages/tessera-ui/<Name>.tsx` at the top level.
[[nodiscard]] std::vector<std::string> component_names(const PackageSources& package);

// The outcome of one gap (genui_gaps.hpp): the stage that stopped it with the front end or
// evaluator code, `ok`, or `ok:ran` when the click ran its handler (`click:unrun` when it could
// not).
[[nodiscard]] std::string gap_outcome(const Gap& gap);

} // namespace tessera::genui_spike
