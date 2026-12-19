// SPDX-License-Identifier: MIT

#include "stylesheet/blob_io.hpp"
#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/style/stylesheet/stylesheet_blob.hpp"

#include <cstddef>

namespace tessera::ui::style {
namespace {

using blob::Writer;

void write_declarations(Writer& out, const std::vector<Declaration>& declarations) {
    out.count(declarations.size());
    for (const Declaration& declaration : declarations) {
        out.str(declaration.property);
        out.str(declaration.value);
        out.boolean(declaration.important);
        out.u64(declaration.offset);
        // The prepared typed scalar (ADR-085 slice 3): property id, tag, unit and payload, always
        // eight bytes; `ValueTag::None` marks an untyped/raw value.
        out.u16(static_cast<std::uint16_t>(declaration.typed.id));
        out.u8(static_cast<std::uint8_t>(declaration.typed.tag));
        out.u8(static_cast<std::uint8_t>(declaration.typed.unit));
        out.u32(declaration.typed.payload);
    }
}

void write_typed_tables(Writer& out, const TypedTables& tables) {
    out.count(tables.keywords.size());
    for (std::uint32_t i = 0; i < tables.keywords.size(); ++i) {
        out.str(std::string(tables.keywords.text(i)));
    }
    out.count(tables.colors.size());
    for (std::uint32_t i = 0; i < tables.colors.size(); ++i) {
        const ColorRgba& color = tables.colors.at(i);
        out.f32(color.r);
        out.f32(color.g);
        out.f32(color.b);
        out.f32(color.a);
    }
    out.count(tables.aggregates.size());
    for (std::uint32_t i = 0; i < tables.aggregates.size(); ++i) {
        const AggregateTable::Entry& entry = tables.aggregates.at(i);
        out.u8(static_cast<std::uint8_t>(entry.kind));
        out.str(entry.text);
    }
}

void write_selector_list(Writer& out, const SelectorList& list);

void write_compound(Writer& out, const CompoundSelector& compound) {
    // The blob still stores the names as text: it is a file format, and a symbol is only an index
    // into this process's table (ADR-086 slice 2 would add a symbol section).
    out.str(std::string(symbols().name(compound.tag)));
    out.str(std::string(symbols().name(compound.id)));
    out.count(compound.classes.size());
    for (const Symbol name : compound.classes) {
        out.str(std::string(symbols().name(name)));
    }
    out.count(compound.attributes.size());
    for (const AttributeSelector& attribute : compound.attributes) {
        out.str(std::string(symbols().name(attribute.name)));
        out.u8(static_cast<std::uint8_t>(attribute.op));
        out.str(attribute.value);
        out.boolean(attribute.case_insensitive);
    }
    out.count(compound.pseudos.size());
    for (const PseudoClass& pseudo : compound.pseudos) {
        out.str(pseudo.name);
        out.str(pseudo.argument);
        out.boolean(pseudo.pseudo_element);
        out.boolean(pseudo.nested != nullptr);
        if (pseudo.nested != nullptr) {
            write_selector_list(out, *pseudo.nested);
        }
    }
}

void write_selector_list(Writer& out, const SelectorList& list) {
    out.count(list.selectors.size());
    for (const ComplexSelector& complex : list.selectors) {
        out.count(complex.compounds.size());
        for (const CompoundSelector& compound : complex.compounds) {
            write_compound(out, compound);
        }
        out.count(complex.combinators.size());
        for (const Combinator combinator : complex.combinators) {
            out.u8(static_cast<std::uint8_t>(combinator));
        }
    }
}

void write_media(Writer& out, const MediaQueryList& list) {
    out.count(list.queries.size());
    for (const MediaQuery& query : list.queries) {
        out.boolean(query.negated);
        out.str(query.type);
        out.count(query.conditions.size());
        for (const MediaCondition& condition : query.conditions) {
            out.u8(static_cast<std::uint8_t>(condition.feature));
            out.u8(static_cast<std::uint8_t>(condition.comparison));
            out.str(condition.value);
        }
    }
}

void write_container(Writer& out, const ContainerQuery& query) {
    out.str(query.name);
    out.count(query.conditions.size());
    bool first = true;
    for (const ContainerCondition& condition : query.conditions) {
        // The join (`or`/`not`) rides in the high nibble of the first condition's axis byte: the
        // default `and` writes the same bytes as before, and an engine that does not know the join
        // reads an out-of-range axis and rejects the blob instead of misreading it.
        const auto join = first ? static_cast<std::uint8_t>(query.join) << 4 : 0;
        first = false;
        out.u8(static_cast<std::uint8_t>(static_cast<std::uint8_t>(condition.axis) | join));
        out.u8(static_cast<std::uint8_t>(condition.op));
        out.f64(condition.value);
    }
}

void write_item(Writer& out, const PreparedItem& item) {
    out.u8(static_cast<std::uint8_t>(item.kind));
    out.count(item.media.size());
    for (const MediaQueryList& list : item.media) {
        write_media(out, list);
    }
    switch (item.kind) {
    case PreparedItemKind::Rule:
        write_selector_list(out, item.selectors);
        write_declarations(out, item.declarations);
        out.u32(item.layer);
        out.count(item.containers.size());
        for (const ContainerQuery& query : item.containers) {
            write_container(out, query);
        }
        // Enclosing `@scope` regions (issue #622): the start list, then a flag and the end list.
        out.count(item.scopes.size());
        for (const ScopeRegion& region : item.scopes) {
            write_selector_list(out, region.start);
            out.u8(region.has_end ? 1 : 0);
            if (region.has_end) {
                write_selector_list(out, region.end);
            }
        }
        // `@starting-style` (issue #1313): format 5 adds the flag.
        out.boolean(item.starting_style);
        break;
    case PreparedItemKind::Layer:
        out.count(item.layer_refs.size());
        for (const std::uint32_t ref : item.layer_refs) {
            out.u32(ref);
        }
        break;
    case PreparedItemKind::Container:
        write_container(out, item.container);
        break;
    case PreparedItemKind::Keyframes:
        out.str(item.keyframes.name);
        out.count(item.keyframes.steps.size());
        for (const KeyframeStep& step : item.keyframes.steps) {
            out.f64(step.offset);
            write_declarations(out, step.declarations);
        }
        break;
    }
}

void put_u32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    }
}

void put_u64(std::vector<std::uint8_t>& bytes, std::uint64_t value) {
    for (int i = 0; i < 8; ++i) {
        bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    }
}

} // namespace

std::vector<std::uint8_t> serialize_stylesheet(const PreparedStyleSheet& prepared) {
    // The body is written first so the string table fills in order of first use; the table is then
    // emitted ahead of it.
    Writer out;
    write_typed_tables(out, *prepared.typed_tables);
    out.count(prepared.layers.size());
    for (const std::string& layer : prepared.layers) {
        out.str(layer);
    }
    out.count(prepared.diagnostics.size());
    for (const StyleDiagnostic& diagnostic : prepared.diagnostics) {
        out.u8(static_cast<std::uint8_t>(diagnostic.kind));
        out.u64(diagnostic.offset);
        out.str(diagnostic.property);
        out.str(diagnostic.message);
    }
    out.count(prepared.items.size());
    for (const PreparedItem& item : prepared.items) {
        write_item(out, item);
    }

    std::vector<std::uint8_t> payload;
    put_u32(payload, static_cast<std::uint32_t>(out.table().size()));
    for (const std::string& value : out.table()) {
        put_u32(payload, static_cast<std::uint32_t>(value.size()));
        payload.insert(payload.end(), value.begin(), value.end());
    }
    payload.insert(payload.end(), out.body().begin(), out.body().end());

    std::vector<std::uint8_t> bytes;
    bytes.reserve(blob::kHeaderSize + payload.size());
    bytes.insert(bytes.end(), std::begin(blob::kMagic), std::end(blob::kMagic));
    put_u32(bytes, kStylesheetBlobFormatVersion);
    put_u32(bytes, kStylesheetEngineSchemaVersion);
    put_u64(bytes, prepared.source_hash);
    put_u32(bytes, static_cast<std::uint32_t>(payload.size()));
    bytes.insert(bytes.end(), payload.begin(), payload.end());
    return bytes;
}

} // namespace tessera::ui::style
