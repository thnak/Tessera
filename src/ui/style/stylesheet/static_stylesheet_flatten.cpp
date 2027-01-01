// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/style/stylesheet/static_stylesheet.hpp"
#include "tessera/ui/style/values/typed_parse.hpp"

#include <algorithm>
#include <cstddef>
#include <set>
#include <unordered_map>

namespace tessera::ui::style {
namespace {

class Flattener {
public:
    explicit Flattener(FlatStyleSheet& out)
        : out_(out) {}

    void run(const PreparedStyleSheet& prepared) {
        out_.source_hash = prepared.source_hash;
        // The prepared sheet already parsed its scalar values once; adopt its tables and values
        // (ADR-085 slice 3) so flattening parses nothing and the indices agree with the blob.
        for (std::uint32_t i = 0; i < prepared.typed_tables->keywords.size(); ++i) {
            (void)tables_.keywords.intern(prepared.typed_tables->keywords.text(i));
        }
        for (std::uint32_t i = 0; i < prepared.typed_tables->colors.size(); ++i) {
            (void)tables_.colors.intern(prepared.typed_tables->colors.at(i));
        }
        for (std::uint32_t i = 0; i < prepared.typed_tables->aggregates.size(); ++i) {
            const AggregateTable::Entry& entry = prepared.typed_tables->aggregates.at(i);
            (void)tables_.aggregates.intern(entry.kind, entry.text, entry.value);
        }
        for (const std::string& layer : prepared.layers) {
            out_.layers.push_back(keep(layer));
        }
        for (const StyleDiagnostic& diagnostic : prepared.diagnostics) {
            out_.diagnostics.push_back(
                StaticDiagnostic{static_cast<std::uint8_t>(diagnostic.kind), diagnostic.offset,
                                 keep(diagnostic.property), keep(diagnostic.message)});
        }
        for (const PreparedItem& item : prepared.items) {
            out_.items.push_back(flatten_item(item));
        }
        for (const PropertyRegistration& registration : prepared.property_registrations) {
            out_.property_registrations.push_back(StaticPropertyRegistration{
                keep(registration.name), keep(registration.syntax),
                keep(registration.initial_value), registration.offset, registration.universal,
                registration.inherits, registration.has_initial_value});
        }
        for (const FontFeatureValuesBlock& block : prepared.font_feature_values) {
            flatten_font_feature_values(block);
        }
        out_.symbol_names.assign(names_.begin(), names_.end());
    }

private:
    std::string_view keep(std::string_view text) {
        if (text.empty()) {
            return {};
        }
        if (const auto found = interned_.find(text); found != interned_.end()) {
            return found->second;
        }
        out_.text.emplace_back(text);
        const std::string_view view = out_.text.back();
        interned_.emplace(view, view);
        return view;
    }

    // The build-time symbol of a name the sheet holds as a dynamic or static symbol.
    Symbol symbol_of(Symbol held) {
        const std::string_view name = symbols().name(held);
        if (name.empty()) {
            return Symbol::None;
        }
        names_.emplace(name);
        return static_symbol(name);
    }

    StaticRange refs_of(const std::vector<std::uint32_t>& indices) {
        const auto begin = static_cast<std::uint32_t>(out_.refs.size());
        out_.refs.insert(out_.refs.end(), indices.begin(), indices.end());
        return StaticRange{begin, static_cast<std::uint32_t>(indices.size())};
    }

    StaticRange declarations_of(const std::vector<Declaration>& declarations) {
        const auto begin = static_cast<std::uint32_t>(out_.declarations.size());
        for (const Declaration& declaration : declarations) {
            StaticDeclaration entry;
            entry.property = keep(declaration.property);
            entry.value = keep(declaration.value);
            entry.offset = declaration.offset;
            entry.important = declaration.important;
            entry.typed = declaration.typed;
            if (entry.typed.tag == ValueTag::None) {
                // A hand-built PreparedStyleSheet may not have been through `prepare`'s typing
                // pass; keep the old build-time parse fallback for it.
                const PropertyId id = property_id(declaration.property);
                if (id != PropertyId::Count) {
                    if (const auto typed = parse_typed_value(id, declaration.value, tables_)) {
                        entry.typed = *typed;
                    }
                }
            }
            out_.declarations.push_back(entry);
        }
        return StaticRange{begin, static_cast<std::uint32_t>(declarations.size())};
    }

    std::int32_t selector_list(const SelectorList& list) {
        // A nested list (`:not(...)`, `:is(...)`) is flattened first, so the compounds and
        // complexes of the list being built stay contiguous.
        std::vector<std::vector<std::int32_t>> nested(list.selectors.size());
        for (std::size_t i = 0; i < list.selectors.size(); ++i) {
            for (const CompoundSelector& compound : list.selectors[i].compounds) {
                for (const PseudoClass& pseudo : compound.pseudos) {
                    nested[i].push_back(pseudo.nested ? selector_list(*pseudo.nested) : -1);
                }
            }
        }
        std::vector<StaticComplex> complexes;
        for (std::size_t i = 0; i < list.selectors.size(); ++i) {
            const ComplexSelector& complex = list.selectors[i];
            StaticComplex entry;
            entry.compounds.begin = static_cast<std::uint32_t>(out_.compounds.size());
            std::size_t pseudo_index = 0;
            for (const CompoundSelector& compound : complex.compounds) {
                StaticCompound row;
                row.tag = symbol_of(compound.tag);
                row.id = symbol_of(compound.id);
                row.classes.begin = static_cast<std::uint32_t>(out_.classes.size());
                for (const Symbol name : compound.classes) {
                    out_.classes.push_back(symbol_of(name));
                }
                row.classes.count = static_cast<std::uint32_t>(compound.classes.size());
                row.attributes.begin = static_cast<std::uint32_t>(out_.attributes.size());
                for (const AttributeSelector& attribute : compound.attributes) {
                    out_.attributes.push_back(StaticAttribute{
                        symbol_of(attribute.name), keep(attribute.value),
                        static_cast<std::uint8_t>(attribute.op), attribute.case_insensitive});
                }
                row.attributes.count = static_cast<std::uint32_t>(compound.attributes.size());
                row.pseudos.begin = static_cast<std::uint32_t>(out_.pseudos.size());
                for (const PseudoClass& pseudo : compound.pseudos) {
                    out_.pseudos.push_back(StaticPseudo{keep(pseudo.name), keep(pseudo.argument),
                                                        nested[i][pseudo_index++],
                                                        pseudo.pseudo_element});
                }
                row.pseudos.count = static_cast<std::uint32_t>(compound.pseudos.size());
                out_.compounds.push_back(row);
            }
            entry.compounds.count = static_cast<std::uint32_t>(complex.compounds.size());
            entry.combinators.begin = static_cast<std::uint32_t>(out_.combinators.size());
            for (const Combinator combinator : complex.combinators) {
                out_.combinators.push_back(static_cast<std::uint8_t>(combinator));
            }
            entry.combinators.count = static_cast<std::uint32_t>(complex.combinators.size());
            complexes.push_back(entry);
        }
        // The complexes of this list, contiguous: a nested list added its own above.
        const auto begin = static_cast<std::uint32_t>(out_.complexes.size());
        out_.complexes.insert(out_.complexes.end(), complexes.begin(), complexes.end());
        out_.selector_lists.push_back(
            StaticRange{begin, static_cast<std::uint32_t>(complexes.size())});
        return static_cast<std::int32_t>(out_.selector_lists.size() - 1);
    }

    std::uint32_t media_list(const MediaQueryList& list) {
        std::vector<StaticMediaQuery> queries;
        for (const MediaQuery& query : list.queries) {
            StaticMediaQuery row;
            row.type = keep(query.type);
            row.negated = query.negated;
            row.conditions.begin = static_cast<std::uint32_t>(out_.media_conditions.size());
            for (const MediaCondition& condition : query.conditions) {
                out_.media_conditions.push_back(
                    StaticMediaCondition{keep(condition.value), keep(condition.upper_value),
                                         static_cast<std::uint8_t>(condition.feature),
                                         static_cast<std::uint8_t>(condition.comparison),
                                         static_cast<std::uint8_t>(condition.upper_comparison)});
            }
            row.conditions.count = static_cast<std::uint32_t>(query.conditions.size());
            queries.push_back(row);
        }
        const auto begin = static_cast<std::uint32_t>(out_.media_queries.size());
        out_.media_queries.insert(out_.media_queries.end(), queries.begin(), queries.end());
        out_.media_lists.push_back(StaticRange{begin, static_cast<std::uint32_t>(queries.size())});
        return static_cast<std::uint32_t>(out_.media_lists.size() - 1);
    }

    std::uint32_t container_query(const ContainerQuery& query) {
        StaticContainerQuery row;
        row.name = keep(query.name);
        row.conditions.begin = static_cast<std::uint32_t>(out_.container_conditions.size());
        for (const ContainerCondition& condition : query.conditions) {
            out_.container_conditions.push_back(
                StaticContainerCondition{condition.value, static_cast<std::uint8_t>(condition.axis),
                                         static_cast<std::uint8_t>(condition.op)});
        }
        row.conditions.count = static_cast<std::uint32_t>(query.conditions.size());
        row.join = static_cast<std::uint8_t>(query.join);
        out_.container_queries.push_back(row);
        return static_cast<std::uint32_t>(out_.container_queries.size() - 1);
    }

    void flatten_font_feature_values(const FontFeatureValuesBlock& block) {
        StaticFontFeatureValues row;
        row.family = keep(block.family);
        std::vector<std::uint32_t> media;
        for (const MediaQueryList& list : block.media) {
            media.push_back(media_list(list));
        }
        row.media = refs_of(media);
        row.aliases.begin = static_cast<std::uint32_t>(out_.font_feature_aliases.size());
        for (const FontFeatureValueAlias& alias : block.aliases) {
            out_.font_feature_aliases.push_back(StaticFontFeatureAlias{
                keep(alias.name), refs_of(alias.values), static_cast<std::uint8_t>(alias.kind)});
        }
        row.aliases.count = static_cast<std::uint32_t>(block.aliases.size());
        out_.font_feature_values.push_back(row);
    }

    StaticItem flatten_item(const PreparedItem& item) {
        StaticItem row;
        row.kind = static_cast<std::uint8_t>(item.kind);
        std::vector<std::uint32_t> media;
        for (const MediaQueryList& list : item.media) {
            media.push_back(media_list(list));
        }
        row.media = refs_of(media);
        switch (item.kind) {
        case PreparedItemKind::Rule: {
            row.selectors = selector_list(item.selectors);
            row.declarations = declarations_of(item.declarations);
            row.layer = item.layer;
            std::vector<std::uint32_t> containers;
            for (const ContainerQuery& query : item.containers) {
                containers.push_back(container_query(query));
            }
            row.containers = refs_of(containers);
            std::vector<std::uint32_t> scopes;
            for (const ScopeRegion& region : item.scopes) {
                StaticScope scope;
                scope.start = selector_list(region.start);
                scope.end = region.has_end ? selector_list(region.end) : -1;
                out_.scopes.push_back(scope);
                scopes.push_back(static_cast<std::uint32_t>(out_.scopes.size() - 1));
            }
            row.scopes = refs_of(scopes);
            row.starting_style = item.starting_style;
            break;
        }
        case PreparedItemKind::Layer:
            row.layer_refs = refs_of(item.layer_refs);
            break;
        case PreparedItemKind::Container:
            row.container = static_cast<std::int32_t>(container_query(item.container));
            break;
        case PreparedItemKind::Keyframes: {
            row.keyframes_name = keep(item.keyframes.name);
            std::vector<StaticKeyframeStep> steps;
            for (const KeyframeStep& step : item.keyframes.steps) {
                steps.push_back(
                    StaticKeyframeStep{step.offset, declarations_of(step.declarations)});
            }
            row.keyframe_steps.begin = static_cast<std::uint32_t>(out_.keyframe_steps.size());
            row.keyframe_steps.count = static_cast<std::uint32_t>(steps.size());
            out_.keyframe_steps.insert(out_.keyframe_steps.end(), steps.begin(), steps.end());
            break;
        }
        }
        return row;
    }

public:
    // The sheet-local tables the typed values index, copied out after the last declaration.
    void finish_tables() {
        for (std::size_t i = 0; i < tables_.keywords.size(); ++i) {
            out_.keywords.push_back(keep(tables_.keywords.text(static_cast<std::uint32_t>(i))));
        }
        for (std::size_t i = 0; i < tables_.colors.size(); ++i) {
            out_.colors.push_back(tables_.colors.at(static_cast<std::uint32_t>(i)));
        }
        for (std::size_t i = 0; i < tables_.aggregates.size(); ++i) {
            const AggregateTable::Entry& entry =
                tables_.aggregates.at(static_cast<std::uint32_t>(i));
            out_.aggregates.push_back(
                StaticAggregate{static_cast<std::uint8_t>(entry.kind), keep(entry.text)});
        }
    }

private:
    FlatStyleSheet& out_;
    TypedTables tables_;
    std::set<std::string, std::less<>> names_;
    std::unordered_map<std::string_view, std::string_view> interned_;
};

} // namespace

FlatStyleSheet flatten_stylesheet(const PreparedStyleSheet& prepared) {
    FlatStyleSheet flat;
    Flattener flattener(flat);
    flattener.run(prepared);
    flattener.finish_tables();
    return flat;
}

StaticStyleSheetView FlatStyleSheet::view() const {
    StaticStyleSheetView result;
    result.source_hash = source_hash;
    result.layers = layers;
    result.diagnostics = diagnostics;
    result.items = items;
    result.declarations = declarations;
    result.classes = classes;
    result.attributes = attributes;
    result.pseudos = pseudos;
    result.compounds = compounds;
    result.combinators = combinators;
    result.complexes = complexes;
    result.selector_lists = selector_lists;
    result.media_conditions = media_conditions;
    result.media_queries = media_queries;
    result.media_lists = media_lists;
    result.container_conditions = container_conditions;
    result.container_queries = container_queries;
    result.scopes = scopes;
    result.keyframe_steps = keyframe_steps;
    result.refs = refs;
    result.keywords = keywords;
    result.colors = colors;
    result.aggregates = aggregates;
    result.property_registrations = property_registrations;
    result.font_feature_values = font_feature_values;
    result.font_feature_aliases = font_feature_aliases;
    return result;
}

} // namespace tessera::ui::style
