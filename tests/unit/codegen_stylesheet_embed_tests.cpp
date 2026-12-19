// SPDX-License-Identifier: MIT

// Embedded stylesheet blobs (issue #81, ADR-048): the `<module>_stylesheets.hpp` file codegen emits
// for a module with blobs, its ordering/identifier/determinism rules, the warning and error matrix,
// and the CLI path that compiles CSS into the blobs and loads them back with load_stylesheet_blob.
// Deterministic: hand-built IR, literal byte blobs, and a temp project under the system temp dir.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/stylesheet_blob.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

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

void check_eq(std::string_view actual, std::string_view expected, std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected: " << expected
                                << "\n  actual:   " << actual << "\n";
        ++failures;
    }
}

int finish(std::string_view name) {
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << name << " passed\n";
    return 0;
}

// The CLI round-trip below is the only user of these helpers, and it is compiled out where the
// test cannot spawn a subprocess (iOS/forbidden environments); defining them there would be an
// unused-function warning, which is an error under -Werror.

std::string first_error(const codegen::CodegenResult& result) {
    if (result) {
        return {};
    }
    return result.error().empty() ? std::string("<empty>") : result.error().front();
}

// The embed family has no components: a module is only its stylesheet blobs, so the emitted table
// is mode-independent and the two emit modes produce the same bytes. The canonical ADR-040 path is
// called explicitly here (issue #218 removes the legacy mode, #219 the enum).
codegen::CodegenResult generate_base(const ir::IrModule& module,
                                     std::span<const codegen::StylesheetEmbed> embeds = {}) {
    return codegen::generate(module, embeds, std::nullopt);
}

ir::IrModule make_module() {
    ir::IrModule module;
    module.name = "demo";
    module.stylesheets = {
        ir::StylesheetRef{"css::ui/app", "ui/app.css", "fnv1a64:0", {}},
        ir::StylesheetRef{"css::ui/sub/card", "ui/sub/card.css", "fnv1a64:1", {}}};
    return module;
}

std::vector<std::uint8_t> app_bytes() {
    return {0x00, 0x01, 0xfe, 0xff};
}

std::vector<std::uint8_t> card_bytes() {
    std::vector<std::uint8_t> bytes;
    for (std::uint8_t value = 0; value < 14; ++value) {
        bytes.push_back(value); // more than one 12-byte line, so the wrapping is pinned
    }
    return bytes;
}

std::vector<codegen::StylesheetEmbed> make_embeds() {
    return {codegen::StylesheetEmbed{"ui/app.css", app_bytes()},
            codegen::StylesheetEmbed{"ui/sub/card.css", card_bytes()}};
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

// The array initializer bytes of `kStylesheetBlob_<id>`, decoded back from the hex text.
std::vector<std::uint8_t> blob_bytes(std::string_view header, std::string_view symbol) {
    std::vector<std::uint8_t> bytes;
    const std::string marker = " " + std::string(symbol) + " = {";
    const std::size_t begin = header.find(marker);
    if (begin == std::string_view::npos) {
        return bytes;
    }
    const std::size_t end = header.find("};", begin);
    if (end == std::string_view::npos) {
        return bytes;
    }
    const std::string_view block = header.substr(begin, end - begin);
    const auto digit = [](char c) -> int {
        if (c >= '0' && c <= '9') {
            return c - '0';
        }
        if (c >= 'a' && c <= 'f') {
            return c - 'a' + 10;
        }
        return -1;
    };
    for (std::size_t i = 0; i + 3 < block.size(); ++i) {
        if (block[i] != '0' || block[i + 1] != 'x') {
            continue;
        }
        const int high = digit(block[i + 2]);
        const int low = digit(block[i + 3]);
        if (high < 0 || low < 0) {
            continue;
        }
        bytes.push_back(static_cast<std::uint8_t>(high * 16 + low));
        i += 3;
    }
    return bytes;
}

void test_embedded_header_is_pinned() {
    const auto embeds = make_embeds();
    const auto result = generate_base(make_module(), embeds);
    check(result.has_value(), "a module with blobs generates: " + first_error(result));
    if (!result) {
        return;
    }
    check_eq(std::to_string(result->size()), "1", "one component-less module emits only the table");
    const codegen::GeneratedFile* header = find_file(*result, "demo_stylesheets.hpp");
    check(header != nullptr, "the extra file is <module>_stylesheets.hpp");
    if (header == nullptr) {
        return;
    }
    const std::string expected =
        "// Generated by tessera_codegen. Do not edit.\n"
        "// Embedded stylesheet blobs (docs/specs/compiled-stylesheet-v1.md): load with\n"
        "// tessera::ui::style::load_stylesheet_blob at startup.\n"
        "#pragma once\n"
        "#include <array>\n"
        "#include <cstdint>\n"
        "#include \"tessera/ui/style/stylesheet/stylesheet_blob.hpp\"\n"
        "namespace demo {\n"
        "  inline constexpr std::array<std::uint8_t, 4> kStylesheetBlob_css_ui_app = {\n"
        "    0x00, 0x01, 0xfe, 0xff,\n"
        "  };\n"
        "\n"
        "  inline constexpr std::array<std::uint8_t, 14> kStylesheetBlob_css_ui_sub_card = {\n"
        "    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b,\n"
        "    0x0c, 0x0d,\n"
        "  };\n"
        "\n"
        "  inline constexpr std::array<tessera::ui::style::EmbeddedStylesheet, 2> "
        "kEmbeddedStylesheets = {{\n"
        "    { \"ui/app.css\", kStylesheetBlob_css_ui_app },\n"
        "    { \"ui/sub/card.css\", kStylesheetBlob_css_ui_sub_card },\n"
        "  }};\n"
        "} // namespace demo\n";
    check_eq(header->text, expected, "the emitted header is pinned byte-for-byte");
    check(codegen::codegen_warnings(make_module(), embeds).empty(),
          "an embedded sheet has no not-embedded warning");

    check(blob_bytes(header->text, "kStylesheetBlob_css_ui_app") == app_bytes(),
          "the first array decodes back to its blob");
    check(blob_bytes(header->text, "kStylesheetBlob_css_ui_sub_card") == card_bytes(),
          "the second array decodes back to its blob");
    check(header->text.find("std::array<std::uint8_t, 4> kStylesheetBlob_css_ui_app") !=
              std::string::npos,
          "the array size is the blob size");
    check(header->text.find("std::array<std::uint8_t, 14> kStylesheetBlob_css_ui_sub_card") !=
              std::string::npos,
          "the second array size is the second blob size");
}

void test_partial_embeds_keep_the_warning() {
    const std::vector<codegen::StylesheetEmbed> embeds{
        {"ui/sub/card.css", card_bytes()}}; // ui/app.css has no blob
    const auto result = generate_base(make_module(), embeds);
    check(result.has_value(), "a partial embed list generates");
    if (!result) {
        return;
    }
    const codegen::GeneratedFile* header = find_file(*result, "demo_stylesheets.hpp");
    check(header != nullptr, "the file is still emitted");
    if (header == nullptr) {
        return;
    }
    check(header->text.find("kStylesheetBlob_css_ui_app") == std::string::npos,
          "a sheet without a blob is absent from the arrays");
    check(header->text.find("kStylesheetBlob_css_ui_sub_card") != std::string::npos,
          "the embedded sheet is present");
    check(header->text.find("std::array<tessera::ui::style::EmbeddedStylesheet, 1> "
                            "kEmbeddedStylesheets") != std::string::npos,
          "the table holds only the embedded sheet");
    check(header->text.find("{ \"ui/sub/card.css\", kStylesheetBlob_css_ui_sub_card }") !=
              std::string::npos,
          "the table entry names the embedded path");

    const std::vector<std::string> warnings = codegen::codegen_warnings(make_module(), embeds);
    check_eq(std::to_string(warnings.size()), "1", "only the sheet without a blob warns");
    if (!warnings.empty()) {
        check(warnings[0].starts_with("TESSERA_CG_STYLESHEET_NOT_EMBEDDED:"), "the warning code");
        check(warnings[0].find("ui/app.css") != std::string::npos, "the warning names the sheet");
    }
}

void test_without_embeds_nothing_changes() {
    const auto result = generate_base(make_module());
    check(result.has_value() && result->empty(),
          "no blob means no extra file (and no component files here)");
    const std::vector<std::string> warnings = codegen::codegen_warnings(make_module());
    check_eq(std::to_string(warnings.size()), "2", "every sheet still warns");
    if (warnings.size() == 2) {
        check(warnings[0].find("ui/app.css") != std::string::npos, "module order, first");
        check(warnings[1].find("ui/sub/card.css") != std::string::npos, "module order, second");
    }
}

void test_unknown_embed_is_an_error() {
    const std::vector<codegen::StylesheetEmbed> unknown{{"ui/other.css", {1, 2, 3}}};
    const auto result = generate_base(make_module(), unknown);
    check(!result.has_value(), "a blob for an unknown path is rejected");
    check_eq(first_error(result),
             "TESSERA_CODEGEN_STYLESHEET_UNKNOWN: stylesheet blob for `ui/other.css` is not a "
             "stylesheet of this module",
             "the unknown-blob diagnostic");

    // Deterministic ordering: the first unknown path in sorted order is reported, whatever order
    // the caller supplied them in.
    const std::vector<codegen::StylesheetEmbed> two_unknown{{"ui/z.css", {1}}, {"ui/a.css", {2}}};
    const auto sorted = generate_base(make_module(), two_unknown);
    check(!sorted.has_value() && first_error(sorted).find("`ui/a.css`") != std::string::npos,
          "the first unknown path in sorted order is reported");
}

void test_determinism_and_module_order() {
    const auto embeds = make_embeds();
    const auto first = generate_base(make_module(), embeds);
    const auto second = generate_base(make_module(), embeds);
    check(first.has_value() && second.has_value(), "the module generates twice");
    if (!first || !second) {
        return;
    }
    check_eq(std::to_string(first->size()), std::to_string(second->size()), "same file count");
    for (std::size_t i = 0; i < first->size() && i < second->size(); ++i) {
        check_eq((*first)[i].path, (*second)[i].path, "same file path");
        check_eq((*first)[i].text, (*second)[i].text, "same file bytes");
    }

    // The table follows module.stylesheets order, not the caller's embed order.
    std::vector<codegen::StylesheetEmbed> reversed = embeds;
    std::reverse(reversed.begin(), reversed.end());
    const auto reordered = generate_base(make_module(), reversed);
    check(reordered.has_value(), "a reordered embed list generates");
    const codegen::GeneratedFile* original_header = find_file(*first, "demo_stylesheets.hpp");
    const codegen::GeneratedFile* reordered_header =
        reordered ? find_file(*reordered, "demo_stylesheets.hpp") : nullptr;
    check(original_header != nullptr && reordered_header != nullptr,
          "both runs emit the stylesheet header");
    if (original_header != nullptr && reordered_header != nullptr) {
        check_eq(reordered_header->text, original_header->text,
                 "the emitted bytes do not depend on the caller's embed order");
    }
}

// Issue #1489: a stylesheet path is untrusted project text. Linux permits a newline in a file
// name, and a `\n` or `\r` in the path must not leave the generated string literal unterminated.
// The escaper is the shared one, so both produce one escaped literal and nothing after it.
void test_path_with_control_byte_is_escaped() {
    for (const std::string_view path : {"ui/a\nb.css", "ui/a\rb.css", "ui/a\tb.css"}) {
        ir::IrModule module;
        module.name = "demo";
        module.stylesheets = {ir::StylesheetRef{"css::ui/a", std::string(path), "fnv1a64:0", {}}};
        const std::vector<codegen::StylesheetEmbed> embeds = {
            codegen::StylesheetEmbed{std::string(path), app_bytes()}};
        const auto result = generate_base(module, embeds);
        check(result.has_value(), "a path with a control byte still generates");
        if (!result) {
            continue;
        }
        const codegen::GeneratedFile* header = find_file(*result, "demo_stylesheets.hpp");
        check(header != nullptr, "the header is emitted");
        if (header == nullptr) {
            continue;
        }
        // The raw control byte must not survive into the literal: the table line stays one line.
        check(header->text.find_first_of("\r\t") == std::string::npos,
              "no raw carriage return or tab reaches the generated header");
        const std::size_t table = header->text.find("{ \"ui/a");
        check(table != std::string::npos, "the table entry is present");
        if (table == std::string::npos) {
            continue;
        }
        const std::size_t line_end = header->text.find('\n', table);
        const std::string_view line(header->text.data() + table, line_end - table);
        // The path is closed and escaped within one line: quotes balance and the line holds the
        // escaped spelling, not a raw newline.
        check(line.find("\\n") != std::string_view::npos ||
                  line.find("\\r") != std::string_view::npos ||
                  line.find("\\t") != std::string_view::npos,
              "the control byte is escaped in the emitted literal");
    }
}

} // namespace

int main() {
    test_embedded_header_is_pinned();
    test_partial_embeds_keep_the_warning();
    test_without_embeds_nothing_changes();
    test_unknown_embed_is_an_error();
    test_determinism_and_module_order();
    test_path_with_control_byte_is_escaped();
    return finish("codegen stylesheet embed tests");
}
