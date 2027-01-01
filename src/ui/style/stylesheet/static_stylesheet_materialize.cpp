// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/style/stylesheet/static_stylesheet.hpp"
#include "tessera/ui/style/values/aggregate_parse.hpp"

#include <cstddef>
#include <memory>

namespace tessera::ui::style {
namespace {

class Materializer {
public:
    explicit Materializer(const StaticStyleSheetView& view)
        : view_(view) {}

    PreparedStyleSheet run() {
        PreparedStyleSheet prepared;
        prepared.source_hash = view_.source_hash;
        for (const std::string_view keyword : view_.keywords) {
            (void)prepared.typed_tables->keywords.intern(keyword);
        }
        for (const ColorRgba& color : view_.colors) {
            (void)prepared.typed_tables->colors.intern(color);
        }
        for (const StaticAggregate& aggregate : view_.aggregates) {
            const auto kind = static_cast<AggregateKind>(aggregate.kind);
            if (!parse_and_intern(prepared.typed_tables->aggregates, kind, aggregate.text, false)) {
                (void)prepared.typed_tables->aggregates.intern(kind, aggregate.text, {});
            }
        }
        prepared.layers.reserve(view_.layers.size());
        for (const std::string_view layer : view_.layers) {
            prepared.layers.emplace_back(layer);
        }
        prepared.diagnostics.reserve(view_.diagnostics.size());
        for (const StaticDiagnostic& diagnostic : view_.diagnostics) {
            prepared.diagnostics.push_back(
                StyleDiagnostic{static_cast<StyleDiagnosticKind>(diagnostic.kind),
                                static_cast<std::size_t>(diagnostic.offset),
                                std::string(diagnostic.property), std::string(diagnostic.message)});
        }
        prepared.items.reserve(view_.items.size());
        for (const StaticItem& item : view_.items) {
            prepared.items.push_back(item_of(item));
        }
        prepared.property_registrations.reserve(view_.property_registrations.size());
        for (const StaticPropertyRegistration& row : view_.property_registrations) {
            prepared.property_registrations.push_back(PropertyRegistration{
                std::string(row.name), std::string(row.syntax), row.universal, row.inherits,
                row.has_initial_value, std::string(row.initial_value),
                static_cast<std::size_t>(row.offset)});
        }
        prepared.font_feature_values.reserve(view_.font_feature_values.size());
        for (const StaticFontFeatureValues& row : view_.font_feature_values) {
            prepared.font_feature_values.push_back(font_feature_values_of(row));
        }
        return prepared;
    }

private:
    template<class T> std::span<const T> slice(std::span<const T> all, StaticRange range) const {
        return all.subspan(range.begin, range.count);
    }

    std::vector<Declaration> declarations_of(StaticRange range) const {
        std::vector<Declaration> declarations;
        declarations.reserve(range.count);
        for (const StaticDeclaration& entry : slice(view_.declarations, range)) {
            Declaration declaration{std::string(entry.property), std::string(entry.value),
                                    entry.important, static_cast<std::size_t>(entry.offset)};
            declaration.typed = entry.typed;
            declarations.push_back(std::move(declaration));
        }
        return declarations;
    }

    SelectorList selector_list(std::int32_t index) const {
        SelectorList list;
        const StaticRange range = view_.selector_lists[static_cast<std::size_t>(index)];
        list.selectors.reserve(range.count);
        for (const StaticComplex& complex : slice(view_.complexes, range)) {
            ComplexSelector selector;
            selector.compounds.reserve(complex.compounds.count);
            for (const StaticCompound& row : slice(view_.compounds, complex.compounds)) {
                CompoundSelector compound;
                compound.tag = row.tag;
                compound.id = row.id;
                const auto classes = slice(view_.classes, row.classes);
                compound.classes.assign(classes.begin(), classes.end());
                for (const StaticAttribute& attribute : slice(view_.attributes, row.attributes)) {
                    compound.attributes.push_back(AttributeSelector{
                        attribute.name, static_cast<AttributeOperator>(attribute.op),
                        std::string(attribute.value), attribute.case_insensitive});
                }
                for (const StaticPseudo& pseudo : slice(view_.pseudos, row.pseudos)) {
                    PseudoClass entry;
                    entry.name = std::string(pseudo.name);
                    entry.argument = std::string(pseudo.argument);
                    entry.pseudo_element = pseudo.pseudo_element;
                    if (pseudo.nested >= 0) {
                        entry.nested =
                            std::make_shared<const SelectorList>(selector_list(pseudo.nested));
                    }
                    compound.pseudos.push_back(std::move(entry));
                }
                selector.compounds.push_back(std::move(compound));
            }
            for (const std::uint8_t combinator : slice(view_.combinators, complex.combinators)) {
                selector.combinators.push_back(static_cast<Combinator>(combinator));
            }
            list.selectors.push_back(std::move(selector));
        }
        return list;
    }

    MediaQueryList media_list(std::uint32_t index) const {
        MediaQueryList list;
        for (const StaticMediaQuery& row : slice(view_.media_queries, view_.media_lists[index])) {
            MediaQuery query;
            query.negated = row.negated;
            query.type = std::string(row.type);
            for (const StaticMediaCondition& condition :
                 slice(view_.media_conditions, row.conditions)) {
                MediaCondition entry;
                entry.feature = static_cast<MediaFeature>(condition.feature);
                entry.comparison = static_cast<MediaComparison>(condition.comparison);
                entry.value = std::string(condition.value);
                entry.upper_value = std::string(condition.upper_value);
                entry.upper_comparison = static_cast<MediaComparison>(condition.upper_comparison);
                query.conditions.push_back(std::move(entry));
            }
            list.queries.push_back(std::move(query));
        }
        return list;
    }

    ContainerQuery container_query(std::uint32_t index) const {
        const StaticContainerQuery& row = view_.container_queries[index];
        ContainerQuery query;
        query.name = std::string(row.name);
        query.join = static_cast<ContainerJoin>(row.join);
        for (const StaticContainerCondition& condition :
             slice(view_.container_conditions, row.conditions)) {
            query.conditions.push_back(
                ContainerCondition{static_cast<ContainerAxis>(condition.axis),
                                   static_cast<ContainerOp>(condition.op), condition.value});
        }
        return query;
    }

    FontFeatureValuesBlock font_feature_values_of(const StaticFontFeatureValues& row) const {
        FontFeatureValuesBlock block;
        block.family = std::string(row.family);
        for (const std::uint32_t index : slice(view_.refs, row.media)) {
            block.media.push_back(media_list(index));
        }
        for (const StaticFontFeatureAlias& alias : slice(view_.font_feature_aliases, row.aliases)) {
            const auto values = slice(view_.refs, alias.values);
            block.aliases.push_back(FontFeatureValueAlias{
                static_cast<FontFeatureValuesKind>(alias.kind), std::string(alias.name),
                std::vector<std::uint32_t>(values.begin(), values.end())});
        }
        return block;
    }

    PreparedItem item_of(const StaticItem& row) const {
        PreparedItem item;
        item.kind = static_cast<PreparedItemKind>(row.kind);
        for (const std::uint32_t index : slice(view_.refs, row.media)) {
            item.media.push_back(media_list(index));
        }
        switch (item.kind) {
        case PreparedItemKind::Rule:
            item.selectors = selector_list(row.selectors);
            item.declarations = declarations_of(row.declarations);
            item.layer = row.layer;
            for (const std::uint32_t index : slice(view_.refs, row.containers)) {
                item.containers.push_back(container_query(index));
            }
            for (const std::uint32_t index : slice(view_.refs, row.scopes)) {
                const StaticScope& scope = view_.scopes[index];
                ScopeRegion region;
                region.start = selector_list(scope.start);
                region.has_end = scope.end >= 0;
                if (region.has_end) {
                    region.end = selector_list(scope.end);
                }
                item.scopes.push_back(std::move(region));
            }
            item.starting_style = row.starting_style;
            break;
        case PreparedItemKind::Layer: {
            const auto refs = slice(view_.refs, row.layer_refs);
            item.layer_refs.assign(refs.begin(), refs.end());
            break;
        }
        case PreparedItemKind::Container:
            item.container = container_query(static_cast<std::uint32_t>(row.container));
            break;
        case PreparedItemKind::Keyframes:
            item.keyframes.name = std::string(row.keyframes_name);
            for (const StaticKeyframeStep& step : slice(view_.keyframe_steps, row.keyframe_steps)) {
                item.keyframes.steps.push_back(
                    KeyframeStep{step.offset, declarations_of(step.declarations)});
            }
            break;
        }
        return item;
    }

    const StaticStyleSheetView& view_;
};

} // namespace

PreparedStyleSheet materialize_static_stylesheet(const StaticStyleSheetView& view) {
    return Materializer(view).run();
}

} // namespace tessera::ui::style
