// SPDX-License-Identifier: MIT

// The folder loader's package closure (project_load_packages.cpp): a component library larger than
// the project file limit loads, only the imported files are read, a package the project has not
// staged comes from the packages folder, the limit still holds for the project's own files, and a
// build tree inside the project is not part of it.

#include "project_load.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace fs = std::filesystem;

int failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "project_load_packages: " << message << "\n";
        ++failures;
    }
}

void write_file(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

bool loaded_source(const cli::LoadedProject& project, std::string_view path) {
    for (const auto& [name, text] : project.owned.sources) {
        if (name == path) {
            return true;
        }
    }
    return false;
}

bool loaded_sheet(const cli::LoadedProject& project, std::string_view path) {
    for (const auto& [name, text] : project.owned.stylesheets) {
        if (name == path) {
            return true;
        }
    }
    return false;
}

constexpr std::string_view kConfig = R"({"app":{"entry":"ui/App.tsx","namespace":"pkg.demo"},)"
                                     R"("packages":[{"name":"kit","root":"packages/kit"}]})";

// A library with more files than a project may hold; `Button` needs a sibling and a sheet.
void write_kit(const fs::path& kit) {
    write_file(kit / "Button.tsx", "import \"./button.css\";\nimport { Label } from \"./Label\";\n"
                                   "export function Button(): Node { return (<Label />); }\n");
    write_file(kit / "Label.tsx", "export function Label(): Node { return (<Text>ok</Text>); }\n");
    write_file(kit / "button.css", ".b { color: red; }\n");
    for (int i = 0; i < 520; ++i) {
        write_file(kit / ("Unused" + std::to_string(i) + ".tsx"), "export const x = 1;\n");
    }
}

void write_app(const fs::path& root) {
    write_file(root / "tessera.json", kConfig);
    write_file(root / "ui/App.tsx",
               "import { Button } from \"kit/Button\";\n"
               "export function App(): Node { return (<View><Button /></View>); }\n");
}

void check_closure(const cli::LoadedProject& project) {
    expect(loaded_source(project, "ui/App.tsx"), "the entry is loaded");
    expect(loaded_source(project, "packages/kit/Button.tsx"), "the imported component is loaded");
    expect(loaded_source(project, "packages/kit/Label.tsx"), "its relative import is followed");
    expect(loaded_sheet(project, "packages/kit/button.css"), "its stylesheet is loaded");
    expect(project.owned.sources.size() == 3, "nothing else of the library is read");
}

void test_staged_library(const fs::path& base) {
    const fs::path root = base / "staged";
    write_app(root);
    write_kit(root / "packages/kit");
    const auto project = cli::load_project_folder(root, {}, base / "none");
    expect(project.has_value(), "a project with a large staged library loads: " +
                                    (project ? std::string() : project.error().message));
    if (project) {
        check_closure(*project);
    }
}

void test_packages_dir(const fs::path& base) {
    const fs::path root = base / "unstaged";
    write_app(root);
    write_kit(base / "framework/kit");
    const auto project = cli::load_project_folder(root, {}, base / "framework");
    expect(project.has_value(), "an unstaged package loads from the packages folder");
    if (project) {
        check_closure(*project);
    }
}

void test_own_files_still_limited(const fs::path& base) {
    const fs::path root = base / "toobig";
    write_app(root);
    for (int i = 0; i < 520; ++i) {
        write_file(root / "ui" / ("Page" + std::to_string(i) + ".tsx"), "export const x = 1;\n");
    }
    const auto project = cli::load_project_folder(root, {}, base / "framework");
    expect(!project && project.error().code == "TESSERA_SEC_FILE_LIMIT",
           "the project's own files keep the limit");
}

// A CMake build tree inside the project is output: it is not walked, whatever it is named.
void test_build_tree_is_not_counted(const fs::path& base) {
    const fs::path root = base / "built";
    write_app(root);
    write_kit(root / "packages/kit");
    write_file(root / "out/CMakeCache.txt", "");
    for (int i = 0; i < 520; ++i) {
        write_file(root / "out" / ("object" + std::to_string(i) + ".o"), "");
    }
    const auto project = cli::load_project_folder(root, {}, base / "none");
    expect(project.has_value(), "a project with its build tree inside loads: " +
                                    (project ? std::string() : project.error().message));
}

} // namespace

int main() {
    const fs::path base = fs::temp_directory_path() / "tessera_project_load_packages";
    std::error_code ignored;
    fs::remove_all(base, ignored);
    test_staged_library(base);
    test_packages_dir(base);
    test_own_files_still_limited(base);
    test_build_tree_is_not_counted(base);
    fs::remove_all(base, ignored);
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
