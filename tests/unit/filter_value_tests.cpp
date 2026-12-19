// SPDX-License-Identifier: MIT
//
// The `filter` grammar (issue #617): `none | [blur(<length>) | drop-shadow(<color>?
// <length>{2,3})]+`. Adjacent blurs fold exactly, no-op functions are dropped, any other function
// invalidates the whole declaration, and the registry reports it once while `@supports` agrees with
// it.

#include "tessera/foundation/value/filter_value.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/properties/supports.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/values/filter_parse.hpp"

#include <cmath>
#include <string>
#include <vector>

namespace {

using namespace tessera::ui::style;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "filter_value: " << message << "\n";
    }
    return condition;
}

bool near(float a, float b) {
    return std::fabs(a - b) < 1.0e-4f;
}

bool blur_forms() {
    bool ok = true;
    const FilterParseResult px = parse_filter(" blur(4px) ");
    ok = expect(px.ok() && px.filter.count == 1 &&
                    px.filter.functions[0].kind == FilterFunction::Kind::Blur &&
                    near(px.filter.functions[0].sigma, 4.0f),
                "blur(4px)") &&
         ok;
    ok = expect(parse_filter("BLUR(2.5)").filter.functions[0].sigma == 2.5f,
                "case-insensitive, bare number") &&
         ok;
    const FilterParseResult folded = parse_filter("blur(3px) blur(4px)");
    ok = expect(folded.filter.count == 1 && near(folded.filter.functions[0].sigma, 5.0f),
                "adjacent blurs fold: sqrt(3^2 + 4^2)") &&
         ok;
    return ok;
}

bool drop_shadow_forms() {
    bool ok = true;
    const FilterParseResult full = parse_filter("drop-shadow(2px -3px 4px #ff000080)");
    const FilterFunction& f = full.filter.functions[0];
    ok = expect(full.ok() && f.kind == FilterFunction::Kind::DropShadow && f.offset_x == 2.0f &&
                    f.offset_y == -3.0f && f.sigma == 4.0f && !f.current_color &&
                    near(f.color.r, 1.0f) && near(f.color.a, 128.0f / 255.0f),
                "offsets, sigma and colour") &&
         ok;
    const FilterParseResult leading = parse_filter("drop-shadow(rgba(0, 0, 0, 0.4) 1px 2px)");
    ok = expect(leading.ok() && leading.filter.functions[0].sigma == 0.0f &&
                    near(leading.filter.functions[0].color.a, 0.4f),
                "colour first, with commas inside rgba(), and a zero blur") &&
         ok;
    ok = expect(parse_filter("drop-shadow(1px 1px)").filter.functions[0].current_color,
                "an omitted colour is currentcolor") &&
         ok;
    ok = expect(parse_filter("drop-shadow(1px 1px currentColor)").filter.functions[0].current_color,
                "so is the keyword") &&
         ok;
    return ok;
}

bool drop_shadow_bounds() {
    // Issue #1512: `parse_length` narrowed a double to float after checking only the double, so a
    // value like `1e300` became `+inf` in float while `ok()` still returned true. The renderer
    // then cast that to int32 (`std::ceil(margin)`), which is UB. The narrowed value must be
    // finite the moment it is stored.
    bool ok = true;
    const FilterParseResult huge = parse_filter("drop-shadow(1e300px 0 red)");
    if (huge.ok()) {
        // If a finite clamped value is accepted instead of a rejection, every stored length must
        // be finite and inside the sane offset bound.
        const FilterFunction& f = huge.filter.functions[0];
        ok = expect(std::isfinite(f.offset_x) && std::isfinite(f.offset_y) &&
                        std::fabs(f.offset_x) <= 4096.0f && std::fabs(f.offset_y) <= 4096.0f,
                    "a huge drop-shadow offset is rejected or clamped finite") &&
             ok;
    } else {
        ok = expect(!huge.error.empty(), "a huge drop-shadow offset is rejected") && ok;
    }
    // A normal declaration is unchanged, and an offset past the bound (but finite) is clamped.
    const FilterParseResult normal = parse_filter("drop-shadow(4px 2px red)");
    ok = expect(normal.ok() && normal.filter.functions[0].offset_x == 4.0f &&
                    normal.filter.functions[0].offset_y == 2.0f,
                "a normal drop-shadow still parses") &&
         ok;
    const FilterParseResult far = parse_filter("drop-shadow(100000px -50000px 3px red)");
    ok = expect(far.ok() && std::isfinite(far.filter.functions[0].offset_x) &&
                    std::isfinite(far.filter.functions[0].offset_y) &&
                    std::fabs(far.filter.functions[0].offset_x) <= 4096.0f &&
                    std::fabs(far.filter.functions[0].offset_y) <= 4096.0f &&
                    near(far.filter.functions[0].sigma, 3.0f),
                "a finite but oversized offset is clamped to the bound") &&
         ok;
    // A blur used to fold sigma in float, so a huge blur length could also reach the renderer;
    // the narrowed length is finite and the bound holds there too.
    const FilterParseResult huge_blur = parse_filter("blur(1e300px)");
    ok = expect(!huge_blur.ok() || std::isfinite(huge_blur.filter.functions[0].sigma),
                "a huge blur sigma is rejected or finite") &&
         ok;
    return ok;
}

bool lists_and_noops() {
    bool ok = true;
    const FilterParseResult chain = parse_filter("blur(1px) drop-shadow(1px 1px red) blur(2px)");
    ok = expect(chain.ok() && chain.filter.count == 3, "three functions keep their order") && ok;
    ok = expect(parse_filter("none").ok() && parse_filter("none").filter.none(), "none") && ok;
    ok = expect(parse_filter("blur(0)").ok() && parse_filter("blur(0)").filter.none(),
                "blur(0) is dropped") &&
         ok;
    ok = expect(parse_filter("drop-shadow(5px 5px transparent)").filter.none(),
                "an invisible unblurred shadow is dropped") &&
         ok;
    ok = expect(parse_filter("blur(0) blur(2px) blur(0)").filter.count == 1,
                "no-ops vanish mid-list") &&
         ok;
    return ok;
}

bool rejects() {
    bool ok = true;
    for (const char* value :
         {"",
          "blur()",
          "blur(-1px)",
          "blur(2em)",
          "blur(50%)",
          "brightness(-1)",
          "sepia(1px)",
          "url(#f)",
          "hue-rotate(10)",
          "grayscale(1 2)",
          "opacity(none)",
          "blur",
          "blur(2px",
          "drop-shadow()",
          "drop-shadow(1px)",
          "drop-shadow(1px 1px 1px 1px)",
          "drop-shadow(1px 1px -1px red)",
          "drop-shadow(1px 1px red blue)",
          "drop-shadow(1px 1px notacolour)",
          "blur(1px) , blur(2px)",
          "blur(1px) drop-shadow(1px 1px 1px red) blur(1px) drop-shadow(1px 1px 1px red)"}) {
        const FilterParseResult parsed = parse_filter(value);
        ok = expect(!parsed.ok() && !parsed.error.empty(), std::string("rejected: ") + value) && ok;
    }
    const FilterParseResult unknown = parse_filter("blur(1px) drop-shadow(1px 1px) url(#f)");
    return expect(unknown.token == "url", "the diagnostic names the function") && ok;
}

bool registry_and_supports() {
    PropertyRegistry registry;
    Declaration valid;
    valid.property = "filter";
    valid.value = "blur(4px)";
    bool ok = expect(registry.expand(valid).diagnostics.empty(), "a valid filter is accepted");
    Declaration invalid = valid;
    invalid.value = "blur(4px) url(#f)";
    const PropertyExpansionResult result = registry.expand(invalid);
    ok = expect(result.declarations.empty() && result.diagnostics.size() == 1 &&
                    result.diagnostics[0].kind == StyleDiagnosticKind::UnsupportedValue &&
                    result.diagnostics[0].message.find("url") != std::string::npos,
                "an unsupported function drops the whole declaration with one diagnostic") &&
         ok;
    const auto supported = [&registry](const char* condition) {
        const SupportsParseResult parsed = parse_supports_condition(condition);
        return parsed.ok && evaluate_supports(parsed.condition, registry);
    };
    ok = expect(supported("(filter: drop-shadow(1px 1px 2px black))") &&
                    supported("(filter: sepia(1))") && !supported("(filter: sepia(-1))"),
                "@supports is as strict as the validator") &&
         ok;
    return ok;
}

// A `var()` colour inside `drop-shadow()` is judged at computed-value time, not rejected at parse
// time (issue #1883): the declaration survives and the substituted text is a valid filter.
bool var_inside_drop_shadow() {
    PropertyRegistry registry;
    Declaration declaration;
    declaration.property = "filter";
    declaration.value = "drop-shadow(0 0 4px var(--glow, #123456)) blur(2px)";
    const PropertyExpansionResult result = registry.expand(declaration);
    bool ok = expect(result.diagnostics.empty() && result.declarations.size() == 1,
                     "a var() colour keeps the filter declaration");
    declaration.property = "backdrop-filter";
    declaration.value = "blur(var(--r))";
    ok = expect(registry.expand(declaration).declarations.size() == 1,
                "a var() argument keeps the backdrop-filter declaration") &&
         ok;

    const CompiledStyleSheet sheet =
        compile_stylesheet("#t { --glow: #ff0000; filter: drop-shadow(1px 2px 3px var(--glow)); }");
    StyleNode node;
    node.set_tag("view");
    node.set_id("t");
    std::vector<StyleDiagnostic> diagnostics;
    const ComputedStyle computed = compute_style(nullptr, sheet.cascade(node), &diagnostics,
                                                 nullptr, &sheet.property_registrations());
    const auto value = computed.find("filter");
    ok = expect(sheet.diagnostics().empty() && diagnostics.empty(), "no diagnostics") && ok;
    ok = expect(value != nullptr && value->find("var(") == std::string::npos &&
                    parse_filter(*value).ok() && !parse_filter(*value).filter.none(),
                "the computed filter is the substituted, valid list") &&
         ok;
    return ok;
}

} // namespace

int main() {
    const bool ok = blur_forms() && drop_shadow_forms() && drop_shadow_bounds() &&
                    lists_and_noops() && rejects() && registry_and_supports() &&
                    var_inside_drop_shadow();
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "filter_value: ok\n";
    return 0;
}
