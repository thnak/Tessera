// SPDX-License-Identifier: MIT

// List indexing (issue #1610, ADR-134): the generated shape of `list[i]` reads, record list prop
// arguments and an indexed slot's entry count, over `list_index_fixture.hpp` lowered end to end.
// `codegen_list_index_tests --write` rewrites tests/golden/codegen/list_index/*.g.hpp, which
// codegen_list_index_runtime_tests compiles against the developer classes in
// tests/unit/codegen_base/fixtures/list_index.

#include "list_index_fixture.hpp"
#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

#ifndef TESSERA_CODEGEN_LIST_INDEX_GOLDEN_DIR
#error "TESSERA_CODEGEN_LIST_INDEX_GOLDEN_DIR must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::optional<ir::IrModule> lower_fixture() {
    Project project;
    project.add(parse_file("ui/Rows.tsx", list_index_fixture::kRows));
    project.add(parse_file("ui/Picker.tsx", list_index_fixture::kPicker));
    project.add(parse_file("ui/Board.tsx", list_index_fixture::kBoard));
    auto result = project.lower("list_index");
    check(result.has_value(), "the fixture lowers: " + first_message(result));
    if (!result) {
        return std::nullopt;
    }
    ir::IrModule module;
    module.name = result->name;
    module.types = result->types;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "list-index-golden").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the fixture is a valid IR module: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    return module;
}

std::map<std::string, std::string> generate_files(const ir::IrModule& module) {
    std::map<std::string, std::string> files;
    const auto result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "the fixture generates: " +
                                  (result.has_value() ? std::string() : result.error().front()));
    if (result) {
        for (const codegen::GeneratedFile& file : *result) {
            files[file.path] = file.text;
        }
    }
    return files;
}

void test_shape(const std::map<std::string, std::string>& files) {
    const auto text = [&](const std::string& name) {
        const auto found = files.find(name);
        return found == files.end() ? std::string() : found->second;
    };
    const std::string rows = text("Rows.g.hpp");
    check(contains(rows, "tessera::ui::list_at(prop_rows_, prop_at_).label"),
          "a zero-fallback member read is list_at plus the path, with no copy");
    check(contains(rows, "tessera::ui::list_member_or(prop_rows_, prop_at_"),
          "a written fallback with a path is list_member_or");
    const std::string board = text("Board.g.hpp");
    check(contains(board, "tessera::ui::list_at(state_names_, state_at_)"),
          "a string list read is list_at");
    check(contains(board, "tessera::ui::list_at_or(state_names_, (state_at_ + 1), \"end\")"),
          "`?? d` is list_at_or");
    check(contains(board, "if (!(this->child_4_.prop_rows_ == state_rows_)) {"),
          "a held record list prop is compared in place before it is copied");
    check(contains(board, "tessera::ui::filter_list(state_rows_, [&](const auto& r) { return "
                          "(r.hint != \"\"); })"),
          "a filter over records reads the item's member");
    const std::string picker = text("Picker.g.hpp");
    check(
        contains(picker, "std::int32_t slot_panels_entries_ = 0;") &&
            contains(picker,
                     "this->slot_panels_entries_ = static_cast<std::int32_t>(slot_panels.size());"),
        "an indexed slot records its entry count at build");
}

} // namespace

int main(int argc, char** argv) {
    const bool write = argc > 1 && std::string_view(argv[1]) == "--write";
    const std::optional<ir::IrModule> module = lower_fixture();
    if (!module) {
        return finish("codegen list index tests");
    }
    const std::map<std::string, std::string> files = generate_files(*module);
    test_shape(files);
    const std::filesystem::path dir(TESSERA_CODEGEN_LIST_INDEX_GOLDEN_DIR);
    for (const auto& [path, text] : files) {
        if (path.find(".g.hpp") == std::string::npos && path.find("types") == std::string::npos) {
            continue;
        }
        const std::filesystem::path golden = dir / path;
        if (write) {
            std::filesystem::create_directories(dir);
            std::ofstream(golden, std::ios::binary) << text;
            continue;
        }
        check(read_file(golden) == text, path + " matches its golden (run with --write)");
    }
    return finish("codegen list index tests");
}
