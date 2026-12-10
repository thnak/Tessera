// SPDX-License-Identifier: MIT

// Layering rule of docs/design/jsx-ir-lowering.md section 6: lowering is the only layer that
// includes the JSX AST, the analysis result, the shared schema table and the IR; the IR includes
// neither the front end nor the analysis, and the lowering core links exactly those four libraries
// (section 6, "tessera_lowering links front end, rules and tessera_ir"; slice 12 adds the leaf
// schema library, which every compiler layer may link). Issue #463 adds `tessera_css_module`, whose
// scan is scene-free (it links only `tessera_css_tokenizer`), so the layering rule holds. The
// public `tessera_lowering` combines the core with the build-generated library component registry
// (issue #70).

#include "lowering_test_util.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_COMPILER_SOURCE_DIR
#error "TESSERA_COMPILER_SOURCE_DIR must be defined by the build"
#endif

namespace {

namespace fs = std::filesystem;
using namespace lowering_test;

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.rfind(prefix, 0) == 0;
}

// Project includes are written with quotes; angle brackets are the standard library.
std::vector<std::string> project_includes(const fs::path& file) {
    std::vector<std::string> found;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        const auto hash = line.find_first_not_of(" \t");
        if (hash == std::string::npos || line.compare(hash, 8, "#include") != 0) {
            continue;
        }
        const auto open = line.find('"');
        const auto close = line.find('"', open + 1);
        if (open != std::string::npos && close != std::string::npos) {
            found.push_back(line.substr(open + 1, close - open - 1));
        }
    }
    return found;
}

bool has_source(const fs::path& directory) {
    for (const auto& entry : fs::recursive_directory_iterator(directory)) {
        const auto extension = entry.path().extension();
        if (entry.is_regular_file() &&
            (extension == ".hpp" || extension == ".cpp" || extension == ".h")) {
            return true;
        }
    }
    return false;
}

} // namespace

int main() {
    const fs::path root = TESSERA_COMPILER_SOURCE_DIR;
    const fs::path lowering = root / "lowering";
    check(fs::exists(lowering), "the lowering directory exists");
    check(has_source(lowering), "the lowering scan finds source files");

    int files = 0;
    bool saw_jsx = false;
    bool saw_rules = false;
    bool saw_schema = false;
    bool saw_ir = false;
    for (const auto& entry : fs::recursive_directory_iterator(lowering)) {
        const auto extension = entry.path().extension();
        if (!entry.is_regular_file() ||
            (extension != ".hpp" && extension != ".cpp" && extension != ".h")) {
            continue;
        }
        ++files;
        for (const std::string& include : project_includes(entry.path())) {
            const bool own = starts_with(include, "tessera/compiler/lowering/");
            const bool jsx = starts_with(include, "tessera/compiler/jsx/");
            // Section 6 of the design notes: lowering links the analysis pass too.
            const bool rules = starts_with(include, "tessera/compiler/rules/");
            // Slice 12: the shared intrinsic/style table is a leaf every compiler layer may use.
            const bool schema = starts_with(include, "tessera/schema/");
            const bool ir = starts_with(include, "tessera/compiler/ir/");
            // Issue #463: the CSS module scan is scene-free, so lowering may read its class map.
            const bool css_module = starts_with(include, "tessera/compiler/css_module/");
            // ADR-126: the Stage element catalog is a leaf table (`tessera_stage_catalog`) the TSX
            // front end validates element and prop names against.
            const bool stage_catalog = starts_with(include, "tessera/stage/");
            check(
                own || jsx || rules || schema || ir || css_module || stage_catalog ||
                    include.find('/') == std::string::npos,
                "lowering includes only the AST, the analysis, the schema, the IR, the CSS module "
                "scan, the Stage catalog or its own headers: " +
                    include);
            saw_jsx = saw_jsx || jsx;
            saw_rules = saw_rules || rules;
            saw_schema = saw_schema || schema;
            saw_ir = saw_ir || ir;
        }
    }
    check(files > 0, "the scan found lowering source files");
    check(saw_jsx, "lowering reads the JSX AST");
    check(saw_rules, "lowering reads the analysis result");
    check(saw_schema, "lowering reads the shared schema table");
    check(saw_ir, "lowering builds the IR");

    const std::string cmake = read_file((lowering / "CMakeLists.txt").string());
    check(cmake.find("target_link_libraries(tessera_lowering_core PUBLIC") != std::string::npos &&
              cmake.find("tessera_react_rules") != std::string::npos &&
              cmake.find("tessera_stage_catalog)") != std::string::npos,
          "tessera_lowering_core links the front end, the IR, the analysis, the schema and the CSS "
          "module scan");
    check(cmake.find("target_link_libraries(tessera_lowering INTERFACE") != std::string::npos &&
              cmake.find("tessera_lowering_core") != std::string::npos &&
              cmake.find("tessera_library_components") != std::string::npos,
          "tessera_lowering combines the core pipeline and the generated library component "
          "registry");

    // The other direction: nothing under src/compiler/ir includes the front end or the analysis.
    for (const auto& entry : fs::recursive_directory_iterator(root / "ir")) {
        const auto extension = entry.path().extension();
        if (!entry.is_regular_file() ||
            (extension != ".hpp" && extension != ".cpp" && extension != ".h")) {
            continue;
        }
        for (const std::string& include : project_includes(entry.path())) {
            check(!starts_with(include, "tessera/compiler/jsx/"),
                  "the IR never includes the front end: " + include);
            check(!starts_with(include, "tessera/compiler/rules/"),
                  "the IR never includes the analysis: " + include);
        }
    }

    return finish("lowering layering tests");
}
