// SPDX-License-Identifier: MIT
//
// `<Overlay>` stable-id anchor, missing-anchor fallback and spotlight props (issue #1616,
// docs/specs/jsx-intrinsics-v1/elements-other.md section 4.2): lowering, validation, generated C++
// and rejections of bad literal values.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <string>
#include <string_view>
#include <variant>

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

constexpr std::string_view kSource =
    "export function Fly({ target }: { target: string }) {\n"
    "  const [open, setOpen] = useState<bool>(false);\n"
    "  return (\n"
    "    <View>\n"
    "      <Overlay open={open} anchorId={target} anchorFallback=\"center\" layer=\"modal\"\n"
    "               side=\"bottom\" align=\"center\" gap={8} focus=\"content\" ring cutout\n"
    "               spotlightPadding={4} ringWidth={3} id=\"tour\"\n"
    "               onDismiss={() => setOpen(false)}>\n"
    "        <View><Text>Step</Text></View>\n"
    "      </Overlay>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

ir::IrModule into_module(lowering::LoweredModule&& lowered) {
    ir::IrModule module;
    module.name = std::move(lowered.name);
    module.components = std::move(lowered.components);
    module.bindings = std::move(lowered.bindings);
    module.stylesheets = std::move(lowered.stylesheets);
    module.types = std::move(lowered.types);
    return module;
}

std::string validation_codes(ir::IrModule& module) {
    check(ids::assign_identity(module, "overlay-spotlight").has_value(), "identity assigns");
    std::string out;
    for (const auto& diagnostic : ir::validate(module)) {
        out += diagnostic.code + ";";
    }
    return out;
}

std::optional<ir::IrModule> lower_source(std::string_view source) {
    Project project;
    project.add(parse_file("ui/Fly.tsx", std::string(source)));
    auto result = project.lower("fly");
    check(result.has_value(), "the fixture lowers: " + first_message(result));
    if (!result) {
        return std::nullopt;
    }
    return into_module(std::move(*result));
}

const ir::Node* find_overlay(const ir::Node& node) {
    if (node.kind == ir::NodeKind::Overlay) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = find_overlay(child)) {
            return found;
        }
    }
    return nullptr;
}

const ir::Expr* prop(const ir::Node& node, std::string_view name) {
    const auto found = node.props.find(std::string(name));
    return found == node.props.end() ? nullptr : found->second.get();
}

std::string literal_text(const ir::Expr* expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return "<none>";
    }
    if (const auto* text = std::get_if<std::string>(&expr->literal)) {
        return *text;
    }
    if (const auto* whole = std::get_if<std::int64_t>(&expr->literal)) {
        return std::to_string(*whole);
    }
    if (const auto* real = std::get_if<double>(&expr->literal)) {
        return std::to_string(*real);
    }
    if (const auto* flag = std::get_if<bool>(&expr->literal)) {
        return *flag ? "true" : "false";
    }
    return "<other>";
}

// The first diagnostic code of a component body that must not lower; empty when accepted.
std::string first_error(const std::string& overlay_attrs) {
    const std::string text = "export function A() {\n"
                             "  const [open, setOpen] = useState<bool>(false);\n"
                             "  const target = \"save\";\n"
                             "  return <View><Overlay open={open} " +
                             overlay_attrs +
                             " onDismiss={() => setOpen(false)}><View /></Overlay></View>;\n"
                             "}\n";
    const auto fixture = parse_file_raw("ui/A.tsx", text);
    if (!fixture->parsed.ok()) {
        return "parse:" + (fixture->parsed.diagnostics.empty()
                               ? std::string()
                               : std::string(fixture->parsed.diagnostics.front().code));
    }
    if (fixture->analyzed.has_errors()) {
        return "analysis:" + std::string(fixture->analyzed.diagnostics.front().code);
    }
    const auto source = fixture->module_source();
    auto lowered = lowering::lower_module(source, "m");
    if (!lowered) {
        return std::string(lowered.error().front().code);
    }
    ir::IrModule module = into_module(std::move(*lowered));
    const std::string codes = validation_codes(module);
    return codes.empty() ? std::string() : codes.substr(0, codes.find(';'));
}

void test_lowering_and_codegen() {
    auto module = lower_source(kSource);
    if (!module) {
        return;
    }
    check_eq(validation_codes(*module), "", "the spotlight overlay module validates");
    const ir::Node* overlay = find_overlay(module->components.front().root);
    check(overlay != nullptr, "the Overlay node is present");
    if (overlay == nullptr) {
        return;
    }
    const ir::Expr* anchor_id = prop(*overlay, "anchorId");
    check(anchor_id != nullptr && anchor_id->kind != ir::ExprKind::Literal,
          "anchorId stays an expression when bound to a prop");
    check_eq(literal_text(prop(*overlay, "anchorFallback")), "center", "anchorFallback token");
    check_eq(literal_text(prop(*overlay, "ring")), "true", "ring is a literal boolean");
    check_eq(literal_text(prop(*overlay, "cutout")), "true", "cutout is a literal boolean");
    check_eq(literal_text(prop(*overlay, "spotlightPadding")), "4", "spotlightPadding");
    check_eq(literal_text(prop(*overlay, "ringWidth")), "3", "ringWidth");

    const auto generated = codegen::generate(*module, {}, std::nullopt);
    check(generated.has_value(), "the spotlight overlay generates C++");
    if (!generated) {
        return;
    }
    std::string text;
    for (const auto& file : *generated) {
        text += file.text;
    }
    const auto has = [&](std::string_view needle) {
        check(text.find(needle) != std::string::npos,
              "generated C++ contains `" + std::string(needle) + "`");
    };
    has("base.missing_anchor = tessera::ui::OverlayMissingAnchor::Center;");
    has("base.spotlight.ring = true;");
    has("base.spotlight.cutout = true;");
    has("base.spotlight.padding = 4.0f;");
    has("base.spotlight.ring_width = 3.0f;");
    has("_binding_->set_anchor_id(std::string(");
    const auto anchor_id_line = text.find("_binding_->set_anchor_id(std::string(");
    const auto update = text.find("_binding_->update(");
    check(anchor_id_line != std::string::npos && update != std::string::npos &&
              anchor_id_line < update,
          "anchorId is handed to the binding before the open edge");
}

void test_literal_anchor_id() {
    const auto module =
        lower_source("export function Fly() {\n"
                     "  const [open, setOpen] = useState<bool>(false);\n"
                     "  return (\n"
                     "    <View><Overlay open={open} anchorId=\"save\"><View /></Overlay></View>\n"
                     "  );\n"
                     "}\n");
    check(module.has_value(), "a literal anchorId lowers");
    if (!module) {
        return;
    }
    const ir::Node* overlay = find_overlay(module->components.front().root);
    check(overlay != nullptr && literal_text(prop(*overlay, "anchorId")) == "save",
          "a literal anchorId stays a literal string in the IR");
    const auto generated = codegen::generate(*module, {}, std::nullopt);
    check(generated.has_value(), "a literal anchorId generates C++");
    if (generated) {
        std::string text;
        for (const auto& file : *generated) {
            text += file.text;
        }
        check(text.find("base.anchor_id = \"save\";") != std::string::npos,
              "a literal anchorId is written into the static base");
        check(text.find("set_anchor_id(") == std::string::npos,
              "a literal anchorId emits no per-update setter");
    }
}

void test_rejections() {
    check_eq(first_error("anchorId={target} anchorFallback=\"center\" ring cutout "
                         "spotlightPadding={0} ringWidth={1}"),
             "", "the new props are accepted together");
    check_eq(first_error("anchorId=\"\" ring"), "TESSERA_IR_UNSUPPORTED",
             "an empty literal anchorId is refused");
    check_eq(first_error("anchorFallback=\"sideways\""), "TESSERA_IR_UNSUPPORTED",
             "anchorFallback is a closed token");
    check_eq(first_error("spotlightPadding={-1}"), "TESSERA_IR_UNSUPPORTED",
             "spotlightPadding is not negative");
    check_eq(first_error("ringWidth={-2}"), "TESSERA_IR_UNSUPPORTED", "ringWidth is not negative");
    check_eq(first_error("ring=\"yes\""), "TESSERA_IR_UNSUPPORTED", "ring is a boolean flag");
    check_eq(first_error("cutout={open}"), "TESSERA_IR_UNSUPPORTED", "cutout is a literal flag");
    check_eq(first_error("anchorFallback={target}"), "TESSERA_IR_UNSUPPORTED",
             "anchorFallback is a literal token");
    check_eq(first_error("ringWidth={open}"), "TESSERA_IR_UNSUPPORTED",
             "ringWidth is a numeric literal");
}

void test_validator_rules() {
    const auto mutated = [&](auto mutate) {
        auto copy = lower_source(kSource);
        if (!copy) {
            return std::string("lowering;");
        }
        ir::Node* overlay = const_cast<ir::Node*>(find_overlay(copy->components.front().root));
        if (overlay != nullptr) {
            mutate(*overlay);
        }
        return validation_codes(*copy);
    };
    check_eq(mutated([](ir::Node& node) { node.props["anchorId"] = ir::make_literal(""); }),
             "TESSERA_IR_OVERLAY;", "an empty literal anchorId is refused by the validator");
    check_eq(mutated([](ir::Node& node) { node.props["anchorId"] = ir::make_literal(true); }),
             "TESSERA_IR_OVERLAY;", "a non-string literal anchorId is refused");
    check_eq(mutated([](ir::Node& node) { node.props["ring"] = ir::make_ref("state::open"); }),
             "TESSERA_IR_OVERLAY;", "an expression ring is refused by the validator");
    check_eq(
        mutated([](ir::Node& node) { node.props["spotlightPadding"] = ir::make_literal("4"); }),
        "TESSERA_IR_OVERLAY;", "a non-numeric spotlightPadding is refused");
    check_eq(mutated([](ir::Node& node) { node.props["anchorFallback"] = ir::make_literal("x"); }),
             "", "the validator checks the literal kind, the lowerer the token set");
}

} // namespace

int main() {
    test_lowering_and_codegen();
    test_literal_anchor_id();
    test_rejections();
    test_validator_rules();
    return finish("lowering overlay spotlight tests");
}
