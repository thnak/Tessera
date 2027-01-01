// SPDX-License-Identifier: MIT
//
// The static stylesheet tables (ADR-120, slice 1): `corpus_tables.hpp` was generated at build time
// from the corpus CSS by the same writer the CLI uses, and compiled into this binary. The test
// proves what the writer promises: the tables materialize into exactly the prepared model that
// `prepare_stylesheet` builds from the source, symbols included (the header installed the names, so
// both sides intern to the same constants); the typed values are the ones the parser produces; and
// an `AppHost` styled from the tables lays a node out like one styled from the text.

#include "corpus_tables.hpp"
#include "static_stylesheet_corpus.hpp"
#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/static_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/stylesheet_blob.hpp"
#include "tessera/ui/style/values/typed_parse.hpp"

#include <array>
#include <cstddef>
#include <memory>

namespace {

namespace style = tessera::ui::style;
namespace testing = tessera::testing;
namespace ui = tessera::ui;

bool same_declarations(const std::vector<style::Declaration>& a,
                       const std::vector<style::Declaration>& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].property != b[i].property || a[i].value != b[i].value ||
            a[i].important != b[i].important || a[i].offset != b[i].offset) {
            return false;
        }
    }
    return true;
}

bool same_list(const style::SelectorList& a, const style::SelectorList& b);

bool same_compound(const style::CompoundSelector& a, const style::CompoundSelector& b) {
    if (a.tag != b.tag || a.id != b.id || a.classes != b.classes ||
        a.attributes.size() != b.attributes.size() || a.pseudos.size() != b.pseudos.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.attributes.size(); ++i) {
        const auto& x = a.attributes[i];
        const auto& y = b.attributes[i];
        if (x.name != y.name || x.op != y.op || x.value != y.value ||
            x.case_insensitive != y.case_insensitive) {
            return false;
        }
    }
    for (std::size_t i = 0; i < a.pseudos.size(); ++i) {
        const auto& x = a.pseudos[i];
        const auto& y = b.pseudos[i];
        if (x.name != y.name || x.argument != y.argument || x.pseudo_element != y.pseudo_element ||
            (x.nested == nullptr) != (y.nested == nullptr) ||
            (x.nested != nullptr && !same_list(*x.nested, *y.nested))) {
            return false;
        }
    }
    return true;
}

bool same_list(const style::SelectorList& a, const style::SelectorList& b) {
    if (a.selectors.size() != b.selectors.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.selectors.size(); ++i) {
        const auto& x = a.selectors[i];
        const auto& y = b.selectors[i];
        if (x.combinators != y.combinators || x.compounds.size() != y.compounds.size()) {
            return false;
        }
        for (std::size_t j = 0; j < x.compounds.size(); ++j) {
            if (!same_compound(x.compounds[j], y.compounds[j])) {
                return false;
            }
        }
    }
    return true;
}

bool same_media(const style::MediaQueryList& a, const style::MediaQueryList& b) {
    if (a.queries.size() != b.queries.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.queries.size(); ++i) {
        const auto& x = a.queries[i];
        const auto& y = b.queries[i];
        if (x.negated != y.negated || x.type != y.type ||
            x.conditions.size() != y.conditions.size()) {
            return false;
        }
        for (std::size_t j = 0; j < x.conditions.size(); ++j) {
            const auto& p = x.conditions[j];
            const auto& q = y.conditions[j];
            if (p.feature != q.feature || p.comparison != q.comparison || p.value != q.value ||
                p.upper_value != q.upper_value || p.upper_comparison != q.upper_comparison) {
                return false;
            }
        }
    }
    return true;
}

bool same_container(const style::ContainerQuery& a, const style::ContainerQuery& b) {
    if (a.name != b.name || a.conditions.size() != b.conditions.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.conditions.size(); ++i) {
        if (a.conditions[i].axis != b.conditions[i].axis ||
            a.conditions[i].op != b.conditions[i].op ||
            a.conditions[i].value != b.conditions[i].value) {
            return false;
        }
    }
    return true;
}

bool same_item(const style::PreparedItem& a, const style::PreparedItem& b) {
    if (a.kind != b.kind || a.media.size() != b.media.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.media.size(); ++i) {
        if (!same_media(a.media[i], b.media[i])) {
            return false;
        }
    }
    switch (a.kind) {
    case style::PreparedItemKind::Rule:
        if (!same_list(a.selectors, b.selectors) ||
            !same_declarations(a.declarations, b.declarations) || a.layer != b.layer ||
            a.starting_style != b.starting_style || a.containers.size() != b.containers.size() ||
            a.scopes.size() != b.scopes.size()) {
            return false;
        }
        for (std::size_t i = 0; i < a.containers.size(); ++i) {
            if (!same_container(a.containers[i], b.containers[i])) {
                return false;
            }
        }
        for (std::size_t i = 0; i < a.scopes.size(); ++i) {
            if (a.scopes[i].has_end != b.scopes[i].has_end ||
                !same_list(a.scopes[i].start, b.scopes[i].start) ||
                (a.scopes[i].has_end && !same_list(a.scopes[i].end, b.scopes[i].end))) {
                return false;
            }
        }
        return true;
    case style::PreparedItemKind::Layer:
        return a.layer_refs == b.layer_refs;
    case style::PreparedItemKind::Container:
        return same_container(a.container, b.container);
    case style::PreparedItemKind::Keyframes:
        if (a.keyframes.name != b.keyframes.name ||
            a.keyframes.steps.size() != b.keyframes.steps.size()) {
            return false;
        }
        for (std::size_t i = 0; i < a.keyframes.steps.size(); ++i) {
            if (a.keyframes.steps[i].offset != b.keyframes.steps[i].offset ||
                !same_declarations(a.keyframes.steps[i].declarations,
                                   b.keyframes.steps[i].declarations)) {
                return false;
            }
        }
        return true;
    }
    return false;
}

void test_tables_carry_property_and_font_feature_values() {
    testing::note_case("tables_carry_property_and_font_feature_values");
    const style::PreparedStyleSheet prepared = style::prepare_stylesheet(static_style_corpus::kCss);
    const style::PreparedStyleSheet from_tables =
        style::materialize_static_stylesheet(corpus::kCorpusView);

    testing::expect(prepared.property_registrations.size() == 2, "the corpus registers properties");
    testing::expect(from_tables.property_registrations.size() ==
                        prepared.property_registrations.size(),
                    "the tables carry every @property");
    for (std::size_t i = 0; i < prepared.property_registrations.size() &&
                            i < from_tables.property_registrations.size();
         ++i) {
        const auto& x = prepared.property_registrations[i];
        const auto& y = from_tables.property_registrations[i];
        testing::expect(x.name == y.name && x.syntax == y.syntax && x.universal == y.universal &&
                            x.inherits == y.inherits &&
                            x.has_initial_value == y.has_initial_value &&
                            x.initial_value == y.initial_value && x.offset == y.offset,
                        "a registration is the same");
    }

    testing::expect(prepared.font_feature_values.size() == 2, "the corpus names feature values");
    testing::expect(from_tables.font_feature_values.size() == prepared.font_feature_values.size(),
                    "the tables carry every @font-feature-values");
    for (std::size_t i = 0;
         i < prepared.font_feature_values.size() && i < from_tables.font_feature_values.size();
         ++i) {
        const auto& x = prepared.font_feature_values[i];
        const auto& y = from_tables.font_feature_values[i];
        bool same = x.family == y.family && x.media.size() == y.media.size() &&
                    x.aliases.size() == y.aliases.size();
        for (std::size_t j = 0; same && j < x.media.size(); ++j) {
            same = same_media(x.media[j], y.media[j]);
        }
        for (std::size_t j = 0; same && j < x.aliases.size(); ++j) {
            same = x.aliases[j].kind == y.aliases[j].kind &&
                   x.aliases[j].name == y.aliases[j].name &&
                   x.aliases[j].values == y.aliases[j].values;
        }
        testing::expect(same, "a feature values block is the same");
    }
}

void test_tables_materialize_to_the_prepared_model() {
    testing::note_case("tables_materialize_to_the_prepared_model");
    const style::PreparedStyleSheet prepared = style::prepare_stylesheet(static_style_corpus::kCss);
    const style::PreparedStyleSheet from_tables =
        style::materialize_static_stylesheet(corpus::kCorpusView);

    testing::expect(prepared.items.size() > 20, "the corpus holds a real sheet");
    testing::expect(from_tables.items.size() == prepared.items.size(), "the same number of items");
    testing::expect(from_tables.source_hash == prepared.source_hash, "the same source hash");
    testing::expect(from_tables.layers == prepared.layers, "the same layer table");
    testing::expect(from_tables.diagnostics.size() == prepared.diagnostics.size() &&
                        !prepared.diagnostics.empty(),
                    "the same diagnostics, and the corpus has some");
    for (std::size_t i = 0; i < prepared.diagnostics.size() && i < from_tables.diagnostics.size();
         ++i) {
        const auto& x = prepared.diagnostics[i];
        const auto& y = from_tables.diagnostics[i];
        testing::expect(x.kind == y.kind && x.offset == y.offset && x.property == y.property &&
                            x.message == y.message,
                        "a diagnostic is the same");
    }
    std::size_t different = 0;
    for (std::size_t i = 0; i < prepared.items.size() && i < from_tables.items.size(); ++i) {
        different += same_item(prepared.items[i], from_tables.items[i]) ? 0 : 1;
    }
    testing::expect(different == 0, "every item equals the prepared item, symbols included");
    testing::expect(style::serialize_stylesheet(from_tables) ==
                        style::serialize_stylesheet(prepared),
                    "and the two serialize to the same blob bytes");
}

void test_typed_values_are_what_the_parser_produces() {
    testing::note_case("typed_values_are_what_the_parser_produces");
    const style::StaticStyleSheetView& view = corpus::kCorpusView;
    style::TypedTables tables;
    std::size_t typed = 0;
    std::size_t mismatches = 0;
    for (const style::StaticDeclaration& declaration : view.declarations) {
        const style::PropertyId id = style::property_id(declaration.property);
        if (id == style::PropertyId::Count) {
            mismatches += declaration.typed.tag != style::ValueTag::None ? 1 : 0;
            continue;
        }
        const auto parsed = style::parse_typed_value(id, declaration.value, tables);
        if (!parsed) {
            mismatches += declaration.typed.tag != style::ValueTag::None ? 1 : 0;
            continue;
        }
        ++typed;
        mismatches += *parsed == declaration.typed ? 0 : 1;
    }
    testing::expect(typed > 10, "a good share of the corpus is typed");
    testing::expect(mismatches == 0, "each stored typed value equals a fresh parse of its text");
    bool aggregates_match = tables.aggregates.size() == view.aggregates.size();
    for (std::size_t i = 0; aggregates_match && i < view.aggregates.size(); ++i) {
        const style::AggregateTable::Entry& entry =
            tables.aggregates.at(static_cast<std::uint32_t>(i));
        aggregates_match =
            entry.kind == static_cast<style::AggregateKind>(view.aggregates[i].kind) &&
            entry.text == view.aggregates[i].text;
    }
    testing::expect(
        tables.keywords.size() == view.keywords.size() &&
            tables.colors.size() == view.colors.size() && aggregates_match,
        "the sheet-local keyword/colour/aggregate tables are the ones the parse builds");
}

// A host styled from the tables lays the node out as the sheet says: the text path is not involved.
class TableApp final : public testing::TestApp {
public:
    TableApp() = default;
    explicit TableApp(Config config)
        : testing::TestApp(std::move(config)) {}

    void build_scene() override {
        auto card = std::make_unique<ui::Node>(7);
        card->set_automation_id(7);
        card->set_class_name("card");
        root().add_child(std::move(card));
    }
};

constexpr std::array<style::StaticStylesheet, 1> kCorpusSheets = {
    {{"corpus.css", corpus::kCorpusView}}};

void test_host_styles_from_tables() {
    testing::note_case("host_styles_from_tables");
    TableApp bare;
    bare.build();
    bare.settle_frame();
    TableApp tabled;
    tabled.build();
    tabled.host().register_static_stylesheets(kCorpusSheets);
    tabled.settle_frame();
    testing::TestApp::Config parsed_config;
    parsed_config.stylesheet = static_style_corpus::kCss;
    TableApp parsed(parsed_config);
    parsed.build();
    parsed.settle_frame();
    const ui::Node* none = bare.find(7);
    const ui::Node* from_tables = tabled.find(7);
    const ui::Node* from_text = parsed.find(7);
    testing::expect(none != nullptr && from_tables != nullptr && from_text != nullptr,
                    "the node is in all three trees");
    if (none == nullptr || from_tables == nullptr || from_text == nullptr) {
        return;
    }
    testing::expect(from_tables->bounds().width != none->bounds().width,
                    "the tables change the layout of a `.card` node");
    testing::expect(from_tables->bounds().width == from_text->bounds().width &&
                        from_tables->bounds().height == from_text->bounds().height,
                    "and exactly as the parsed text does");
    testing::expect(tabled.host().rejected_stylesheet_count() == 0, "no sheet was rejected");
}

} // namespace

int main() {
    test_tables_carry_property_and_font_feature_values();
    test_tables_materialize_to_the_prepared_model();
    test_typed_values_are_what_the_parser_produces();
    test_host_styles_from_tables();
    if (testing::failures() != 0) {
        tessera::testing::err() << "static_stylesheet: " << testing::failures() << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "static_stylesheet: ok\n";
    return 0;
}
