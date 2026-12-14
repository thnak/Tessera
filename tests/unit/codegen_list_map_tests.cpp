// SPDX-License-Identifier: MIT

// The value forms of `.map`/`.reduce` (issue #1533): the generated loop shapes over
// `tessera::ui::map_list`/`map_list_indexed`/`reduce_list`, lowered end to end from
// `list_map_fixture.hpp`. `codegen_list_map_tests --write` rewrites
// tests/golden/codegen/list_map/*.g.hpp, which `codegen_list_map_runtime_tests` compiles
// against the developer classes in tests/unit/codegen_base/fixtures/list_map.

#include "list_map_fixture.hpp"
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

#ifndef TESSERA_CODEGEN_LIST_MAP_GOLDEN_DIR
#error "TESSERA_CODEGEN_LIST_MAP_GOLDEN_DIR must be defined by the build"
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
    project.add(parse_file("ui/Board.tsx", list_map_fixture::kBoard));
    project.add(parse_file("ui/Echo.tsx", list_map_fixture::kEcho));
    auto result = project.lower("list_map");
    check(result.has_value(), "the fixture lowers: " + first_message(result));
    if (!result) {
        return std::nullopt;
    }
    ir::IrModule module;
    module.name = result->name;
    module.types = result->types;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "list-map-golden").has_value(), "identity assigns");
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
    const std::string board = text("Board.g.hpp");
    check(
        contains(board, "tessera::ui::map_list(state_rows_, [&](const auto& r) { return r.id; })"),
        "a value map over records reads the item's member");
    check(contains(board, "tessera::ui::reduce_list(state_rows_, 0, [&](auto acc, const auto& r) "
                          "{ return (acc + r.id); })"),
          "a reduce folds with the accumulator by value");
    check(contains(board, "tessera::ui::map_list_indexed(state_rows_, [&](const auto& r, "
                          "std::int32_t i) { return (i + r.id); })"),
          "an indexed map binds the index as int32_t");
    check(contains(board, "tessera::ui::map_list(state_ids_, [&](const auto& id) { return id; })"),
          "a map over the derived ids state");
    const std::string echo = text("Echo.g.hpp");
    check(contains(echo,
                   "tessera::ui::filter_list(prop_rows_, [&](const auto& r) { return (r > 1); })"),
          "the chained filter keeps its emission");
    check(contains(echo, "tessera::ui::map_list("), "the chained map emits map_list");
    check(contains(echo, "tessera::ui::reduce_list("), "the chained reduce emits reduce_list");
}

} // namespace

int main(int argc, char** argv) {
    const bool write = argc > 1 && std::string_view(argv[1]) == "--write";
    const std::optional<ir::IrModule> module = lower_fixture();
    if (!module) {
        return finish("codegen list map tests");
    }
    const std::map<std::string, std::string> files = generate_files(*module);
    test_shape(files);
    const std::filesystem::path dir(TESSERA_CODEGEN_LIST_MAP_GOLDEN_DIR);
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
    return finish("codegen list map tests");
}
