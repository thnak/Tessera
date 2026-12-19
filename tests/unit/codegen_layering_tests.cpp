// SPDX-License-Identifier: MIT

// Layering rule of AGENTS.md non-negotiable 4 and docs/design/codegen.md: codegen reads the IR
// only. Its sources include their own headers (a bare name in the same folder, or `<area>/x.hpp`
// of src/compiler/codegen/src), `tessera/compiler/ir/` headers or the standard library, and the
// area libraries link tessera_ir and nothing else outside codegen. The IR never includes codegen.
// The order of the areas is the `codegen-layering` gate (scripts/check_codegen_layering.py).

#include "tessera/testing/err_stream.hpp"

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

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.rfind(prefix, 0) == 0;
}

std::vector<std::string> quoted_includes(const fs::path& file) {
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

// "<area>/x.hpp" where <area> is a folder of src/compiler/codegen/src.
bool is_area_include(const fs::path& area_root, const std::string& include) {
    const auto slash = include.find('/');
    return slash != std::string::npos && include.find('/', slash + 1) == std::string::npos &&
           fs::is_directory(area_root / include.substr(0, slash));
}

std::string read_file(const fs::path& path) {
    std::ifstream in(path);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return text;
}

} // namespace

int main() {
    const fs::path root = TESSERA_COMPILER_SOURCE_DIR;
    const fs::path codegen = root / "codegen";
    check(fs::exists(codegen), "the codegen source directory exists");

    int files = 0;
    bool saw_ir = false;
    for (const auto& entry : fs::recursive_directory_iterator(codegen)) {
        const auto extension = entry.path().extension();
        if (!entry.is_regular_file() ||
            (extension != ".hpp" && extension != ".cpp" && extension != ".h")) {
            continue;
        }
        ++files;
        for (const std::string& include : quoted_includes(entry.path())) {
            const bool own = starts_with(include, "tessera/compiler/codegen/");
            const bool ir = starts_with(include, "tessera/compiler/ir/");
            // `tessera/compiler/spelling.hpp` is the dependency-free header codegen shares with the
            // manifest reader and the IR validator so a project-derived string is judged and
            // emitted by one implementation (docs/design/security.md section 2); it is allowed.
            const bool shared_spelling = include == "tessera/compiler/spelling.hpp";
            // The build-time image decode table is shared with the analyzer (#1359).
            const bool shared_image_caps = include == "tessera/compiler/image_capabilities.hpp";
            // The standard-library-only gradient descriptor shared with the `<svg>` rewrite.
            const bool shared_gradient = include == "tessera/compiler/svg_gradient.hpp";
            const bool area = is_area_include(codegen / "src", include);
            check(own || ir || shared_spelling || shared_image_caps || shared_gradient || area ||
                      include.find('/') == std::string::npos,
                  "codegen includes only the IR or its own headers: " + include + " in " +
                      entry.path().string());
            saw_ir = saw_ir || ir;
        }
    }
    check(files > 0, "the codegen scan finds source files");
    check(saw_ir, "codegen reads the IR");

    const std::string cmake = read_file(codegen / "src" / "core" / "CMakeLists.txt");
    check(cmake.find("target_link_libraries(tessera_codegen_core PUBLIC tessera_ir)") !=
              std::string::npos,
          "the core area links exactly tessera_ir");

    for (const auto& entry : fs::recursive_directory_iterator(root / "ir")) {
        const auto extension = entry.path().extension();
        if (!entry.is_regular_file() ||
            (extension != ".hpp" && extension != ".cpp" && extension != ".h")) {
            continue;
        }
        for (const std::string& include : quoted_includes(entry.path())) {
            check(!starts_with(include, "tessera/compiler/codegen/"),
                  "the IR never includes codegen: " + include);
        }
    }

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen layering tests passed\n";
    return 0;
}
