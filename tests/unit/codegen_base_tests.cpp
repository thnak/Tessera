// SPDX-License-Identifier: MIT

// ADR-040 generated base (issue #157, slice 1): shape, golden and determinism. The compile side (a
// developer class deriving from the base, and the compile-fail checks) lives in
// codegen_base_runtime_tests.cpp and the codegen_base_* targets.
//
// Deliberate golden update path: `codegen_base_tests --write` rewrites
// tests/golden/codegen/Sample.g.hpp.

#include "codegen_sample_module.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_CODEGEN_GOLDEN_DIR
#error "TESSERA_CODEGEN_GOLDEN_DIR must be defined by the build"
#endif

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
using tessera::test::codegen_sample::make_sample_module;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    tessera::testing::TextBuilder text;
    text << in.rdbuf();
    return text.str();
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

codegen::CodegenResult generate_base() {
    return codegen::generate(make_sample_module(), {}, std::nullopt);
}

void test_shape() {
    const auto result = generate_base();
    check(result.has_value(), "the sample generates in base mode");
    if (!result) {
        tessera::testing::err() << "  error: " << result.error().front() << "\n";
        return;
    }
    check(result->size() == 1, "base mode emits one header-only file per component");
    if (result->empty()) {
        return;
    }
    const std::string& text = result->front().text;
    check(result->front().path == "Sample.g.hpp", "deterministic path");
    check(contains(text, "struct SampleBase {") && contains(text, "template <class Self>"),
          "a CRTP template");
    check(!contains(text, "[DEVELOPER_LOGIC_START"), "no protected regions in the base");
    check(contains(text, "void sync() { return static_cast<Self&>(*this).sync(); }"),
          "a dispatch thunk per effect binding");
    check(contains(text, "void on_click(const tessera::ui::ClickEvent& event) { return "
                         "static_cast<Self&>(*this).on_click(event); }"),
          "a dispatch thunk per event binding, typed by its payload");
    check(contains(text, "static_assert(") && contains(text, "TESSERA_CG_MISSING_BINDING") &&
              contains(text, "bind::on_click") && contains(text, "ui/Counter.tsx:"),
          "build() checks each binding and names the id and the TSX location");
    check(contains(text, "concept SampleContract"), "a contract concept for IDE tooling");
    check(contains(text, "[[nodiscard]] const int& count() const") &&
              contains(text, "tessera::ui::Node* ref_box() const") &&
              contains(text, "const std::string& title() const"),
          "accessors named after the TSX");
    check(contains(text, "    template <class Self>\n    void SampleBase<Self>::build("),
          "definitions are templates in the header");
    // `extern template` in a developer header suppresses the instantiation of a member only when
    // the member is not inline (issue #1893).
    check(!contains(text, "    template <class Self>\n    inline ") &&
              !contains(text, "    template <class Self>\n    [[nodiscard]] inline "),
          "no member definition is inline");
    // The sample module has no component instances, so it gets no instance accessor. The positive
    // case for a component that owns one lives in codegen_composition_tests, which owns that
    // fixture (see test_instance_accessor there).
    check(!contains(text, "child_2()"), "a component without instances emits no child accessor");
}

// Issue #1150: a component that pins automation ids gets a typed `<Component>_ids` namespace, named
// from the static accessible name plus the kind, with a numeric fallback and a collision suffix.
void test_locator_ids() {
    auto module = make_sample_module();
    ir::Component& sample = module.components.front();
    sample.root.children[0].automation_id = "1004";             // Button "Go"
    sample.root.children[0].children[0].automation_id = "1005"; // dynamic-text Text
    sample.root.children[1].automation_id = "1006";             // a second Button, no name
    sample.root.children[2].automation_id = "1007";             // TextInput
    ir::Node twin; // "Go" again: collides with the first
    twin.kind = ir::NodeKind::Button;
    twin.id = "node::9";
    twin.ui_id = "9";
    twin.props.emplace("label", ir::make_literal(std::string("Go")));
    twin.automation_id = "1008";
    sample.root.children.push_back(std::move(twin));
    const auto result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value() && !result->empty(), "the locator module generates");
    if (!result || result->empty()) {
        return;
    }
    const std::string& text = result->front().text;
    check(contains(text, "namespace Sample_ids {"),
          "the ids namespace is named after the component");
    check(contains(text, "inline constexpr std::uint64_t go_button = 1004ull;"),
          "a name + kind constant");
    check(contains(text, "inline constexpr std::uint64_t text_1 = 1005ull;"),
          "an unnamed node falls back to kind and ordinal");
    check(contains(text, "inline constexpr std::uint64_t button_1 = 1006ull;"),
          "the ordinal counts unnamed nodes of a kind in document order");
    check(contains(text, "inline constexpr std::uint64_t text_input_1 = 1007ull;"),
          "a CamelCase kind is snake_cased");
    check(contains(text, "inline constexpr std::uint64_t go_button_2 = 1008ull;"),
          "a repeated name gets a numeric suffix");
    check(contains(text, "#include <cstdint>"), "the header includes what the constants use");
}

void test_determinism() {
    const auto first = generate_base();
    const auto second = generate_base();
    check(first && second && first->front().text == second->front().text,
          "base output is byte-identical across runs");
}

// Issue #1502: the `static_assert` message quotes a project-relative source path, which on Linux
// may contain a carriage return or a newline. The message must stay one C++ string literal, so the
// generated header is still compilable.
void test_binding_message_escapes_control_bytes() {
    auto module = make_sample_module();
    // The first binding's source file carries a carriage return and a newline.
    module.bindings.front().source.file = "ui/a\rb\nc.tsx";
    const auto result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value() && !result->empty(),
          "a source path with control bytes still generates");
    if (!result || result->empty()) {
        return;
    }
    const std::string& text = result->front().text;
    const std::size_t message = text.find("TESSERA_CG_MISSING_BINDING");
    check(message != std::string::npos, "the binding diagnostic survives");
    if (message == std::string::npos) {
        return;
    }
    // The line the message sits on has no raw carriage return, and the escaped spelling is there.
    const std::size_t line_start = text.rfind('\n', message);
    const std::size_t line_end = text.find('\n', message);
    const std::string_view line(text.data() + (line_start == std::string::npos ? 0 : line_start),
                                line_end - (line_start == std::string::npos ? 0 : line_start));
    check(line.find('\r') == std::string_view::npos,
          "no raw carriage return splits the static_assert message");
    check(text.find("ui/a\\rb\\nc.tsx") != std::string::npos,
          "the path is escaped in the message literal");
}

void test_golden(bool update) {
    const auto result = generate_base();
    if (!result || result->empty()) {
        check(false, "base golden needs a generated file");
        return;
    }
    const std::filesystem::path path =
        std::filesystem::path(TESSERA_CODEGEN_GOLDEN_DIR) / "Sample.g.hpp";
    if (update) {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary | std::ios::trunc) << result->front().text;
        return;
    }
    check(read_file(path) == result->front().text,
          "Sample.g.hpp matches its golden; run `codegen_base_tests --write`");
}

// scaffold() and required_bindings() (ADR-040 decision item 6): one developer class per component,
// one member per binding, sorted and deterministic.
void test_scaffold() {
    const auto module = make_sample_module();
    const auto stubs = codegen::scaffold(module);
    check(stubs.has_value(), "scaffold succeeds on the sample module");
    if (!stubs) {
        return;
    }
    check(stubs->size() == 2 && stubs->front().path == "Sample.hpp" &&
              stubs->back().path == "Sample.cpp",
          "scaffold returns Sample.hpp then Sample.cpp");
    const std::string& header = stubs->front().text;
    check(header.find("class Sample final : public gen::SampleBase<Sample>") != std::string::npos,
          "the stub derives from the CRTP base");
    check(header.find("friend struct gen::SampleBase<Sample>;") != std::string::npos,
          "the stub befriends its base so the members can stay private");
    check(header.find("#include \"Sample.g.hpp\"") != std::string::npos,
          "the stub includes the generated base");
    std::string error;
    const auto required = codegen::required_bindings(module, error);
    check(error.empty() && !required.empty(), "required_bindings lists the sample bindings");
    for (const codegen::RequiredBinding& binding : required) {
        check(header.find(binding.signature) != std::string::npos,
              "every required binding is declared in the stub");
        check(stubs->back().text.find("Sample::" + binding.member + "(") != std::string::npos,
              "every required binding is defined in the stub source");
    }
    const auto again = codegen::scaffold(module);
    check(again && again->front().text == header && again->back().text == stubs->back().text,
          "scaffold is deterministic");
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--write") {
        test_golden(true);
        return failures == 0 ? 0 : 1;
    }
    test_shape();
    test_locator_ids();
    test_determinism();
    test_binding_message_escapes_control_bytes();
    test_scaffold();
    test_golden(false);
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen base tests passed\n";
    return 0;
}
