// SPDX-License-Identifier: MIT

// Gradient paint servers and the SVG text baseline override in codegen (issue #1159): a `Path`
// carrying canonical `fillGradient`/`strokeGradient` descriptors synthesizes the matching
// `<defs>` gradient elements and `url(#id)` paints in its embedded SVG, a conflicting solid paint
// or malformed descriptor is TESSERA_CODEGEN_UNSUPPORTED, and a `Text` `baselineOffset` reaches the
// generated paint payload.

#include "codegen_vector_module.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

std::string first_error(const codegen::CodegenResult& result) {
    if (result) {
        return {};
    }
    return result.error().empty() ? std::string("<empty>") : result.error().front();
}

codegen::CodegenResult generate(const ir::IrModule& module) {
    return codegen::generate(module, {}, std::nullopt);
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

// Decodes every `0xNN` byte of the `kAssetData` table into one blob (a single-asset module, so
// the blob is exactly that document).
std::string asset_blob(std::string_view header) {
    const std::size_t begin = header.find("kAssetData[] = {");
    const std::size_t end = begin == std::string_view::npos ? begin : header.find("};", begin);
    if (begin == std::string_view::npos || end == std::string_view::npos) {
        return {};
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
    std::string out;
    for (std::size_t i = 0; i + 3 < block.size(); ++i) {
        if (block[i] != '0' || block[i + 1] != 'x') {
            continue;
        }
        const int high = digit(block[i + 2]);
        const int low = digit(block[i + 3]);
        if (high < 0 || low < 0) {
            continue;
        }
        out.push_back(static_cast<char>(high * 16 + low));
        i += 3;
    }
    return out;
}

ir::IrModule gradient_module(const char* fill, const char* stroke) {
    ir::IrModule module;
    module.name = "gicon";
    ir::Component component;
    component.id = "comp::GradientIcon";
    component.component_id = "1";
    component.name = "GradientIcon";
    component.source = tessera::test::codegen_vector::span(0, 80, 1, 1);
    ir::Node root = tessera::test::codegen_vector::leaf(ir::NodeKind::View, "node::1", "1");
    ir::Node path = tessera::test::codegen_vector::leaf(ir::NodeKind::Path, "node::2", "2");
    path.props["d"] = ir::make_literal(std::string("M0 0h4"));
    path.props["viewBox"] = ir::make_literal(std::string("0 0 24 24"));
    if (fill != nullptr) {
        path.props["fillGradient"] = ir::make_literal(std::string(fill));
    }
    if (stroke != nullptr) {
        path.props["strokeGradient"] = ir::make_literal(std::string(stroke));
    }
    root.children.push_back(std::move(path));
    component.root = std::move(root);
    module.components.push_back(std::move(component));
    return module;
}

ir::IrModule text_module(ir::ExprPtr baseline) {
    ir::IrModule module;
    module.name = "ticon";
    ir::Component component;
    component.id = "comp::TextIcon";
    component.component_id = "1";
    component.name = "TextIcon";
    component.source = tessera::test::codegen_vector::span(0, 80, 1, 1);
    ir::Node root = tessera::test::codegen_vector::leaf(ir::NodeKind::View, "node::1", "1");
    ir::Node text = tessera::test::codegen_vector::leaf(ir::NodeKind::Text, "node::2", "2");
    text.text = ir::make_literal(std::string("hi"));
    text.props["baselineOffset"] = std::move(baseline);
    root.children.push_back(std::move(text));
    component.root = std::move(root);
    module.components.push_back(std::move(component));
    return module;
}

void test_gradient_document_is_exact() {
    const char* fill = "linear|bbox|reflect|matrix=1,0,0,1,2,3|0,0,1,1|0:#ff0000ff,1:#0000ff33";
    const char* stroke = "radial|user|repeat|none|12,12,8,12,12,0|0:#00ff00ff,1:#000000ff";
    const auto result = generate(gradient_module(fill, stroke));
    check(result.has_value(), "a `Path` with fill/stroke gradients generates");
    if (!result) {
        return;
    }
    const codegen::GeneratedFile* assets = find_file(*result, "gicon_vector_assets.hpp");
    check(assets != nullptr, "the gradient asset header is present");
    if (assets == nullptr) {
        return;
    }
    check_eq(
        asset_blob(assets->text),
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\"><defs>"
        "<linearGradient id=\"fg\" gradientUnits=\"objectBoundingBox\" spreadMethod=\"reflect\" "
        "x1=\"0\" y1=\"0\" x2=\"1\" y2=\"1\" gradientTransform=\"matrix(1 0 0 1 2 3)\">"
        "<stop offset=\"0\" stop-color=\"#ff0000\" stop-opacity=\"1\"/>"
        "<stop offset=\"1\" stop-color=\"#0000ff\" stop-opacity=\"0.2\"/></linearGradient>"
        "<radialGradient id=\"sg\" gradientUnits=\"userSpaceOnUse\" spreadMethod=\"repeat\" "
        "cx=\"12\" cy=\"12\" r=\"8\" fx=\"12\" fy=\"12\" fr=\"0\">"
        "<stop offset=\"0\" stop-color=\"#00ff00\" stop-opacity=\"1\"/>"
        "<stop offset=\"1\" stop-color=\"#000000\" stop-opacity=\"1\"/></radialGradient>"
        "</defs><path d=\"M0 0h4\" fill=\"url(#fg)\" stroke=\"url(#sg)\" stroke-width=\"1\"/>"
        "</svg>",
        "gradient defs and url paint references are synthesized deterministically");
    const auto second = generate(gradient_module(fill, stroke));
    check(second.has_value() && assets != nullptr, "the gradient fixture regenerates");
    if (second) {
        const codegen::GeneratedFile* again = find_file(*second, "gicon_vector_assets.hpp");
        check(again != nullptr && again->text == assets->text,
              "gradient document regeneration is byte-identical");
    }
    const auto fill_only =
        generate(gradient_module("linear|bbox|pad|none|0,0,1,0|0:#000000ff", nullptr));
    const codegen::GeneratedFile* fill_assets =
        fill_only ? find_file(*fill_only, "gicon_vector_assets.hpp") : nullptr;
    check(fill_assets != nullptr &&
              asset_blob(fill_assets->text)
                      .find("<path d=\"M0 0h4\" fill=\"url(#fg)\" stroke=\"none\" "
                            "stroke-width=\"1\"/>") != std::string::npos,
          "a fill-only gradient keeps the solid defaults for the other paint");
}

void test_rejections() {
    const auto expect_error = [](const ir::IrModule& module, std::string_view what) {
        const auto result = generate(module);
        check(!result.has_value(), what);
        const std::string error = first_error(result);
        check(error.rfind("TESSERA_CODEGEN_UNSUPPORTED", 0) == 0,
              std::string(what) + ": reports TESSERA_CODEGEN_UNSUPPORTED");
        check(contains(error, "GradientIcon0") || contains(error, "Path") ||
                  contains(error, "gradient") || contains(error, "baselineOffset"),
              std::string(what) + ": names the prop or node");

        (void)error;
    };
    ir::IrModule conflict = gradient_module("linear|bbox|pad|none|0,0,1,0|0:#000000ff", nullptr);
    conflict.components[0].root.children[0].props["fill"] = ir::make_literal(std::string("#fff"));
    expect_error(conflict, "both `fill` and `fillGradient` are rejected");
    ir::IrModule stroke_conflict =
        gradient_module(nullptr, "linear|bbox|pad|none|0,0,1,0|0:#000000ff");
    stroke_conflict.components[0].root.children[0].props["stroke"] =
        ir::make_literal(std::string("#fff"));
    expect_error(stroke_conflict, "both `stroke` and `strokeGradient` are rejected");
    expect_error(gradient_module("not-a-gradient", nullptr),
                 "a malformed gradient descriptor is rejected");
    expect_error(gradient_module(nullptr, "linear|bbox|pad|none|0,0,1,0|0:#000000ff|extra"),
                 "a trailing descriptor field is rejected");
}

void test_text_baseline_payload() {
    const auto result = generate(text_module(ir::make_literal(12.5)));
    check(result.has_value(), "a `Text` with baselineOffset generates");
    if (result) {
        const std::string base = find_file(*result, "TextIcon.g.hpp") == nullptr
                                     ? std::string()
                                     : find_file(*result, "TextIcon.g.hpp")->text;
        check(contains(base, "paint_node_2.text_style_mut().baseline_offset = "
                             "static_cast<float>(12.5);"),
              "baselineOffset reaches the generated text paint payload");
    }
    const auto string_offset = generate(text_module(ir::make_literal(std::string("12"))));
    check(!string_offset.has_value() && contains(first_error(string_offset), "baselineOffset"),
          "a non-numeric baselineOffset is rejected with its prop name");
    const auto ref_offset = generate(text_module(ir::make_ref("state::offset")));
    check(!ref_offset.has_value() && contains(first_error(ref_offset), "baselineOffset"),
          "a non-literal baselineOffset is rejected with its prop name");
}

} // namespace

int main() {
    test_gradient_document_is_exact();
    test_rejections();
    test_text_baseline_payload();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "vector gradient codegen tests passed\n";
    return 0;
}
