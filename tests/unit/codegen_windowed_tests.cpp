// SPDX-License-Identifier: MIT

// ADR-087 amendment 1, slice 4c: the generated shape of a windowed list (the `Feed` fixture,
// codegen_window_module.hpp). The behavior is driven in codegen_windowed_runtime_tests.cpp over the
// committed golden. `codegen_windowed_tests --write` rewrites
// tests/golden/codegen/windowed/*.g.hpp. A list the compiler did not mark windowed must generate
// none of the windowing members.

#include "codegen_window_module.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <string_view>

#ifndef TESSERA_CODEGEN_WINDOWED_GOLDEN_DIR
#error "TESSERA_CODEGEN_WINDOWED_GOLDEN_DIR must be defined by the build"
#endif

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    tessera::testing::TextBuilder out;
    out << in.rdbuf();
    return out.str();
}

std::map<std::string, std::string> generate_files(const ir::IrModule& module) {
    std::map<std::string, std::string> files;
    const auto result = codegen::generate(module, {}, std::nullopt);
    if (!result) {
        tessera::testing::err() << "  generate failed: " << result.error().front() << "\n";
        return files;
    }
    for (const codegen::GeneratedFile& file : *result) {
        files[file.path] = file.text;
    }
    return files;
}

void test_shape(const std::string& text) {
    check(contains(text, "bool sync_windowed_lists();"), "the sync hook is declared");
    check(contains(text, "update_ticket_.sync = [](void* context) {") &&
              contains(text, "->sync_windowed_lists();"),
          "the ticket's sync runs the windowed hook");
    check(contains(text, "list_3_geom_") && contains(text, "list_3_before_owned_") &&
              contains(text, "list_3_after_owned_"),
          "the list owns its geometry and two spacers");
    check(contains(text, "apply_window_spacer("), "spacers go through one helper");
    check(contains(text, "kWindowedListThreshold"), "an auto list has the small-list threshold");
    check(contains(text, "position += list_3_count_ + (list_3_before_ != nullptr ? 1 : 0) + "
                         "(list_3_after_ != nullptr ? 1 : 0);"),
          "the sibling position follows the rows and both spacers");
    check(contains(text, "list_3_parent_ = &parent;") &&
              contains(text, "list_3_insert_at_ = position;"),
          "the walk records where the list starts for the sync hook");
}

void test_modes() {
    const auto plain = generate_files(tessera::test::codegen_window::make_window_module(""));
    check(plain.size() == 1, "the plain list generates one base");
    if (plain.size() == 1) {
        const std::string& text = plain.begin()->second;
        check(!contains(text, "sync_windowed_lists") && !contains(text, "apply_window_spacer") &&
                  !contains(text, "windowing_probe.hpp"),
              "a list the compiler did not window generates no windowing code");
        check(contains(text, "position += list_3_count_;"), "its position accounting is unchanged");
    }
    const auto always = generate_files(tessera::test::codegen_window::make_window_module("on"));
    check(always.size() == 1 && !contains(always.begin()->second, "kWindowedListThreshold"),
          "windowing=on has no small-list threshold");
}

void test_golden(bool update, const std::string& name, const std::string& text) {
    const std::filesystem::path path =
        std::filesystem::path(TESSERA_CODEGEN_WINDOWED_GOLDEN_DIR) / name;
    if (update) {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
        return;
    }
    check(read_file(path) == text,
          name + " matches its golden; run `codegen_windowed_tests --write`");
}

} // namespace

int main(int argc, char** argv) {
    const bool update = argc > 1 && std::string_view(argv[1]) == "--write";
    const ir::IrModule module = tessera::test::codegen_window::make_window_module();
    check(ir::validate(module).empty(), "the fixture is a valid IR module");
    const auto files = generate_files(module);
    check(files.size() == 1, "the fixture generates one base");
    check(files == generate_files(module), "two runs are byte-identical");
    if (files.size() == 1) {
        if (!update) {
            test_shape(files.at("Feed.g.hpp"));
        }
        for (const auto& [name, text] : files) {
            test_golden(update, name, text);
        }
    }
    if (!update) {
        test_modes();
    }
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen windowed tests passed\n";
    return 0;
}
