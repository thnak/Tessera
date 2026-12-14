// SPDX-License-Identifier: MIT

// ADR-131: the generated shape of named and indexed slots and of slot forwarding, over the
// `slots_fixture.hpp` TSX lowered end to end. `codegen_slots_tests --write` rewrites
// tests/golden/codegen/slots/*.g.hpp, which codegen_slots_runtime_tests compiles against the
// developer classes in tests/unit/codegen_base/fixtures/slots. A component with only `children`
// keeps its old signature, so the other goldens stay byte-identical.

#include "lowering_module_test_util.hpp"
#include "slots_fixture.hpp"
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

#ifndef TESSERA_CODEGEN_SLOTS_GOLDEN_DIR
#error "TESSERA_CODEGEN_SLOTS_GOLDEN_DIR must be defined by the build"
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
    project.add(parse_file("ui/Shell.tsx", slots_fixture::kShell));
    project.add(parse_file("ui/Switcher.tsx", slots_fixture::kSwitcher));
    project.add(parse_file("ui/Wrap.tsx", slots_fixture::kWrap));
    project.add(parse_file("ui/Page.tsx", slots_fixture::kPage));
    auto result = project.lower("slots");
    check(result.has_value(), "the fixture lowers: " + first_message(result));
    if (!result) {
        return std::nullopt;
    }
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "slots-golden").has_value(), "identity assigns");
    check(ir::validate(module).empty(), "the fixture is a valid IR module");
    return module;
}

std::map<std::string, std::string> generate_files(const ir::IrModule& module) {
    std::map<std::string, std::string> files;
    const auto result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "the fixture generates");
    if (result) {
        for (const codegen::GeneratedFile& file : *result) {
            files[file.path] = file.text;
        }
    }
    return files;
}

void test_shell(const std::string& text) {
    check(contains(text, "void build(tessera::ui::Node& parent, std::vector<std::unique_ptr<"
                         "tessera::ui::Node>> slot, std::vector<std::unique_ptr<tessera::ui::"
                         "Node>> slot_header, std::vector<std::unique_ptr<tessera::ui::Node>> "
                         "slot_footer);"),
          "one build() vector per slot, children first, then declaration order");
    check(contains(text, "build(parent, {}, {}, {});"),
          "the one-argument build passes empty slots");
    check(contains(text, "bool prop_header_") || contains(text, "bool header"),
          "a named slot's field is its presence");
    check(contains(text, "this->slot_header_parent_ = ") &&
              contains(text, "for (auto& slot_node : slot_header)"),
          "the header Slot records its position and attaches the caller's nodes");
    check(contains(text, "tessera::ui::Node* slot_footer_parent() const {"),
          "a slot a caller fills conditionally exposes its position");
    check(contains(text, "tessera::ui::Node* slot_parent() const {"),
          "children exposes its position because a forwarder's caller needs it");
}

void test_switcher(const std::string& text) {
    check(contains(text, "this->slot_panels_owned_ = std::move(slot_panels);"),
          "the indexed slot owns the caller's entries");
    check(contains(text, "int slot_panels_shown_ = -1;"),
          "no entry is shown before the first walk");
    check(contains(text, "detach_child(parent, this->slot_panels_owned_[at], ") &&
              contains(text, "attach_child_at(parent, position, this->slot_panels_owned_[at], "),
          "a changed index detaches one entry and attaches the other in place");
    check(!contains(text, "slot_panels_parent"), "an indexed slot needs no caller position");
}

void test_wrap(const std::string& text) {
    check(contains(text, "for (auto& slot_node : slot_title)") &&
              contains(text, "slot_1_header.push_back(std::move(slot_node));"),
          "the own title slot is forwarded into Shell's header");
    check(contains(text, "for (auto& slot_node : slot)") &&
              contains(text, "slot_1.push_back(std::move(slot_node));"),
          "children are forwarded into Shell's children");
    check(contains(text, "return this->child_1_.slot_parent();") &&
              contains(text, "return this->child_1_.slot_index() + 1;") &&
              contains(text, "this->child_1_.set_slot_count(count + 1);"),
          "a direct forward delegates its position to the inner slot past the static node");
}

void test_page(const std::string& text) {
    check(contains(text, "slot_2_header") && contains(text, "slot_2_footer"),
          "the caller builds one vector per named slot");
    check(contains(text, "this->child_2_.slot_header_parent(); slot_parent != nullptr)") &&
              contains(text, "this->child_2_.set_slot_header_count(position - slot_start);"),
          "conditional named content is walked inside the callee's slot");
    check(contains(text, "this->child_2_.set_slot_footer_count(position - slot_start);"),
          "the ternary footer is walked in its own block");
    check(contains(text, "std::move(slot_7_panels)"), "the entries are handed to build()");
}

// Issue #1162: a bare conditional (&& or ternary) and a bare component instance branch directly
// in `children` slot content, lowered from TSX end to end. The hand-built-IR fixtures pin the
// same emission (#1171/#1179); this pins the front-end path: lowering keeps the condition on the
// slot child, codegen stores it in a branch slot (never the slot vector), and the walk starts at
// the callee's Slot index.
void test_bare_conditional_slot_content() {
    Project project;
    project.add(parse_file("ui/Frame.tsx", "import { Children, useState } from \"tessera\";\n"
                                           "export type FrameProps = { children: Children };\n"
                                           "export function Frame({ children }: FrameProps) {\n"
                                           "  return <View><Text>frame</Text>{children}</View>;\n"
                                           "}\n"));
    project.add(parse_file("ui/Child.tsx", "export function Child() {\n"
                                           "  return <Text>child</Text>;\n"
                                           "}\n"));
    project.add(parse_file("ui/App.tsx",
                           "import { useState } from \"tessera\";\n"
                           "import { Frame } from \"./Frame\";\n"
                           "import { Child } from \"./Child\";\n"
                           "export function App() {\n"
                           "  const [open, setOpen] = useState(false);\n"
                           "  const [names, setNames] = useState<string[]>([\"a\"]);\n"
                           "  return (\n"
                           "    <View>\n"
                           "      <Frame>{open && <Text>shown</Text>}</Frame>\n"
                           "      <Frame>{open ? <Text>yes</Text> : <Text>no</Text>}</Frame>\n"
                           "      <Frame>{open && <Child />}</Frame>\n"
                           "      <Frame>{names.map((n) => <Text key={n}>{n}</Text>)}</Frame>\n"
                           "    </View>\n"
                           "  );\n"
                           "}\n"));
    auto lowered = project.lower("bare_slot");
    check(lowered.has_value(), "bare conditional slot content lowers: " + first_message(lowered));
    if (!lowered) {
        return;
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    check(ids::assign_identity(module, "bare-slot-test").has_value(), "identity assigns");
    check(ir::validate(module).empty(), "the bare-slot module validates");
    const auto generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(), "bare conditional slot content generates: " +
                                     (generated ? std::string() : generated.error().front()));
    if (!generated) {
        return;
    }
    std::string app;
    std::string frame;
    for (const auto& file : *generated) {
        if (file.path == "App.g.hpp") {
            app = file.text;
        }
        if (file.path == "Frame.g.hpp") {
            frame = file.text;
        }
    }
    check(!app.empty() && !frame.empty(), "App and Frame bases are emitted");
    check(contains(frame, "slot_parent() const"),
          "the callee exposes its Slot parent because a caller fills it conditionally");
    check(contains(app, "branch_") && contains(app, "_owned_ = std::move(node_"),
          "a conditional slot child is stored in its branch slot, not the slot vector");
    check(!contains(app, ".push_back(std::move(node_3));") ||
              !contains(app, "slot_2.push_back(std::move(node_3));"),
          "the && text branch is not handed to build() as slot content");
    check(contains(app, "slot_index()"), "the walk starts at the callee's Slot index");
    check(contains(app, "apply_list_"), "a bare list in slot content attaches via its apply_list");
}

void test_golden(bool update, const std::string& name, const std::string& text) {
    const std::filesystem::path path =
        std::filesystem::path(TESSERA_CODEGEN_SLOTS_GOLDEN_DIR) / name;
    if (update) {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
        return;
    }
    check(read_file(path) == text, name + " matches its golden; run `codegen_slots_tests --write`");
}

} // namespace

int main(int argc, char** argv) {
    const bool update = argc > 1 && std::string_view(argv[1]) == "--write";
    const std::optional<ir::IrModule> module = lower_fixture();
    if (module) {
        const auto files = generate_files(*module);
        check(files == generate_files(*module), "two runs are byte-identical");
        check(files.size() == 4, "four bases are generated");
        if (files.size() == 4 && !update) {
            test_shell(files.at("Shell.g.hpp"));
            test_switcher(files.at("Switcher.g.hpp"));
            test_wrap(files.at("Wrap.g.hpp"));
            test_page(files.at("Page.g.hpp"));
        }
        test_bare_conditional_slot_content();
        for (const auto& [name, text] : files) {
            test_golden(update, name, text);
        }
    }
    return finish("codegen slots tests");
}
