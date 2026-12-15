// SPDX-License-Identifier: MIT

// ADR-139 presence codegen tests: generated state-machine shape, the `Presence.g.hpp` golden and
// byte-identical determinism. The fixture is hand-built IR so the test stays independent of the
// TSX front end.

#include "codegen_presence_module.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#ifndef TESSERA_CODEGEN_GOLDEN_DIR
#error "TESSERA_CODEGEN_GOLDEN_DIR must be defined by the build"
#endif

namespace {

namespace ir = tessera::compiler::ir;
namespace codegen = tessera::compiler::codegen;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void check_eq(const std::string& actual, const std::string& expected, std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected: " << expected
                                << "\n  actual:   " << actual << "\n";
        ++failures;
    }
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    tessera::testing::TextBuilder text;
    text << in.rdbuf();
    return text.str();
}

void write_file(const std::string& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

codegen::CodegenResult generate_base(const ir::IrModule& module) {
    return codegen::generate(module, {}, std::nullopt);
}

void test_fixture_is_valid() {
    const ir::IrModule module = tessera::test::codegen_presence::make_presence_module();
    check(ir::validate(module).empty(), "the presence codegen fixture is a valid IR module");
}

void test_generated_shape() {
    const ir::IrModule module = tessera::test::codegen_presence::make_presence_module();
    const auto result = generate_base(module);
    check(result.has_value(), "the presence fixture generates");
    if (!result) {
        return;
    }
    check(result->size() == 1, "the presence fixture emits one generated base");
    if (result->size() != 1) {
        return;
    }
    const std::string& header = (*result)[0].text;
    check_eq((*result)[0].path, "Presence.g.hpp", "deterministic generated-base path");
    check(header.find("#include \"tessera/ui/presence.hpp\"") != std::string::npos,
          "the generated base includes the presence vocabulary");
    check(header.find("tessera::ui::PresenceSlot branch_3_presence_;") != std::string::npos,
          "a component conditional branch owns a presence slot");
    check(header.find("bool tick_presence(double dt, bool style_synced);") != std::string::npos,
          "tick_presence is declared");
    check(header.find("tessera::ui::PresenceSlot presence;") != std::string::npos,
          "a presence list item records its live phase");
    check(header.find("struct Exiting_9 {") != std::string::npos,
          "a presence list gets an exiting row table");
    check(header.find("std::vector<Presence_detail::Exiting_9> list_9_exiting_{};") !=
              std::string::npos,
          "the component owns its presence list's exiting rows");
    check(header.find("std::uint64_t presence_exit_seq_ = 0;") != std::string::npos,
          "the component owns its presence exit sequence");
    check(header.find("bool tick_item_presence_9(Presence_detail::Item_9& tessera_out, double dt, "
                      "bool style_synced);") != std::string::npos,
          "a per-item presence state machine is declared");
    check(header.find("tessera::ui::PresenceLayout::Pop") != std::string::npos,
          "layout=pop reaches the generated state machine");
    check(header.find("presence_begin_exit(*branch_5_node_, tessera::ui::PresenceLayout::Pop)") !=
              std::string::npos,
          "the pop branch leaves layout flow at its exit commit");
    check(header.find("presence_enter(*branch_7_node_, tessera_presence_wait_hidden)") !=
              std::string::npos,
          "the wait-mode branch hides its new child while a sibling exits");
    check(header.find("TESSERA_PRESENCE_TIMEOUT") != std::string::npos,
          "the exit timeout diagnostic is emitted");
    check(header.find("presence_animating") != std::string::npos,
          "exit completion asks the host animation runtime");
}

void test_golden(bool update) {
    const std::string directory = TESSERA_CODEGEN_GOLDEN_DIR;
    const auto result = generate_base(tessera::test::codegen_presence::make_presence_module());
    check(result.has_value(), "the presence golden sample generates");
    if (!result) {
        return;
    }
    if (update) {
        std::filesystem::create_directories(directory);
    }
    for (const codegen::GeneratedFile& file : *result) {
        const std::string path = directory + "/" + file.path;
        if (update) {
            write_file(path, file.text);
            continue;
        }
        const std::string golden = read_file(path);
        check(!golden.empty(), "golden " + file.path + " is readable");
        check_eq(golden, file.text, file.path + " golden matches (codegen_presence_tests --write)");
    }
    if (update) {
        tessera::testing::out() << "presence codegen golden written to " << directory << "\n";
    }
}

void test_determinism() {
    const auto first = generate_base(tessera::test::codegen_presence::make_presence_module());
    const auto second = generate_base(tessera::test::codegen_presence::make_presence_module());
    check(first.has_value() && second.has_value(), "the presence sample generates twice");
    if (first && second) {
        check_eq((*first)[0].text, (*second)[0].text, "two runs are byte-identical");
    }
}

} // namespace

int main(int argc, char** argv) {
    const bool update = argc > 1 && std::string_view(argv[1]) == "--write";
    if (update) {
        test_golden(true);
    } else {
        test_fixture_is_valid();
        test_generated_shape();
        test_golden(false);
        test_determinism();
    }
    if (failures != 0) {
        tessera::testing::err() << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
