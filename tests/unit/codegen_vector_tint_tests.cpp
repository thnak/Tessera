// SPDX-License-Identifier: MIT

// `Path` `currentColor` is a tint (issue #530): the synthesized document paints white, the emitted
// payload says to tint with the node's `color`, a literal-color `Path` does not tint, and a
// `currentColor` paint mixed with a literal color on one node is refused (a tint colors a whole
// document).

#include "codegen_vector_module.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace codegen = tessera::compiler::codegen;

using tessera::test::codegen_vector::make_vector_module;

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

const codegen::GeneratedFile* find_file(const std::vector<codegen::GeneratedFile>& files,
                                        std::string_view path) {
    for (const codegen::GeneratedFile& file : files) {
        if (file.path == path) {
            return &file;
        }
    }
    return nullptr;
}

ir::Node& explicit_node(ir::IrModule& module) {
    return module.components[0].root.children[0];
}

std::string first_error(
    const std::expected<std::vector<codegen::GeneratedFile>, std::vector<std::string>>& result) {
    return result.has_value() || result.error().empty() ? std::string() : result.error().front();
}

} // namespace

int main() {
    ir::IrModule module = make_vector_module();
    explicit_node(module).props["fill"] = ir::make_literal(std::string("currentColor"));
    explicit_node(module).props["stroke"] = ir::make_literal(std::string("none"));
    const auto result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "a currentColor Path generates: " + first_error(result));
    if (result) {
        const codegen::GeneratedFile* source = find_file(*result, "VectorIcon.g.hpp");
        check(source != nullptr &&
                  contains(source->text, "paint_node_2.vector_mut().tint_current_color = true;"),
              "the payload tints with the node color");
        check(source != nullptr &&
                  !contains(source->text, "paint_node_3.vector_mut().tint_current_color"),
              "a literal-color Path does not tint");
    }

    ir::IrModule mixed = make_vector_module();
    explicit_node(mixed).props["fill"] = ir::make_literal(std::string("CURRENTCOLOR"));
    explicit_node(mixed).props["stroke"] = ir::make_literal(std::string("#102030"));
    const auto refused = codegen::generate(mixed, {}, std::nullopt);
    check(!refused.has_value() && contains(first_error(refused), "mixes `currentColor`"),
          "currentColor mixed with a literal color is refused");

    // `var()` paints and dashes: an opaque stand-in in the document, and the value as a
    // presentation-attribute declaration of the node, with the opacity mixed into the colour.
    ir::IrModule vars = make_vector_module();
    explicit_node(vars).props["fill"] = ir::make_literal(std::string("var(--ink)"));
    explicit_node(vars).props["stroke"] = ir::make_literal(std::string("var(--edge, #00f)"));
    explicit_node(vars).props["fillOpacity"] = ir::make_literal(0.5);
    explicit_node(vars).props["strokeDasharray"] = ir::make_literal(std::string("4, 2"));
    const auto lifted = codegen::generate(vars, {}, std::nullopt);
    check(lifted.has_value(), "a var() Path generates: " + first_error(lifted));
    if (lifted) {
        const codegen::GeneratedFile* source = find_file(*lifted, "VectorIcon.g.hpp");
        check(source != nullptr &&
                  contains(source->text,
                           "node_2->set_inline_style_text(\"-attr-fill\", \"color-mix(in srgb, "
                           "var(--ink, #000000) 50%, transparent)\");") &&
                  contains(source->text, "node_2->set_inline_style_text(\"-attr-stroke\", "
                                         "\"var(--edge, #00f)\");") &&
                  contains(source->text,
                           "node_2->set_inline_style_text(\"-attr-stroke-dasharray\", \"4 2\");") &&
                  !contains(source->text, "node_3->set_inline_style_text"),
              "the var() paints and dashes become attribute declarations");
    }

    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "vector tint codegen tests passed\n";
    return 0;
}
