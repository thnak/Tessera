// SPDX-License-Identifier: MIT
//
// ADR-140 sections 1 and 2 (#1796): the compiled/interpreted tier flag, the compiled-tier
// `TESSERA_TIER_DYNAMIC_*` diagnostics, the additive IR `dynamicFeatures` list and a whole
// interpreted component lowered with dynamic expressions. The direct evaluator cases live in
// interpreter_tier_eval_tests.cpp (split for the 500-line limit).

#include "jsx_test_util.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/ir_json.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/expression_lowering.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace jsx = tessera::compiler::jsx;
namespace rules = tessera::compiler::rules;
namespace lowering = tessera::compiler::lowering;
namespace ir = tessera::compiler::ir;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "interpreter_tier: " << message << "\n";
        ++failures;
    }
}

bool has_diag(const std::vector<jsx::Diagnostic>& diagnostics, std::string_view code) {
    for (const jsx::Diagnostic& diagnostic : diagnostics) {
        if (diagnostic.code == code) {
            return true;
        }
    }
    return false;
}

std::string codes_of(const std::vector<jsx::Diagnostic>& diagnostics) {
    std::string out;
    for (const jsx::Diagnostic& diagnostic : diagnostics) {
        out += std::string(diagnostic.code) + ";";
    }
    return out;
}

jsx::ModuleParseResult parse_tier(std::string_view source, jsx::Tier tier) {
    jsx::FrontEndOptions options;
    options.tier = tier;
    return jsx::parse_module(source, {}, options);
}

std::vector<jsx::Diagnostic> analyze_text(std::string_view source, jsx::Tier tier) {
    jsx::ModuleParseResult parsed = parse_tier(source, tier);
    if (!parsed.root) {
        return parsed.diagnostics;
    }
    const jsx::SourceMap map(source);
    rules::AnalyzedModule analyzed = rules::analyze_module(*parsed.root, map);
    std::vector<jsx::Diagnostic> all = parsed.diagnostics;
    all.insert(all.end(), analyzed.diagnostics.begin(), analyzed.diagnostics.end());
    return all;
}

const char* kDynamicModule = "type Box = { n: int };\n"
                             "type Pair = [int, string];\n"
                             "function isBox(v: unknown): v is Box {\n"
                             "  return typeof v === \"object\";\n"
                             "}\n"
                             "const box = null as unknown as Box;\n"
                             "const flag = Array.isArray(box);\n";

void test_tier_flag_and_dynamic_features() {
    const jsx::ModuleParseResult compiled = jsx::parse_module("type Box = { n: int };\n");
    check(compiled.root != nullptr && compiled.root->tier == jsx::Tier::Compiled,
          "the default unit tier is compiled");
    check(compiled.root != nullptr && compiled.root->dynamic_features.empty(),
          "a common-subset unit carries no dynamic features");

    const jsx::ModuleParseResult interpreted = parse_tier(kDynamicModule, jsx::Tier::Interpreted);
    check(interpreted.ok(),
          "the interpreted tier parses the dynamic module: " + codes_of(interpreted.diagnostics));
    if (!interpreted.root) {
        return;
    }
    check(interpreted.root->tier == jsx::Tier::Interpreted,
          "the unit tier is recorded as interpreted");
    const std::vector<std::string> parsed_expected{"array-is-array", "tuple", "type-guard",
                                                   "typeof", "unknown"};
    check(
        interpreted.root->dynamic_features == parsed_expected,
        "the parser lists the dynamic features it recognised, sorted and unique: " + [&] {
            std::string out;
            for (const std::string& feature : interpreted.root->dynamic_features) {
                out += feature + ",";
            }
            return out;
        }());

    const jsx::SourceMap map(kDynamicModule);
    rules::AnalyzedModule analyzed = rules::analyze_module(*interpreted.root, map);
    check(!analyzed.has_errors(), "the interpreted dynamic module has no analysis errors: " +
                                      codes_of(analyzed.diagnostics));
    check(analyzed.dynamic_features.size() == 1 && analyzed.dynamic_features[0] == "cast",
          "the rules pass reports the declared-type cast as a dynamic feature in the interpreted "
          "tier");

    // A common primitive assertion remains a no-op in both tiers.
    const jsx::ModuleParseResult common =
        parse_tier("const n = x as int;\n", jsx::Tier::Interpreted);
    check(common.ok() && common.root != nullptr && common.root->dynamic_features.empty(),
          "`as int` is a common assertion, not a dynamic feature");
}

void test_compiled_tier_diagnostics() {
    const char* sources[] = {
        "type T = [int, string];\n",
        "type U = unknown;\n",
        "const f = typeof x;\n",
        "const g = Array.isArray(x);\n",
        "function isDog(v: int): v is Dog { return true; }\n",
        "type Box = { n: int };\nconst b = 1 as Box;\n",
    };
    const char* codes[] = {
        "TESSERA_TIER_DYNAMIC_TUPLE",      "TESSERA_TIER_DYNAMIC_UNKNOWN",
        "TESSERA_TIER_DYNAMIC_TYPEOF",     "TESSERA_TIER_DYNAMIC_ARRAY_IS_ARRAY",
        "TESSERA_TIER_DYNAMIC_TYPE_GUARD", "TESSERA_TIER_DYNAMIC_CAST",
    };
    for (std::size_t i = 0; i < std::size(sources); ++i) {
        const std::vector<jsx::Diagnostic> diagnostics =
            analyze_text(sources[i], jsx::Tier::Compiled);
        check(has_diag(diagnostics, codes[i]), std::string(codes[i]) +
                                                   " is reported in compiled mode (saw " +
                                                   codes_of(diagnostics) + ")");
        bool names_feature = false;
        for (const jsx::Diagnostic& diagnostic : diagnostics) {
            if (diagnostic.code == codes[i] &&
                diagnostic.message.find("interpreted tier only") != std::string::npos) {
                names_feature = true;
            }
        }
        check(names_feature, std::string(codes[i]) + " names the feature and the tier");
    }
    const std::vector<jsx::Diagnostic> common =
        analyze_text("type Box = { n: int };\nconst b = 1 as int;\n", jsx::Tier::Compiled);
    check(!has_diag(common, "TESSERA_TIER_DYNAMIC_CAST"),
          "a primitive assertion stays common in compiled mode");
}

// Parses one interpreted module and lowers its named top-level initializer.
void test_interpreted_component_lowering() {
    const char* source = "type Box = { n: int };\n"
                         "type Props = { value: unknown };\n"
                         "function isBox(v: unknown): v is Box {\n"
                         "  return typeof v === \"object\" && v.kind === \"dog\";\n"
                         "}\n"
                         "function App(props: Props) {\n"
                         "  const [n, setN] = useState<int>(0);\n"
                         "  return <View>\n"
                         "    <Text>{typeof props.value}</Text>\n"
                         "    <Text>{isBox(props.value) ? \"box\" : \"no\"}</Text>\n"
                         "    <Text>{Array.isArray(props.value) ? \"array\" : \"no\"}</Text>\n"
                         "    <Text>{props.value as Box}</Text>\n"
                         "    <Button onClick={() => setN(1)} />\n"
                         "  </View>;\n"
                         "}\n";
    const jsx::ModuleParseResult parsed = parse_tier(source, jsx::Tier::Interpreted);
    check(parsed.ok(), "the interpreted component parses: " + codes_of(parsed.diagnostics));
    if (!parsed.root) {
        return;
    }
    const jsx::SourceMap map(source);
    rules::AnalyzedModule analyzed = rules::analyze_module(*parsed.root, map);
    check(!analyzed.has_errors(),
          "the interpreted component analyses: " + codes_of(analyzed.diagnostics));
    lowering::ModuleSource module_source{"ui/Dynamic.tsx", parsed.root.get(), &analyzed, &map};
    const std::vector<lowering::ModuleSource> sources{module_source};
    auto lowered = lowering::lower_project(sources, "dynamic");
    check(lowered.has_value(), "the interpreted component lowers: " +
                                   (lowered ? std::string() : codes_of(lowered.error())));
    if (!lowered) {
        return;
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    module.types = std::move(lowered->types);
    module.dynamic_features = std::move(lowered->dynamic_features);
    check(tessera::compiler::ids::assign_identity(module, "dynamic").has_value(),
          "identity assigns for the interpreted component");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(),
          "the interpreted component IR validates: " +
              (diagnostics.empty() ? std::string() : diagnostics.front().message));
    const auto found =
        std::find_if(module.components.begin(), module.components.end(),
                     [](const ir::Component& component) { return component.name == "App"; });
    check(found != module.components.end(), "the lowered module has App");
    if (found == module.components.end()) {
        return;
    }
    bool has_typeof = false;
    bool has_guard = false;
    bool has_is_array = false;
    bool has_cast = false;
    for (const ir::Node& child : found->root.children) {
        if (!child.text) {
            continue;
        }
        // A Text child's expression is lowered to a one-part template.
        const ir::Expr* text = child.text.get();
        if (text->kind == ir::ExprKind::Template && text->parts.size() == 1 &&
            text->parts[0].expr) {
            text = text->parts[0].expr.get();
        }
        if (text->kind == ir::ExprKind::Unary && text->op == "typeof") {
            has_typeof = true;
        }
        if (text->kind == ir::ExprKind::CheckCast && text->type == "Box") {
            has_cast = true;
        }
        if (text->kind == ir::ExprKind::Conditional && text->operands.size() == 3) {
            const ir::Expr& test = *text->operands[0];
            if (test.kind == ir::ExprKind::TypeGuard) {
                has_guard = true;
            }
            if (test.kind == ir::ExprKind::Call && test.id == "isArray") {
                has_is_array = true;
            }
        }
    }
    check(has_typeof, "the component's Text lowers typeof");
    check(has_guard, "the component's condition lowers the user type guard");
    check(has_is_array, "the component's condition lowers Array.isArray");
    check(has_cast, "the component's Text lowers the checked cast");
}

void add_ir_from_lowered(ir::IrModule& module, const lowering::LoweredModule& lowered) {
    module.name = "factory";
    module.dynamic_features = lowered.dynamic_features;
}

void test_ir_dynamic_features() {
    const jsx::ModuleParseResult parsed = parse_tier(kDynamicModule, jsx::Tier::Interpreted);
    if (!parsed.root) {
        check(false, "the dynamic module parses for lowering");
        return;
    }
    const jsx::SourceMap map(kDynamicModule);
    rules::AnalyzedModule analyzed = rules::analyze_module(*parsed.root, map);
    lowering::ModuleSource source{"ui/Dynamic.tsx", parsed.root.get(), &analyzed, &map};
    const std::vector<lowering::ModuleSource> sources{source};
    const auto lowered = lowering::lower_project(sources, "factory");
    check(lowered.has_value(), "the interpreted dynamic module lowers: " +
                                   (lowered ? std::string() : codes_of(lowered.error())));
    if (!lowered) {
        return;
    }
    const std::vector<std::string> expected{"array-is-array", "cast",   "tuple",
                                            "type-guard",     "typeof", "unknown"};
    check(lowered->dynamic_features == expected,
          "the lowered module carries the union of dynamic features");
    ir::IrModule module;
    add_ir_from_lowered(module, *lowered);
    const std::string json = ir::write_ir_json(module);
    check(json.find("\"dynamicFeatures\"") != std::string::npos &&
              json.find("\"array-is-array\"") != std::string::npos &&
              json.find("\"type-guard\"") != std::string::npos,
          "the IR JSON writes the additive dynamicFeatures list");
    check(ir::validate(module).empty(), "a module with dynamicFeatures validates");

    // A common-subset module writes no dynamicFeatures field at all.
    ir::IrModule plain;
    plain.name = "plain";
    check(ir::write_ir_json(plain).find("\"dynamicFeatures\"") == std::string::npos,
          "an empty dynamic feature list is omitted from the IR JSON");
}

} // namespace

int main() {
    test_tier_flag_and_dynamic_features();
    test_compiled_tier_diagnostics();
    test_interpreted_component_lowering();
    test_ir_dynamic_features();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "interpreter_tier: ok\n";
    return 0;
}
