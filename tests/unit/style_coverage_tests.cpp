// SPDX-License-Identifier: MIT
//
// Style coverage (tools/codegen/style_coverage.hpp, ADR-088 slice 1): each construct a rule can use
// lands in the class the ADR names, and the report counts elements that need nothing at run time.

#include "style_coverage.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <string>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace cli = tessera::compiler::codegen::cli;
namespace style = tessera::ui::style;
using cli::RuleClass;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

// A template: a View with class "card" holding a Text with class "title" and a Text whose class is
// dynamic.
ir::IrModule card_module() {
    ir::IrModule module;
    ir::Component component;
    component.name = "Card";
    component.root.kind = ir::NodeKind::View;
    component.root.props["className"] = ir::make_literal(std::string("card"));
    ir::Node title;
    title.kind = ir::NodeKind::Text;
    title.props["className"] = ir::make_literal(std::string("title"));
    component.root.children.push_back(std::move(title));
    ir::Node dynamic;
    dynamic.kind = ir::NodeKind::Text;
    dynamic.props["className"] = ir::make_ref("state::tone");
    component.root.children.push_back(std::move(dynamic));
    module.components.push_back(std::move(component));
    return module;
}

cli::StyleCoverage run(const std::string& css) {
    const std::vector<style::PreparedStyleSheet> sheets{style::prepare_stylesheet(css)};
    return cli::analyze_style_coverage(card_module(), sheets);
}

std::size_t pairs(const cli::StyleCoverage& coverage, RuleClass value) {
    return coverage.pairs[static_cast<std::size_t>(value)];
}

void test_classes() {
    // Three elements: card (View), title (Text), tone (Text, dynamic class).
    const cli::StyleCoverage plain = run(".card { color: red; }");
    expect(plain.elements == 3 && plain.rules == 1, "three elements and one rule");
    expect(pairs(plain, RuleClass::StaticTrue) == 1, ".card is static-true for the card");
    expect(pairs(plain, RuleClass::StaticFalse) == 1, ".card cannot match the title");
    expect(pairs(plain, RuleClass::Dynamic) == 1, ".card on a dynamic className is dynamic");

    const cli::StyleCoverage by_tag = run("View { color: red; }");
    expect(pairs(by_tag, RuleClass::StaticTrue) == 1 && pairs(by_tag, RuleClass::StaticFalse) == 2,
           "a tag selector matches by kind name");

    const cli::StyleCoverage hover = run(".card:hover { color: red; }");
    expect(pairs(hover, RuleClass::State) == 1, ":hover is a state class");

    const cli::StyleCoverage media = run("@media (min-width: 600px) { .card { color: red; } }");
    expect(pairs(media, RuleClass::Env) == 1, "@media is an environment class");

    const cli::StyleCoverage descendant = run(".card .title { color: red; }");
    expect(pairs(descendant, RuleClass::StaticTrue) == 1,
           "a descendant satisfied inside the template is static-true");

    const cli::StyleCoverage outside = run(".dark .card { color: red; }");
    expect(pairs(outside, RuleClass::Context) == 1,
           "an ancestor the template does not have is context");

    const cli::StyleCoverage child = run(".card > .title { color: red; }");
    expect(pairs(child, RuleClass::StaticTrue) == 1, "a child combinator satisfied by the parent");

    const cli::StyleCoverage sibling = run(".title + .title { color: red; }");
    expect(pairs(sibling, RuleClass::Dynamic) >= 1, "a sibling combinator is dynamic");

    const cli::StyleCoverage attribute = run("View[data-x] { color: red; }");
    expect(pairs(attribute, RuleClass::Dynamic) >= 1, "an attribute selector is dynamic");

    const cli::StyleCoverage structural = run(".title:nth-child(2) { color: red; }");
    expect(pairs(structural, RuleClass::Dynamic) >= 1, ":nth-child is dynamic");
}

void test_report() {
    const cli::StyleCoverage coverage = run(".card { color: red; } .title { color: blue; }");
    // The dynamic-class element is not resolvable; the other two are.
    expect(coverage.elements == 3 && coverage.resolvable == 2, "two of three elements resolvable");
    const std::string text = cli::format_style_coverage(coverage);
    expect(text.find("elements resolvable at build time: 2 of 3 (67%)") != std::string::npos,
           "the report states the resolvable share");
    expect(text.find("not static: dynamic className") != std::string::npos,
           "the report names the reason");
    expect(cli::format_style_coverage(coverage) == text, "the report is deterministic");
}

} // namespace

int main() {
    test_classes();
    test_report();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "style_coverage tests passed\n";
    return 0;
}
