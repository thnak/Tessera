// SPDX-License-Identifier: MIT

// ADR-132: the generated shape of multi-root components over the `multi_root_fixture.hpp` TSX
// lowered end to end, plus the instance forms V1 rejects. `codegen_multi_root_tests --write`
// rewrites tests/golden/codegen/multi_root/*.g.hpp, which codegen_multi_root_runtime_tests compiles
// against the developer classes in tests/unit/codegen_base/fixtures/multi_root.

#include "lowering_module_test_util.hpp"
#include "multi_root_fixture.hpp"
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

#ifndef TESSERA_CODEGEN_MULTI_ROOT_GOLDEN_DIR
#error "TESSERA_CODEGEN_MULTI_ROOT_GOLDEN_DIR must be defined by the build"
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

// The fixture with `host` in place of the Host file; nullopt when it does not lower or validate.
std::optional<ir::IrModule> lower_fixture(const char* host = multi_root_fixture::kHost) {
    Project project;
    project.add(parse_file("ui/Pair.tsx", multi_root_fixture::kPair));
    project.add(parse_file("ui/Lines.tsx", multi_root_fixture::kLines));
    project.add(parse_file("ui/Nest.tsx", multi_root_fixture::kNest));
    project.add(parse_file("ui/Box.tsx", multi_root_fixture::kBox));
    project.add(parse_file("ui/Host.tsx", host));
    auto result = project.lower("multi_root");
    check(result.has_value(), "the fixture lowers: " + first_message(result));
    if (!result) {
        return std::nullopt;
    }
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "multi-root-golden").has_value(), "identity assigns");
    check(ir::validate(module).empty(), "the fixture is a valid IR module");
    return module;
}

std::map<std::string, std::string> generate_files(const ir::IrModule& module) {
    std::map<std::string, std::string> files;
    const auto result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(),
          "the fixture generates: " + (result || result.error().empty() ? std::string()
                                                                        : result.error().front()));
    if (result) {
        for (const codegen::GeneratedFile& file : *result) {
            files[file.path] = file.text;
        }
    }
    return files;
}

void test_pair(const std::string& text) {
    check(contains(text, "tessera::ui::Node* const node_1 = &parent;"),
          "the Fragment root's roots are appended to build()'s parent");
    check(!contains(text, "parent.add_child(std::move(node_1))"), "no root node is attached");
    check(contains(text, "return 2u;"), "a fixed root count");
    check(!contains(text, "roots_index_"), "a fixed-count component records no start");
}

void test_lines(const std::string& text) {
    check(contains(text, "this->roots_index_ = parent.children().size();"),
          "a changing component records where its roots start");
    check(contains(text, "std::size_t position = this->roots_index_;"),
          "its walk starts at the recorded start");
    check(contains(text, "this->children_parent_1_ = node_1;"), "the walk's parent is the caller's");
    check(contains(text, "(this->branch_2_node_ != nullptr ? 1u : 0u) + 1u + "
                         "(this->branch_4_node_ != nullptr ? 1u : 0u) + (this->list_5_count_"),
          "root_count() sums the live roots");
}

void test_nest(const std::string& text) {
    check(contains(text, "this->child_3_.build(*node_1);"),
          "a nested multi-root instance appends to the same parent");
    check(contains(text, "this->child_3_.place_roots(parent, position);"),
          "place_roots() re-places the nested changing instance");
    check(contains(text, "this->child_3_.root_count() + 2u"),
          "the root count adds the nested live count and the fixed Pair");
}

void test_host(const std::string& text) {
    check(contains(text, "this->child_3_.build(*node_1);") &&
              contains(text, "\"comp::Lines\" instance, multi-root"),
          "a multi-root instance has no host node");
    check(contains(text, "this->child_3_.place_roots(parent, position);") &&
              contains(text, "position += this->child_3_.root_count();"),
          "the caller's walk re-places a changing instance and skips its live count");
    check(contains(text, "auto roots_7 = std::make_unique<tessera::ui::Node>();") &&
              contains(text, "slot_6.push_back(roots_7->remove_child(*roots_7->children().front()));"),
          "slot content gets the roots of a fixed-count instance in order");
}

void test_golden(bool update, const std::string& name, const std::string& text) {
    const std::filesystem::path path =
        std::filesystem::path(TESSERA_CODEGEN_MULTI_ROOT_GOLDEN_DIR) / name;
    if (update) {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
        return;
    }
    check(read_file(path) == text,
          name + " matches its golden; run `codegen_multi_root_tests --write`");
}

// A Host whose body is `body`, for the rejected forms.
std::string host_with(std::string_view body) {
    std::string text = R"(import { useState } from "tessera";
import { Box } from "./Box";
import { Lines } from "./Lines";
import { Pair } from "./Pair";
export function Host() {
  const [on, setOn] = useState<bool>(false);
  const [rows, setRows] = useState<string[]>(["r"]);
  return (
    <View>
      @BODY@
    </View>
  );
}
)";
    text.replace(text.find("@BODY@"), 6, body);
    return text;
}

void expect_rejected(std::string_view what, std::string_view body, std::string_view needle) {
    const std::string host = host_with(body);
    const std::optional<ir::IrModule> module = lower_fixture(host.c_str());
    if (!module) {
        return;
    }
    const auto result = codegen::generate(*module, {}, std::nullopt);
    check(!result.has_value(), std::string(what) + " is rejected");
    if (!result) {
        const std::string message = result.error().empty() ? std::string() : result.error().front();
        check(contains(message, "TESSERA_CODEGEN_UNSUPPORTED") && contains(message, needle),
              std::string(what) + " names the reason: " + message);
    }
}

void test_rejected() {
    expect_rejected("a conditional multi-root instance", "{on && <Pair a=\"x\" />}",
                    "is conditional");
    expect_rejected("a changing instance as slot content", "<Box><Lines first=\"x\" /></Box>",
                    "is not slot content");
    expect_rejected("a changing instance in a list row",
                    "{rows.map((row) => <View key={row}><Lines first={row} /></View>)}",
                    "inside a list template");
}

} // namespace

int main(int argc, char** argv) {
    const bool update = argc > 1 && std::string_view(argv[1]) == "--write";
    const std::optional<ir::IrModule> module = lower_fixture();
    if (module) {
        const auto files = generate_files(*module);
        check(files == generate_files(*module), "two runs are byte-identical");
        check(files.size() == 5, "five bases are generated");
        if (files.size() == 5 && !update) {
            test_pair(files.at("Pair.g.hpp"));
            test_lines(files.at("Lines.g.hpp"));
            test_nest(files.at("Nest.g.hpp"));
            test_host(files.at("Host.g.hpp"));
        }
        for (const auto& [name, text] : files) {
            test_golden(update, name, text);
        }
    }
    if (!update) {
        test_rejected();
    }
    return finish("codegen multi-root tests");
}
