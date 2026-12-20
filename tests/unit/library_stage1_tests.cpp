// SPDX-License-Identifier: MIT

// The stage-1 foundations and layout components (issue #1063, docs/specs/components/{Heading,
// Divider, Spacer, Card, Stack}.md): each TSX source lowers through the ordinary path, declares
// its props with defaults, validates and generates C++, and each sheet styles its classes. The
// Settings starter consumes Card, Stack, Heading, Divider and Spacer and keeps none of the
// replaced fake View classes, and the ProgressBar track fills its container (#1167).

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <cstdint>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#ifndef TESSERA_UI_PACKAGE_DIR
#error "TESSERA_UI_PACKAGE_DIR must be defined by the build"
#endif
#ifndef TESSERA_SETTINGS_PAGE
#error "TESSERA_SETTINGS_PAGE must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

bool contains(std::string_view text, std::string_view needle) {
    return text.find(needle) != std::string_view::npos;
}

std::string props_signature(const ir::Component& component) {
    std::string props;
    for (const ir::Prop& prop : component.props) {
        props += prop.name + ":" + prop.type + (prop.default_value ? "=" : "") + " ";
    }
    return props;
}

const ir::Expr* prop_value(const ir::Component& component, std::string_view name) {
    for (const ir::Prop& prop : component.props) {
        if (prop.name == name) {
            return prop.default_value.get();
        }
    }
    return nullptr;
}

std::optional<std::string> literal_text(const ir::Expr* expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    const auto* text = std::get_if<std::string>(&expr->literal);
    return text == nullptr ? std::nullopt : std::optional<std::string>(*text);
}

std::optional<std::int64_t> literal_int(const ir::Expr* expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    const auto* value = std::get_if<std::int64_t>(&expr->literal);
    return value == nullptr ? std::nullopt : std::optional<std::int64_t>(*value);
}

std::optional<bool> literal_bool(const ir::Expr* expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    const auto* value = std::get_if<bool>(&expr->literal);
    return value == nullptr ? std::nullopt : std::optional<bool>(*value);
}

// The literal string of a node prop (`role`, `className`, ...), or empty when it is missing or
// an expression.
std::string node_literal(const ir::Node& node, const char* name) {
    const auto found = node.props.find(name);
    if (found == node.props.end()) {
        return {};
    }
    return literal_text(found->second.get()).value_or(std::string());
}

// The one-line expression JSON of a node prop; template literals contain their text parts.
std::string node_expr(const ir::Node& node, const char* name) {
    const auto found = node.props.find(name);
    return found == node.props.end() ? std::string() : expr_text(found->second.get());
}

// Lowers one TSX source, assigns identity, validates and generates C++ (the ordinary path, so
// the result depends only on the committed source).
bool lower_and_generate(const std::string& dir, const char* file, const char* name,
                        std::string& generated_source) {
    const std::string text = read_file(dir + "/" + file);
    check(!text.empty(), std::string(file) + " is readable");
    auto fixture = parse_file(std::string("packages/tessera-ui/") + file, text);
    auto result = lowering::lower_module(fixture->module_source(), name);
    check(result.has_value(), std::string(name) + " lowers: " + first_message(result));
    if (!result) {
        return false;
    }
    const ir::Component* component = find_component(*result, name);
    check(component != nullptr, std::string("the ") + name + " component exists");
    if (component == nullptr) {
        return false;
    }
    check(component->state.empty() && component->handlers.empty() && component->effects.empty() &&
              component->refs.empty() && component->animated_values.empty(),
          std::string(name) + " is presentational");

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(),
          std::string(name) + " identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), std::string(name) + " validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const auto generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(), std::string(name) + " generates C++: " +
                                     (generated ? std::string() : generated.error().front()));
    if (!generated) {
        return false;
    }
    generated_source.clear();
    for (const codegen::GeneratedFile& generated_file : *generated) {
        generated_source += generated_file.text;
    }
    return true;
}

// The lowered component for a source, or nullptr when lowering failed. Returned by value in a
// container so the test can inspect it after the helper returns.
std::optional<ir::Component> lower_component(const std::string& dir, const char* file,
                                             const char* name) {
    const std::string text = read_file(dir + "/" + file);
    auto fixture = parse_file(std::string("packages/tessera-ui/") + file, text);
    auto result = lowering::lower_module(fixture->module_source(), name);
    if (!result) {
        return std::nullopt;
    }
    for (ir::Component& component : result->components) {
        if (component.name == name) {
            return std::move(component);
        }
    }
    return std::nullopt;
}

// Whether the rule starting at `selector` (up to the closing brace) contains `needle`.
bool rule_contains(std::string_view css, std::string_view selector, std::string_view needle) {
    const std::size_t at = css.find(selector);
    if (at == std::string_view::npos) {
        return false;
    }
    const std::size_t end = css.find('}', at);
    if (end == std::string_view::npos) {
        return false;
    }
    return contains(css.substr(at, end - at), needle);
}

} // namespace

int main() {
    const std::string dir = TESSERA_UI_PACKAGE_DIR;

    // Heading: one heading at `level` (default 2), styled by the level class.
    {
        std::string generated;
        const bool lowered = lower_and_generate(dir, "Heading.tsx", "Heading", generated);
        check(lowered, "Heading lowers and generates");
        const std::optional<ir::Component> heading = lower_component(dir, "Heading.tsx", "Heading");
        check(heading.has_value(), "Heading component is readable");
        if (heading) {
            check(props_signature(*heading) == "level:int= children:children ",
                  "Heading props: " + props_signature(*heading));
            check(literal_int(prop_value(*heading, "level")) == std::optional<std::int64_t>(2),
                  "Heading level defaults to 2");
            const ir::Node& root = heading->root;
            check(root.kind == ir::NodeKind::View, "Heading root is a View");
            check(node_literal(root, "role") == "heading", "Heading has the heading role");
            check(contains(node_expr(root, "aria-level"), "level"),
                  "Heading aria-level follows the level prop");
            check(contains(node_expr(root, "className"), "thd") &&
                      contains(node_expr(root, "className"), "thd-"),
                  "Heading carries the thd level class");
            check(root.children.size() == 1, "Heading wraps the children slot");
        }
        check(contains(generated, "AriaRole::Heading") && contains(generated, "AriaKey::Level"),
              "generated Heading applies the role and aria-level");
    }

    // Divider: a hidden presentation box, horizontal or vertical.
    {
        std::string generated;
        check(lower_and_generate(dir, "Divider.tsx", "Divider", generated), "Divider generates");
        const std::optional<ir::Component> divider = lower_component(dir, "Divider.tsx", "Divider");
        check(divider.has_value(), "Divider component is readable");
        if (divider) {
            check(props_signature(*divider) == "orientation:string= ",
                  "Divider props: " + props_signature(*divider));
            check(literal_text(prop_value(*divider, "orientation")) ==
                      std::optional<std::string>("horizontal"),
                  "Divider orientation defaults to horizontal");
            const ir::Node& root = divider->root;
            check(root.kind == ir::NodeKind::View, "Divider root is a View");
            check(node_literal(root, "role") == "presentation", "Divider is presentation");
            const auto hidden = root.props.find("aria-hidden");
            check(hidden != root.props.end() &&
                      literal_bool(hidden->second.get()) == std::optional<bool>(true),
                  "Divider is aria-hidden");
            check(contains(node_expr(root, "className"), "tdiv") &&
                      contains(node_expr(root, "className"), "tdiv-"),
                  "Divider carries the tdiv orientation class");
            check(root.children.empty(), "Divider has no children");
        }
        check(contains(generated, "AriaRole::Presentation") &&
                  contains(generated, "AriaKey::Hidden"),
              "generated Divider is hidden presentation");
    }

    // Spacer: an empty grown presentation box.
    {
        std::string generated;
        check(lower_and_generate(dir, "Spacer.tsx", "Spacer", generated), "Spacer generates");
        const std::optional<ir::Component> spacer = lower_component(dir, "Spacer.tsx", "Spacer");
        check(spacer.has_value(), "Spacer component is readable");
        if (spacer) {
            check(spacer->props.empty(), "Spacer declares no props");
            const ir::Node& root = spacer->root;
            check(root.kind == ir::NodeKind::View, "Spacer root is a View");
            check(node_literal(root, "role") == "presentation", "Spacer is presentation");
            check(node_literal(root, "className") == "tspc", "Spacer carries the tspc class");
            check(root.children.empty(), "Spacer has no children");
        }
        check(contains(generated, "tspc") && contains(generated, "AriaRole::Presentation"),
              "generated Spacer sets the class and presentation role");
    }

    // Card: a surface with an optional title and one body column.
    {
        std::string generated;
        check(lower_and_generate(dir, "Card.tsx", "Card", generated), "Card generates");
        const std::optional<ir::Component> card = lower_component(dir, "Card.tsx", "Card");
        check(card.has_value(), "Card component is readable");
        if (card) {
            check(props_signature(*card) == "title:string= variant:string= children:children ",
                  "Card props: " + props_signature(*card));
            check(literal_text(prop_value(*card, "title")) == std::optional<std::string>(""),
                  "Card title defaults to empty");
            check(literal_text(prop_value(*card, "variant")) ==
                      std::optional<std::string>("raised"),
                  "Card variant defaults to raised");
            const ir::Node& root = card->root;
            check(root.kind == ir::NodeKind::View, "Card root is a View");
            check(root.props.find("role") == root.props.end(), "Card carries no role");
            check(contains(node_expr(root, "className"), "tcard") &&
                      contains(node_expr(root, "className"), "tcard-"),
                  "Card carries the tcard variant class");
            check(root.children.size() == 2, "Card has the conditional title and the body column");
        }
        check(contains(generated, "tcard-title") && contains(generated, "tcard-body"),
              "generated Card draws the title part and the body column");
    }

    // Stack: direction, token gap and cross-axis alignment.
    {
        std::string generated;
        check(lower_and_generate(dir, "Stack.tsx", "Stack", generated), "Stack generates");
        const std::optional<ir::Component> stack = lower_component(dir, "Stack.tsx", "Stack");
        check(stack.has_value(), "Stack component is readable");
        if (stack) {
            check(props_signature(*stack) ==
                      "direction:string= gap:string= align:string= children:children ",
                  "Stack props: " + props_signature(*stack));
            check(literal_text(prop_value(*stack, "direction")) ==
                      std::optional<std::string>("column"),
                  "Stack direction defaults to column");
            check(literal_text(prop_value(*stack, "gap")) == std::optional<std::string>("md"),
                  "Stack gap defaults to md");
            check(literal_text(prop_value(*stack, "align")) ==
                      std::optional<std::string>("stretch"),
                  "Stack align defaults to stretch");
            const ir::Node& root = stack->root;
            check(root.kind == ir::NodeKind::View, "Stack root is a View");
            check(root.props.find("role") == root.props.end(), "Stack carries no role");
            check(contains(node_expr(root, "className"), "tstk") &&
                      contains(node_expr(root, "className"), "tstk-gap-") &&
                      contains(node_expr(root, "className"), "tstk-align-"),
                  "Stack carries direction, gap and align classes");
            check(root.children.size() == 1, "Stack wraps the children slot");
        }
        check(contains(generated, "tstk"), "generated Stack applies its classes");
    }

    // The stylesheets own the classes the components set.
    const std::string layout_css = read_file(dir + "/layout.css");
    check(!layout_css.empty(), "layout.css is readable");
    for (const char* rule :
         {".thd", ".thd-1", ".thd-2", ".thd-3", ".tspc", ".tstk-column", ".tstk-row",
          ".tstk-gap-none", ".tstk-gap-sm", ".tstk-gap-md", ".tstk-gap-lg", ".tstk-align-start",
          ".tstk-align-center", ".tstk-align-stretch", "Spacer,", "Stack {"}) {
        check(contains(layout_css, rule), std::string("layout.css styles ") + rule);
    }
    const std::string divider_css = read_file(dir + "/divider.css");
    check(contains(divider_css, ".tdiv ") && contains(divider_css, ".tdiv-horizontal") &&
              contains(divider_css, ".tdiv-vertical"),
          "divider.css styles both orientations");
    const std::string card_css = read_file(dir + "/card.css");
    check(contains(card_css, ".tcard ") && contains(card_css, ".tcard-flat") &&
              contains(card_css, ".tcard-title") && contains(card_css, ".tcard-body"),
          "card.css styles the surface, variant, title and body");

    // The ProgressBar track fills the available width (#1167), never a fixed 240 px track.
    const std::string progress_css = read_file(dir + "/progress.css");
    check(!progress_css.empty(), "progress.css is readable");
    check(rule_contains(progress_css, ".tprg,", "width: 100%;"),
          "ProgressBar wrapper fills its container");
    check(rule_contains(progress_css, ".tprg-track,", "width: 100%;"),
          "ProgressBar track fills its wrapper");
    check(!contains(progress_css, "240px"), "ProgressBar has no fixed track width");

    // The Settings starter consumes the library components and none of the replaced fake classes.
    const std::string settings = read_file(TESSERA_SETTINGS_PAGE);
    check(!settings.empty(), "SettingsPage.tsx is readable");
    for (const char* import :
         {"import { Card } from \"./Card\";", "import { Divider } from \"./Divider\";",
          "import { Heading } from \"./Heading\";", "import { Spacer } from \"./Spacer\";",
          "import { Stack } from \"./Stack\";"}) {
        check(contains(settings, import), std::string("SettingsPage imports ") + import);
    }
    for (const char* usage :
         {"<Card>", "<Stack", "<Heading", "<Divider", "<Spacer", "<ProgressBar", "<Text"}) {
        check(contains(settings, usage), std::string("SettingsPage uses ") + usage);
    }
    for (const char* fake :
         {"s-title", "s-heading", "s-rule", "s-spacer", "s-card", "s-section", "s-row"}) {
        check(!contains(settings, fake),
              std::string("SettingsPage no longer uses the fake class ") + fake);
    }

    return jsx_test::finish("library stage 1");
}
