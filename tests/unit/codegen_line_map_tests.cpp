// SPDX-License-Identifier: MIT
//
// `#line` mapping to TSX (issue #78, extended in issue #1843 to executable node-creation
// statements): the directives the generated base carries when `CodegenOptions::line_directives` is
// on, the generated-file numbering the map restores after a mapped region, and the default-off
// guarantee that keeps the committed goldens byte-identical.
//
// The real before/after compiler error is proven by `codegen_line_map_compile_tests`, which drives
// the compiler over the mapped header and asserts the diagnostic location; this file owns the text
// contract the map depends on.

#include "codegen_sample_module.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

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

codegen::CodegenOptions line_directive_options() {
    codegen::CodegenOptions options;
    options.line_directives = true;
    return options;
}

std::string mapped() {
    const auto result =
        codegen::generate(make_sample_module(), {}, std::nullopt, line_directive_options());
    if (!result || result->empty()) {
        check(false, "the sample generates with line directives");
        return {};
    }
    return result->front().text;
}

std::string unmapped() {
    const auto result = codegen::generate(make_sample_module());
    if (!result || result->empty()) {
        check(false, "the sample generates without line directives");
        return {};
    }
    return result->front().text;
}

// Counts the lines of `text` up to and including `limit` lines.
std::size_t count_lines(const std::string& text) {
    std::size_t lines = 0;
    for (const char c : text) {
        lines += c == '\n' ? 1 : 0;
    }
    return lines;
}

void test_default_is_byte_identical() {
    // The whole reason the flag exists: the committed `.g.hpp` goldens must not move.
    check(unmapped().find("#line ") == std::string::npos,
          "no directive reaches the generated base by default");
    check(unmapped().find("//@tessera-line") == std::string::npos,
          "no marker leaks into the default output");
}

void test_directives() {
    const std::string text = mapped();
    if (text.empty()) {
        return;
    }
    check(text.find("//@tessera-line") == std::string::npos, "no marker survives resolution");
    // The sample's three bindings all sit at ui/Counter.tsx:4:3, so the mapping is that line.
    check(text.find("#line 4 \"ui/Counter.tsx\"") != std::string::npos,
          "a binding's static_assert maps to its TSX line");
    // Every IR node of the sample is on line 1 of ui/Counter.tsx; its creation statements map there
    // so a debugger breakpoint on the element line stops in generated code (issue #1843).
    const std::size_t node_directive = text.find("#line 1 \"ui/Counter.tsx\"");
    check(node_directive != std::string::npos, "node creation maps to the node's TSX line");
    if (node_directive != std::string::npos) {
        // `#line N` names the line that follows it, so the `make_unique` statement must be the
        // very next line for a breakpoint on the TSX element line to resolve exactly there.
        const std::size_t line_start = text.find('\n', node_directive);
        const std::size_t line_end =
            line_start == std::string::npos ? std::string::npos : text.find('\n', line_start + 1);
        const std::string_view next_line =
            line_start == std::string::npos
                ? std::string_view{}
                : std::string_view(text).substr(line_start + 1, line_end - line_start - 1);
        check(next_line.find("auto node_1 = std::make_unique<tessera::ui::Node>") !=
                  std::string_view::npos,
              "the node-creation statement follows its TSX directive directly");
    }
    check(text.find("auto node_1 = std::make_unique<tessera::ui::Node>") != std::string::npos,
          "the sample creates the root node");
    // Each mapped region is closed by a directive naming the generated file again.
    check(text.find("#line ") != std::string::npos &&
              text.find("\"Sample.g.hpp\"") != std::string::npos,
          "the generated numbering is restored after a mapped region");
    // The message still names the location, so the map and the text cannot disagree.
    check(text.find("(ui/Counter.tsx:4:3)") != std::string::npos,
          "the contract message keeps its TSX location");
    check(count_lines(text) > count_lines(unmapped()), "directives add physical lines to the file");
}

// The invariant that makes the second error as accurate as the first: outside a mapped region the
// line number a `#line` restore names IS the physical line it sits on, so generated code keeps its
// own coordinates instead of drifting by the directives emitted above it.
void test_restore_is_self_consistent() {
    const std::string text = mapped();
    if (text.empty()) {
        return;
    }
    std::size_t restore_directives = 0;
    std::size_t physical = 1;
    std::size_t at = 0;
    while (at < text.size()) {
        const std::size_t end = text.find('\n', at);
        const std::string_view line(text.data() + at,
                                    (end == std::string::npos ? text.size() : end) - at);
        const std::string_view marker = "#line ";
        if (line.substr(0, marker.size()) == marker) {
            // `#line N "file"` names the line that FOLLOWS it.
            const std::string number(
                line.substr(marker.size(), line.find(' ', marker.size()) - marker.size()));
            const auto named = static_cast<std::size_t>(std::stoul(number));
            const bool generated = line.find("\"Sample.g.hpp\"") != std::string_view::npos;
            if (generated) {
                ++restore_directives;
                check(named == physical + 1,
                      "a restoring directive names the physical line that follows it");
            }
        }
        if (end == std::string::npos) {
            break;
        }
        at = end + 1;
        ++physical;
    }
    // Five nodes of the sample plus its three bindings: one restore per mapped region.
    check(restore_directives == 8, "one restore per mapped node and binding region");
}

// Two mapped regions, so a file with more than one diagnostic is exercised (the lead's requirement:
// test two mapped errors, not one).
void test_two_regions() {
    const std::string text = mapped();
    if (text.empty()) {
        return;
    }
    std::vector<std::size_t> tsx_lines;
    for (std::size_t at = text.find("#line 4 \"ui/Counter.tsx\""); at != std::string::npos;
         at = text.find("#line 4 \"ui/Counter.tsx\"", at + 1)) {
        tsx_lines.push_back(at);
    }
    check(tsx_lines.size() == 3, "one TSX directive per binding, three in the sample");
    check(tsx_lines.size() >= 2 && tsx_lines[1] > tsx_lines[0], "the second region is later");
    // The `static_assert` of a mapped region sits directly below its directive.
    const std::size_t first = tsx_lines.empty() ? std::string::npos : tsx_lines.front();
    check(first != std::string::npos && text.find("static_assert(", first) > first &&
              text.find("static_assert(", first) - first < 64,
          "the mapped statement follows its directive");
}

// A module whose bindings and nodes carry no location (a hand-built IR) must not invent one.
void clear_spans(ir::Node& node) {
    node.source = ir::SourceSpan{};
    for (ir::Node& child : node.children) {
        clear_spans(child);
    }
    for (ir::Node* data : {node.fallback.get(), node.item_template.get()}) {
        if (data != nullptr) {
            clear_spans(*data);
        }
    }
}

void test_unmappable_span_emits_nothing() {
    ir::IrModule module = make_sample_module();
    for (ir::Binding& binding : module.bindings) {
        binding.source = ir::SourceSpan{};
    }
    for (ir::Component& component : module.components) {
        clear_spans(component.root);
    }
    const auto result = codegen::generate(module, {}, std::nullopt, line_directive_options());
    check(result.has_value() && !result->empty(), "the module still generates");
    if (!result || result->empty()) {
        return;
    }
    const std::string& text = result->front().text;
    check(text.find("//@tessera-line") == std::string::npos, "no marker survives");
    check(text.find("#line 0") == std::string::npos, "no directive is emitted for a missing span");
    check(text.find("#line ") == std::string::npos,
          "an unmappable binding produces no directive at all");
}

} // namespace

int main() {
    test_default_is_byte_identical();
    test_directives();
    test_restore_is_self_consistent();
    test_two_regions();
    test_unmappable_span_emits_nothing();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen line map tests passed\n";
    return 0;
}
