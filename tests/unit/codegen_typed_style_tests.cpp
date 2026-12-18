// SPDX-License-Identifier: MIT
//
// ADR-085 slice 6: codegen lowers static inline style literals to typed `PropertyId` +
// `ComputedValue` setters and dynamic declarations to the typed `PropertyId` + text setter, using
// the caller-supplied style resolver. Invalid values and unknown properties fail generation with
// the node's source location. Deterministic: no clock, network or wall time.

#include "codegen_sample_module.hpp"
#include "inline_style_resolver.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace codegen = tessera::compiler::codegen;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "codegen_typed_style: " << message << "\n";
        ++failures;
    }
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

std::string generated_text(const codegen::CodegenResult& result) {
    if (!result || result->empty()) {
        return {};
    }
    return (*result)[0].text;
}

codegen::CodegenOptions typed_options(const codegen::InlineStyleResolver* resolver) {
    codegen::CodegenOptions options;
    options.inline_style_resolver = resolver;
    return options;
}

void test_static_and_dynamic_typed() {
    const ir::IrModule module = tessera::test::codegen_sample::make_sample_module();
    const codegen::cli::DefaultInlineStyleResolver resolver;
    const auto result =
        codegen::generate(module, {}, std::nullopt, typed_options(resolver.resolver()));
    check(result.has_value(), "the sample generates with the typed resolver");
    if (!result) {
        return;
    }
    const std::string text = generated_text(result);
    check(contains(text, "->set_inline_style(tessera::ui::style::PropertyId::Width, "
                         "tessera::ui::style::ComputedValue::px(10.0f));"),
          "static width literal emits a typed setter");
    check(!contains(text, "->set_inline_style_text(\"width\", \"10px\");"),
          "static width literal no longer uses the text setter");
    check(contains(text, "meta_1_style_opacity_node_->set_inline_style("
                         "tessera::ui::style::PropertyId::Opacity, meta_1_style_opacity_value_);"),
          "dynamic style emits the typed property-id setter");
    check(!contains(text, "meta_1_style_opacity_node_->set_inline_style_text(\"opacity\", "
                          "meta_1_style_opacity_value_);"),
          "dynamic style no longer uses the text-name setter");

    // Without a resolver the library output stays byte-identical to the pre-slice-6 goldens.
    const auto plain = codegen::generate(module, {}, std::nullopt);
    check(plain.has_value(), "the sample generates without a resolver");
    if (plain) {
        const std::string plain_text = generated_text(plain);
        check(contains(plain_text, "->set_inline_style_text(\"width\", \"10px\");"),
              "no resolver keeps the text inline style setter");
        check(contains(plain_text, "meta_1_style_opacity_node_->set_inline_style_text("
                                   "\"opacity\", meta_1_style_opacity_value_);"),
              "no resolver keeps the dynamic text-name setter");
        check(!contains(plain_text, "tessera::ui::style::PropertyId::"),
              "no resolver emits no typed style setter");
    }
}

void test_shorthand_expands() {
    ir::IrModule module = tessera::test::codegen_sample::make_sample_module();
    module.components[0].root.style.clear();
    module.components[0].root.style.emplace("padding", ir::make_literal(std::string("4px 8px")));
    const codegen::cli::DefaultInlineStyleResolver resolver;
    const auto result =
        codegen::generate(module, {}, std::nullopt, typed_options(resolver.resolver()));
    check(result.has_value(), "shorthand generates");
    if (!result) {
        return;
    }
    const std::string text = generated_text(result);
    check(contains(text, "->set_inline_style(tessera::ui::style::PropertyId::PaddingTop, "
                         "tessera::ui::style::ComputedValue::px(4.0f));"),
          "padding-top longhand emits typed");
    check(contains(text, "->set_inline_style(tessera::ui::style::PropertyId::PaddingRight, "
                         "tessera::ui::style::ComputedValue::px(8.0f));"),
          "padding-right longhand emits typed");
    check(contains(text, "->set_inline_style(tessera::ui::style::PropertyId::PaddingBottom, "
                         "tessera::ui::style::ComputedValue::px(4.0f));"),
          "padding-bottom longhand emits typed");
    check(contains(text, "->set_inline_style(tessera::ui::style::PropertyId::PaddingLeft, "
                         "tessera::ui::style::ComputedValue::px(8.0f));"),
          "padding-left longhand emits typed");
    check(!contains(text, "->set_inline_style_text(\"padding\", \"4px 8px\");"),
          "the shorthand itself is not emitted as text");
}

void test_fallback_stays_text() {
    ir::IrModule module = tessera::test::codegen_sample::make_sample_module();
    auto& root = module.components[0].root;
    root.style.clear();
    root.style.emplace("color", ir::make_literal(std::string("red")));
    root.style.emplace("display", ir::make_literal(std::string("flex")));
    root.style.emplace("--tone", ir::make_literal(std::string("var(--success)")));
    const codegen::cli::DefaultInlineStyleResolver resolver;
    const auto result =
        codegen::generate(module, {}, std::nullopt, typed_options(resolver.resolver()));
    check(result.has_value(), "table-backed values generate");
    if (!result) {
        return;
    }
    const std::string text = generated_text(result);
    check(contains(text, "->set_inline_style(tessera::ui::style::PropertyId::Color, \"red\");"),
          "colour emits the typed property setter with its literal text");
    check(contains(text, "->set_inline_style(tessera::ui::style::PropertyId::Display, \"flex\");"),
          "keyword emits the typed property setter with its literal text");
    check(contains(text, "->set_inline_style_text(\"--tone\", \"var(--success)\");"),
          "custom property stays on the text-as-input setter");
    check(!contains(text, "tessera::ui::style::PropertyId::Custom"),
          "no typed property id for the custom property");
}

void test_invalid_property_location() {
    ir::IrModule module = tessera::test::codegen_sample::make_sample_module();
    auto& root = module.components[0].root;
    root.style.clear();
    root.style.emplace("bogus", ir::make_literal(std::string("10px")));
    root.source = ir::SourceSpan{"ui/Bad.tsx", 0, 0, 12, 5, 12, 9};
    const codegen::cli::DefaultInlineStyleResolver resolver;
    const auto result =
        codegen::generate(module, {}, std::nullopt, typed_options(resolver.resolver()));
    check(!result.has_value(), "unknown property fails generation");
    if (!result) {
        const std::string& error = result.error().front();
        check(contains(error, "TESSERA_CODEGEN_UNSUPPORTED"), "error carries the codegen code");
        check(contains(error, "ui/Bad.tsx:12:5"), "error carries the node source location");
        check(contains(error, "bogus"), "error names the property");
    }
}

void test_invalid_literal_location() {
    ir::IrModule module = tessera::test::codegen_sample::make_sample_module();
    auto& root = module.components[0].root;
    root.style.clear();
    root.style.emplace("width", ir::make_literal(std::string("12quux")));
    root.source = ir::SourceSpan{"ui/BadValue.tsx", 0, 0, 7, 9, 7, 18};
    const codegen::cli::DefaultInlineStyleResolver resolver;
    const auto result =
        codegen::generate(module, {}, std::nullopt, typed_options(resolver.resolver()));
    check(!result.has_value(), "invalid literal fails generation");
    if (!result) {
        const std::string& error = result.error().front();
        check(contains(error, "TESSERA_CODEGEN_UNSUPPORTED"), "error carries the codegen code");
        check(contains(error, "ui/BadValue.tsx:7:9"), "error carries the node source location");
        check(contains(error, "width"), "error names the property");
    }
}

void test_dynamic_invalid_property_location() {
    ir::IrModule module = tessera::test::codegen_sample::make_sample_module();
    auto& root = module.components[0].root;
    root.style.clear();
    std::vector<ir::TemplatePart> parts;
    parts.push_back(ir::text_part("x"));
    parts.push_back(ir::expr_part(ir::make_ref("state::count")));
    root.style.emplace("bogus-dyn", ir::make_template(std::move(parts)));
    root.source = ir::SourceSpan{"ui/BadDynamic.tsx", 0, 0, 21, 3, 21, 12};
    const codegen::cli::DefaultInlineStyleResolver resolver;
    const auto result =
        codegen::generate(module, {}, std::nullopt, typed_options(resolver.resolver()));
    check(!result.has_value(), "unknown dynamic property fails generation");
    if (!result) {
        const std::string& error = result.error().front();
        check(contains(error, "TESSERA_CODEGEN_UNSUPPORTED"), "error carries the codegen code");
        check(contains(error, "ui/BadDynamic.tsx:21:3"), "error carries the location");
        check(contains(error, "bogus-dyn"), "error names the dynamic property");
    }
}

void test_shared_element_style_literals() {
    // ADR-139 / element-transitions-v1 section 4.1: the view-transition longhands lower from
    // `viewTransitionName` / `<SharedElement>` into inline style declarations; the typed resolver
    // emits their registered PropertyIds rather than a text-name setter.
    ir::IrModule module = tessera::test::codegen_sample::make_sample_module();
    auto& root = module.components[0].root;
    root.style.clear();
    root.style.emplace("view-transition-name", ir::make_literal(std::string("card")));
    root.style.emplace("view-transition-fit", ir::make_literal(std::string("contain")));
    root.style.emplace("view-transition-clip", ir::make_literal(std::string("common-ancestor")));
    const codegen::cli::DefaultInlineStyleResolver resolver;
    const auto result =
        codegen::generate(module, {}, std::nullopt, typed_options(resolver.resolver()));
    check(result.has_value(), "view-transition style literals generate");
    if (!result) {
        return;
    }
    const std::string text = generated_text(result);
    check(contains(text, "->set_inline_style(tessera::ui::style::PropertyId::ViewTransitionName, "
                         "\"card\");"),
          "view-transition-name emits the typed property setter");
    check(contains(text, "->set_inline_style(tessera::ui::style::PropertyId::ViewTransitionFit, "
                         "\"contain\");"),
          "view-transition-fit emits the typed property setter");
    check(contains(text, "->set_inline_style(tessera::ui::style::PropertyId::ViewTransitionClip, "
                         "\"common-ancestor\");"),
          "view-transition-clip emits the typed property setter");
}

void test_concurrent_calls_restore_resolver() {
    const ir::IrModule module = tessera::test::codegen_sample::make_sample_module();
    const codegen::cli::DefaultInlineStyleResolver resolver;
    std::vector<char> ok(4, 1);
    std::vector<std::thread> threads;
    threads.reserve(ok.size());
    for (std::size_t i = 0; i < ok.size(); ++i) {
        threads.emplace_back([&, i] {
            const auto typed =
                codegen::generate(module, {}, std::nullopt, typed_options(resolver.resolver()));
            const auto plain = codegen::generate(module, {}, std::nullopt);
            if (!typed || !plain ||
                !contains(generated_text(typed), "tessera::ui::style::PropertyId::Width, "
                                                 "tessera::ui::style::ComputedValue::px(10.0f)") ||
                contains(generated_text(plain), "tessera::ui::style::PropertyId::")) {
                ok[i] = 0;
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    for (const char value : ok) {
        check(value != 0, "concurrent generate calls keep their own resolver");
    }
}

} // namespace

int main() {
    test_static_and_dynamic_typed();
    test_shorthand_expands();
    test_fallback_stays_text();
    test_invalid_property_location();
    test_invalid_literal_location();
    test_dynamic_invalid_property_location();
    test_shared_element_style_literals();
    test_concurrent_calls_restore_resolver();
    return failures == 0 ? 0 : 1;
}
