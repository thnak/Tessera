// SPDX-License-Identifier: MIT

#include "stylesheet/blob_io.hpp"
#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/style/stylesheet/stylesheet_blob.hpp"
#include "tessera/ui/style/values/aggregate_parse.hpp"

#include <memory>
#include <utility>

namespace tessera::ui::style {
namespace {

using blob::Reader;

// Every enum byte is validated against the enum's last enumerator (Reader::enumeration takes the
// inclusive maximum). Naming the bound instead of writing a literal keeps the two in step when an
// enumerator is appended: a literal that is one too low makes a valid blob unloadable, which is
// exactly what happened to `MediaFeature::WindowBackdrop` (issue #274).
//
// `StyleDiagnosticKind` needs the full range too: prepare-time diagnostics only use the first four
// kinds today, but the kind is an enum the writer copies verbatim, so a prepare pass that starts
// reporting a `var()` cycle or an undeclared part must not turn every affected blob into
// "truncated or malformed" (issue #274).
constexpr std::uint8_t kMaxAttributeOperator =
    static_cast<std::uint8_t>(AttributeOperator::Substring);
constexpr std::uint8_t kMaxCombinator = static_cast<std::uint8_t>(Combinator::GeneralSibling);
constexpr std::uint8_t kMaxMediaFeature = static_cast<std::uint8_t>(MediaFeature::WindowBackdrop);
constexpr std::uint8_t kMaxMediaComparison = static_cast<std::uint8_t>(MediaComparison::Max);
constexpr std::uint8_t kMaxContainerAxis = static_cast<std::uint8_t>(ContainerAxis::Height);
constexpr std::uint8_t kMaxContainerOp = static_cast<std::uint8_t>(ContainerOp::LessEqual);
constexpr std::uint8_t kMaxPreparedItemKind =
    static_cast<std::uint8_t>(PreparedItemKind::Keyframes);
constexpr std::uint8_t kMaxStyleDiagnosticKind =
    static_cast<std::uint8_t>(StyleDiagnosticKind::ImportError);
constexpr std::uint8_t kMaxValueTag = static_cast<std::uint8_t>(ValueTag::Ref);
constexpr std::uint8_t kMaxAggregateKind = static_cast<std::uint8_t>(AggregateKind::ObjectPosition);
constexpr std::uint8_t kMaxUnit = static_cast<std::uint8_t>(Unit::Dvmax);

std::vector<Declaration> read_declarations(Reader& in, std::size_t keyword_count,
                                           std::size_t color_count, std::size_t aggregate_count) {
    std::vector<Declaration> declarations;
    const std::size_t n = in.count();
    for (std::size_t i = 0; i < n && !in.failed(); ++i) {
        Declaration declaration;
        declaration.property = in.str();
        declaration.value = in.str();
        declaration.important = in.boolean();
        declaration.offset = static_cast<std::size_t>(in.u64());
        const std::uint16_t raw_id = in.u16();
        const std::uint8_t tag_byte = in.enumeration(kMaxValueTag);
        const std::uint8_t unit_byte = in.enumeration(kMaxUnit);
        const std::uint32_t payload = in.u32();
        if (raw_id > static_cast<std::uint16_t>(PropertyId::Count)) {
            in.fail();
        }
        ComputedValue typed;
        if (tag_byte == static_cast<std::uint8_t>(ValueTag::None)) {
            // An untyped value carries the default zero shape.
            if (raw_id != static_cast<std::uint16_t>(PropertyId::Count) || unit_byte != 0 ||
                payload != 0) {
                in.fail();
            }
        } else {
            if (raw_id >= static_cast<std::uint16_t>(PropertyId::Count)) {
                in.fail();
            }
            if (tag_byte == static_cast<std::uint8_t>(ValueTag::Keyword) &&
                payload >= keyword_count) {
                in.fail();
            }
            if (tag_byte == static_cast<std::uint8_t>(ValueTag::Color) && payload >= color_count) {
                in.fail();
            }
            if (tag_byte == static_cast<std::uint8_t>(ValueTag::Ref) &&
                payload >= aggregate_count) {
                in.fail();
            }
            typed.id = static_cast<PropertyId>(raw_id);
            typed.tag = static_cast<ValueTag>(tag_byte);
            typed.unit = static_cast<Unit>(unit_byte);
            typed.payload = payload;
        }
        declaration.typed = typed;
        declarations.push_back(std::move(declaration));
    }
    return declarations;
}

SelectorList read_selector_list(Reader& in, int depth);

CompoundSelector read_compound(Reader& in, int depth) {
    CompoundSelector compound;
    compound.tag = symbols().intern(in.str());
    compound.id = symbols().intern(in.str());
    const std::size_t classes = in.count();
    for (std::size_t i = 0; i < classes && !in.failed(); ++i) {
        compound.classes.push_back(symbols().intern(in.str()));
    }
    const std::size_t attributes = in.count();
    for (std::size_t i = 0; i < attributes && !in.failed(); ++i) {
        AttributeSelector attribute;
        attribute.name = symbols().intern(in.str());
        attribute.op = static_cast<AttributeOperator>(in.enumeration(kMaxAttributeOperator));
        attribute.value = in.str();
        attribute.case_insensitive = in.boolean();
        compound.attributes.push_back(std::move(attribute));
    }
    const std::size_t pseudos = in.count();
    for (std::size_t i = 0; i < pseudos && !in.failed(); ++i) {
        PseudoClass pseudo;
        pseudo.name = in.str();
        pseudo.argument = in.str();
        pseudo.pseudo_element = in.boolean();
        if (in.boolean()) {
            pseudo.nested = std::make_shared<const SelectorList>(read_selector_list(in, depth + 1));
        }
        compound.pseudos.push_back(std::move(pseudo));
    }
    return compound;
}

SelectorList read_selector_list(Reader& in, int depth) {
    SelectorList list;
    if (depth > blob::kMaxSelectorDepth) {
        in.fail();
        return list;
    }
    const std::size_t selectors = in.count();
    for (std::size_t i = 0; i < selectors && !in.failed(); ++i) {
        ComplexSelector complex;
        const std::size_t compounds = in.count();
        for (std::size_t c = 0; c < compounds && !in.failed(); ++c) {
            complex.compounds.push_back(read_compound(in, depth));
        }
        const std::size_t combinators = in.count();
        for (std::size_t c = 0; c < combinators && !in.failed(); ++c) {
            complex.combinators.push_back(static_cast<Combinator>(in.enumeration(kMaxCombinator)));
        }
        // Matching walks combinators alongside compounds, so the counts must line up.
        if (complex.compounds.empty() ||
            complex.combinators.size() + 1 != complex.compounds.size()) {
            in.fail();
        }
        list.selectors.push_back(std::move(complex));
    }
    return list;
}

MediaQueryList read_media(Reader& in) {
    MediaQueryList list;
    const std::size_t queries = in.count();
    for (std::size_t i = 0; i < queries && !in.failed(); ++i) {
        MediaQuery query;
        query.negated = in.boolean();
        query.type = in.str();
        const std::size_t conditions = in.count();
        for (std::size_t c = 0; c < conditions && !in.failed(); ++c) {
            MediaCondition condition;
            condition.feature = static_cast<MediaFeature>(in.enumeration(kMaxMediaFeature));
            condition.comparison =
                static_cast<MediaComparison>(in.enumeration(kMaxMediaComparison));
            condition.value = in.str();
            query.conditions.push_back(std::move(condition));
        }
        list.queries.push_back(std::move(query));
    }
    return list;
}

ContainerQuery read_container(Reader& in) {
    ContainerQuery query;
    query.name = in.str();
    const std::size_t conditions = in.count();
    for (std::size_t i = 0; i < conditions && !in.failed(); ++i) {
        ContainerCondition condition;
        const std::uint8_t axis_byte = in.u8();
        if (i == 0) {
            const std::uint8_t join = axis_byte >> 4; // see write_container
            if (join > static_cast<std::uint8_t>(ContainerJoin::Not)) {
                in.fail();
                return query;
            }
            query.join = static_cast<ContainerJoin>(join);
        }
        condition.axis = static_cast<ContainerAxis>(axis_byte & 0x0F);
        if ((axis_byte & 0x0F) > kMaxContainerAxis) {
            in.fail();
            return query;
        }
        condition.op = static_cast<ContainerOp>(in.enumeration(kMaxContainerOp));
        condition.value = in.f64();
        query.conditions.push_back(condition);
    }
    return query;
}

PreparedItem read_item(Reader& in, std::size_t layer_count, std::size_t keyword_count,
                       std::size_t color_count, std::size_t aggregate_count) {
    PreparedItem item;
    item.kind = static_cast<PreparedItemKind>(in.enumeration(kMaxPreparedItemKind));
    const std::size_t media = in.count();
    for (std::size_t i = 0; i < media && !in.failed(); ++i) {
        item.media.push_back(read_media(in));
    }
    switch (item.kind) {
    case PreparedItemKind::Rule: {
        item.selectors = read_selector_list(in, 0);
        item.declarations = read_declarations(in, keyword_count, color_count, aggregate_count);
        item.layer = in.index(layer_count, true);
        const std::size_t containers = in.count();
        for (std::size_t i = 0; i < containers && !in.failed(); ++i) {
            item.containers.push_back(read_container(in));
        }
        // Enclosing `@scope` regions (issue #622).
        const std::size_t scopes = in.count();
        for (std::size_t i = 0; i < scopes && !in.failed(); ++i) {
            ScopeRegion region;
            region.start = read_selector_list(in, 0);
            region.has_end = in.boolean();
            if (region.has_end) {
                region.end = read_selector_list(in, 0);
            }
            item.scopes.push_back(std::move(region));
        }
        // `@starting-style` (issue #1313): format 5 adds the flag.
        item.starting_style = in.boolean();
        break;
    }
    case PreparedItemKind::Layer: {
        const std::size_t refs = in.count();
        for (std::size_t i = 0; i < refs && !in.failed(); ++i) {
            item.layer_refs.push_back(in.index(layer_count, false));
        }
        break;
    }
    case PreparedItemKind::Container:
        item.container = read_container(in);
        break;
    case PreparedItemKind::Keyframes: {
        item.keyframes.name = in.str();
        const std::size_t steps = in.count();
        for (std::size_t i = 0; i < steps && !in.failed(); ++i) {
            KeyframeStep step;
            step.offset = in.f64();
            step.declarations = read_declarations(in, keyword_count, color_count, aggregate_count);
            item.keyframes.steps.push_back(std::move(step));
        }
        break;
    }
    }
    return item;
}

std::unexpected<BlobError> error(BlobErrorCode code, std::string message) {
    return std::unexpected(BlobError{code, std::move(message)});
}

} // namespace

std::expected<PreparedStyleSheet, BlobError>
load_stylesheet_blob(std::span<const std::uint8_t> bytes,
                     std::optional<std::uint64_t> expected_hash) {
    if (bytes.size() < blob::kHeaderSize) {
        return error(BlobErrorCode::Truncated, "stylesheet blob is shorter than its header");
    }
    Reader header(bytes.first(blob::kHeaderSize));
    for (const char magic : blob::kMagic) {
        if (header.u8() != static_cast<std::uint8_t>(magic)) {
            return error(BlobErrorCode::BadMagic, "not a stylesheet blob");
        }
    }
    const std::uint32_t format = header.u32();
    if (format != kStylesheetBlobFormatVersion) {
        return error(BlobErrorCode::UnsupportedFormatVersion,
                     "stylesheet blob format version " + std::to_string(format) +
                         " is not supported (expected " +
                         std::to_string(kStylesheetBlobFormatVersion) + ")");
    }
    const std::uint32_t schema = header.u32();
    if (schema != kStylesheetEngineSchemaVersion) {
        return error(BlobErrorCode::EngineSchemaMismatch,
                     "stylesheet blob engine schema " + std::to_string(schema) +
                         " does not match the linked engine (" +
                         std::to_string(kStylesheetEngineSchemaVersion) + ")");
    }
    const std::uint64_t hash = header.u64();
    const std::uint32_t payload_size = header.u32();
    if (expected_hash.has_value() && *expected_hash != hash) {
        return error(BlobErrorCode::HashMismatch, "stylesheet blob content hash differs");
    }
    if (payload_size != bytes.size() - blob::kHeaderSize) {
        return error(BlobErrorCode::Truncated, "stylesheet blob payload size does not match");
    }

    Reader in(bytes.subspan(blob::kHeaderSize));
    std::vector<std::string> table;
    const std::size_t strings = in.count();
    for (std::size_t i = 0; i < strings && !in.failed(); ++i) {
        table.push_back(in.raw_string());
    }
    in.set_table(std::move(table));

    PreparedStyleSheet prepared;
    prepared.source_hash = hash;
    // The sheet-local typed tables precede the items. Re-interning must reproduce the indices or
    // the table is corrupt (duplicate keywords or colours).
    const std::size_t keywords = in.count();
    for (std::size_t i = 0; i < keywords && !in.failed(); ++i) {
        const std::string keyword = in.str();
        if (in.failed() ||
            prepared.typed_tables->keywords.intern(keyword) != static_cast<std::uint32_t>(i)) {
            in.fail();
        }
    }
    const std::size_t colors = in.count();
    for (std::size_t i = 0; i < colors && !in.failed(); ++i) {
        ColorRgba color;
        color.r = in.f32();
        color.g = in.f32();
        color.b = in.f32();
        color.a = in.f32();
        if (in.failed() ||
            prepared.typed_tables->colors.intern(color) != static_cast<std::uint32_t>(i)) {
            in.fail();
        }
    }
    const std::size_t aggregates = in.count();
    for (std::size_t i = 0; i < aggregates && !in.failed(); ++i) {
        const AggregateKind kind = static_cast<AggregateKind>(in.enumeration(kMaxAggregateKind));
        const std::string text = in.str();
        if (in.failed()) {
            in.fail();
            break;
        }
        if (const auto index =
                parse_and_intern(prepared.typed_tables->aggregates, kind, text, false);
            !index || *index != static_cast<std::uint32_t>(i)) {
            in.fail();
        }
    }
    const std::size_t layers = in.count();
    for (std::size_t i = 0; i < layers && !in.failed(); ++i) {
        prepared.layers.push_back(in.str());
    }
    const std::size_t diagnostics = in.count();
    for (std::size_t i = 0; i < diagnostics && !in.failed(); ++i) {
        StyleDiagnostic diagnostic;
        diagnostic.kind = static_cast<StyleDiagnosticKind>(in.enumeration(kMaxStyleDiagnosticKind));
        diagnostic.offset = static_cast<std::size_t>(in.u64());
        diagnostic.property = in.str();
        diagnostic.message = in.str();
        prepared.diagnostics.push_back(std::move(diagnostic));
    }
    const std::size_t items = in.count();
    for (std::size_t i = 0; i < items && !in.failed(); ++i) {
        prepared.items.push_back(read_item(
            in, prepared.layers.size(), prepared.typed_tables->keywords.size(),
            prepared.typed_tables->colors.size(), prepared.typed_tables->aggregates.size()));
    }
    if (in.failed()) {
        return error(BlobErrorCode::Corrupt, "stylesheet blob is truncated or malformed");
    }
    if (in.remaining() != 0) {
        return error(BlobErrorCode::Corrupt, "stylesheet blob has trailing bytes");
    }
    return prepared;
}

} // namespace tessera::ui::style
