// SPDX-License-Identifier: MIT
//
// The `Image` asset-name charset (#1727), split from `codegen_image_tests.cpp` by the source-size
// gate. Export file names (`Britain-25-(1).webp`, `photo@2x.png`, `scan[final]+~.png`) are valid
// asset names end to end — a name is a string key and a C++ string literal, never an identifier —
// and a refused byte (space, ',', ':', '"', '#', ';', control) is named in the diagnostic instead
// of a generic "disallowed character". The `TESSERA_CODEGEN_UNSUPPORTED` code is unchanged.

#include "codegen_image_module.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace codegen = tessera::compiler::codegen;

using tessera::test::codegen_image::make_image_module;
using tessera::test::codegen_image::make_srcset_module;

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

std::string concatenated(const std::vector<codegen::GeneratedFile>& files) {
    std::string out;
    for (const codegen::GeneratedFile& file : files) {
        out += file.path + "\n" + file.text;
    }
    return out;
}

std::string first_error(const codegen::CodegenResult& result) {
    if (result) {
        return {};
    }
    return result.error().empty() ? std::string("<empty>") : result.error().front();
}

// The root's child with the given id (the fixture's Image nodes are direct children of the root).
ir::Node& child(ir::IrModule& module, std::size_t index) {
    return module.components[0].root.children.at(index);
}

// #1727: export punctuation in file names is a valid asset name end to end. A name is a string
// key and a C++ string literal, never an identifier, so the emitter needs no encoding: the
// parentheses reach the generated payload verbatim.
void test_export_punctuation_src() {
    for (const char* good : {"assets/Britain-25-(1).webp", "assets/photo@2x.png",
                             "assets/a+b~c.png", "assets/scan[final].png"}) {
        ir::IrModule module = make_image_module();
        child(module, 0).props["src"] = ir::make_literal(std::string(good));
        const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
        check(result.has_value(),
              std::string("an export name generates: ") + good + ": " + first_error(result));
        if (result) {
            check(contains(concatenated(*result),
                           "image_mut().asset = \"" + std::string(good) + "\";"),
                  std::string("the asset is named verbatim: ") + good);
        }
    }
    // The same names are valid `srcSet` candidates (parentheses are not CSS grouping here).
    const ir::IrModule srcset =
        make_srcset_module("assets/Britain-25-(1).webp 400w, assets/photo@2x.png 800w");
    const codegen::CodegenResult listed = codegen::generate(srcset, {}, std::nullopt);
    check(listed.has_value(), "export punctuation in srcSet generates: " + first_error(listed));
    if (listed) {
        check(contains(concatenated(*listed), ".src = \"assets/Britain-25-(1).webp\""),
              "the parenthesized candidate is emitted");
        check(contains(concatenated(*listed), ".src = \"assets/photo@2x.png\""),
              "the @ candidate is emitted");
    }
}

// #1727: a refused character is named. Space and ',' stay out (',' separates srcSet candidates,
// ' ' is the descriptor separator), ':' reads as a scheme/drive, and '"' would break out of the
// generated literal's spelling even though the emitter escapes it.
void test_rejects_named_character() {
    for (const auto& [bad, named] : std::vector<std::pair<const char*, std::string_view>>{
             {"assets/my photo.png", "the character ` `"},
             {"assets/a,b.png", "the character `,`"},
             {"assets/a:b.png", "the character `:`"},
             {"assets/a\"b.png", "the character `\"`"},
             {"assets/a#b.png", "the character `#`"},
             {"assets/a;b.png", "the character `;`"},
             {"assets/a'b.png", "the character `'`"},
         }) {
        ir::IrModule module = make_image_module();
        child(module, 0).props["src"] = ir::make_literal(std::string(bad));
        const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
        check(!result.has_value(), std::string("a refused character is rejected: ") + bad);
        check(contains(first_error(result), named),
              std::string("the error names the character in ") + bad + ": " + first_error(result));
        check(contains(first_error(result), "TESSERA_CODEGEN_UNSUPPORTED"),
              "the diagnostic code is unchanged for " + std::string(bad));
    }
    // A control byte is named by code point, never emitted raw into a diagnostic.
    ir::IrModule control = make_image_module();
    child(control, 0).props["src"] =
        ir::make_literal(std::string("assets/a") + char{0x01} + "b.png");
    const codegen::CodegenResult failed = codegen::generate(control, {}, std::nullopt);
    check(!failed.has_value(), "a control byte in src is rejected");
    check(contains(first_error(failed), "the control character U+0001"),
          "a control byte is named by code point: " + first_error(failed));
    // An empty segment is named as a segment, not as a character.
    ir::IrModule empty_segment = make_image_module();
    child(empty_segment, 0).props["src"] = ir::make_literal(std::string("assets//a.png"));
    const codegen::CodegenResult gap = codegen::generate(empty_segment, {}, std::nullopt);
    check(!gap.has_value() && contains(first_error(gap), "an empty path segment"),
          "an empty segment is named: " + first_error(gap));
}

} // namespace

int main() {
    test_export_punctuation_src();
    test_rejects_named_character();
    if (failures != 0) {
        tessera::testing::err() << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "codegen image asset-name tests passed\n";
    return 0;
}
