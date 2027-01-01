// SPDX-License-Identifier: MIT
//
// Typed style values (ADR-085 slice 2, first step): the eight-byte `ComputedValue`, the keyword and
// colour tables, scalar parsing, and the text round trip. Every initial value of the canonical
// property list that is a single scalar must type, and print back to something that parses to the
// same value.

#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/values/typed_parse.hpp"

#include <cstdint>
#include <string>

namespace {

using namespace tessera::ui::style;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "computed_value: " << message << "\n";
    }
    return condition;
}

bool scalar_forms() {
    TypedTables tables;
    const auto width = parse_typed_value(PropertyId::Width, "12px", tables);
    const auto pct = parse_typed_value(PropertyId::Width, "50%", tables);
    const auto auto_kw = parse_typed_value(PropertyId::Width, "AUTO", tables);
    const auto auto_again = parse_typed_value(PropertyId::Height, "auto", tables);
    const auto duration = parse_typed_value(PropertyId::TransitionDuration, "150ms", tables);
    const auto zero = parse_typed_value(PropertyId::Order, "0", tables);
    const auto neg = parse_typed_value(PropertyId::ZIndex, "-3", tables);
    const auto angle = parse_typed_value(PropertyId::Transform, "45deg", tables);
    const auto origin = parse_typed_value(PropertyId::TransformOrigin, "50% 50%", tables);
    return expect(width && width->tag == ValueTag::Length && width->unit == Unit::Px &&
                      width->as_float() == 12.0f,
                  "a px length") &&
           expect(pct && pct->tag == ValueTag::Percent && pct->as_float() == 50.0f,
                  "a percentage") &&
           expect(auto_kw && auto_again && auto_kw->tag == ValueTag::Keyword &&
                      auto_kw->payload == auto_again->payload,
                  "a keyword is one table entry whatever its case or property") &&
           expect(duration && duration->tag == ValueTag::Time && duration->unit == Unit::Millis,
                  "a time keeps its unit") &&
           expect(zero && zero->tag == ValueTag::Number && zero->as_float() == 0.0f, "a number") &&
           expect(neg && neg->as_float() == -3.0f, "a signed number") &&
           expect(angle && angle->tag == ValueTag::Angle, "an angle") &&
           expect(origin && origin->tag == ValueTag::Ref &&
                      tables.aggregates.at(origin->payload).kind == AggregateKind::TransformOrigin,
                  "an aggregate is a Ref into the aggregate table") &&
           expect(sizeof(ComputedValue) == 8, "eight bytes");
}

bool not_scalar_is_refused() {
    TypedTables tables;
    const auto em = parse_typed_value(PropertyId::Width, "2em", tables);
    return expect(em && em->tag == ValueTag::Length && em->unit == Unit::Em &&
                      em->as_float() == 2.0f,
                  "a relative unit is typed with its unit (ADR-085 slice 7f)") &&
           expect(!parse_typed_value(PropertyId::Width, "var(--w)", tables), "var() is a hole") &&
           expect(parse_typed_value(PropertyId::Width, "calc(1px + 50%)", tables).has_value(),
                  "a calc() mixing in a percentage is typed, resolved at layout") &&
           expect(!parse_typed_value(PropertyId::BorderTopWidth, "calc(1px + 50%)", tables),
                  "a border width has no percentage basis") &&
           expect(parse_typed_value(PropertyId::Width, "calc(1px + 2em)", tables).has_value(),
                  "a calc() over relative units is typed, resolved at layout") &&
           expect(!parse_typed_value(PropertyId::FontFamily, "Arial, sans-serif", tables),
                  "a list is not a scalar") &&
           expect(!parse_typed_value(PropertyId::Count, "1px", tables), "no id, no value") &&
           expect(!parse_typed_value(PropertyId::Width, "", tables), "empty is refused");
}

bool colours_are_float_entries() {
    TypedTables tables;
    const auto a = parse_typed_value(PropertyId::BackgroundColor, "#1e293b", tables);
    const auto b = parse_typed_value(PropertyId::BorderTopColor, "rgb(30, 41, 59)", tables);
    const auto current = parse_typed_value(PropertyId::BackgroundColor, "currentColor", tables);
    const auto function = parse_typed_value(PropertyId::Color, "rgb(255, 0, 0)", tables);
    const auto mixed =
        parse_typed_value(PropertyId::Color, "color-mix(in oklab, #ff0000 40%, #0000ff)", tables);
    if (!expect(a && b && a->tag == ValueTag::Color && a->payload == b->payload &&
                    tables.colors.size() >= 1,
                "the same colour from two spellings is one entry") ||
        !expect(current && current->tag == ValueTag::Keyword, "currentColor is a keyword") ||
        !expect(function && function->tag == ValueTag::Color,
                "a context-free colour function is a float entry") ||
        !expect(!mixed, "color-mix is deferred until computed-value time (slice 7f)")) {
        return false;
    }
    // Copy the stored colour: the round-trip parse below appends to `tables.colors` and can
    // reallocate it, which would leave a reference dangling (ASan heap-use-after-free).
    const ColorRgba stored = tables.colors.at(function->payload);
    const auto again =
        parse_typed_value(PropertyId::Color, value_to_text(*function, tables), tables);
    // The table keeps the exact floats; the text form is the 8-bit CSS spelling the designer reads,
    // so a round trip through text is exact to one 8-bit step, not to the bit.
    const auto near = [](float x, float y) { return (x > y ? x - y : y - x) <= 1.0f / 255.0f; };
    const ColorRgba& back = tables.colors.at(again ? again->payload : 0);
    return expect(again && near(back.r, stored.r) && near(back.g, stored.g) &&
                      near(back.b, stored.b) && near(back.a, stored.a),
                  "a colour survives the text round trip to one 8-bit step");
}

bool initial_values_round_trip() {
    TypedTables tables;
    std::size_t typed = 0;
    std::size_t scalar_total = 0;
    for (std::size_t i = 0; i < kPropertyCount; ++i) {
        const PropertyId id = static_cast<PropertyId>(i);
        const std::string initial = kPropertyTable[i].initial;
        if (initial.empty()) {
            continue;
        }
        ++scalar_total;
        const auto value = parse_typed_value(id, initial, tables);
        if (!value) {
            continue;
        }
        ++typed;
        const std::string text = value_to_text(*value, tables);
        const auto again = parse_typed_value(id, text, tables);
        if (!expect(again && *again == *value, "an initial value survives the text round trip")) {
            tessera::testing::err()
                << "  " << property_name(id) << ": '" << initial << "' -> '" << text << "'\n";
            return false;
        }
    }
    tessera::testing::out() << "computed_value: " << typed << " of " << scalar_total
                            << " initial values are typed (scalars and aggregates)\n";
    return expect(typed * 10 >= scalar_total * 8,
                  "at least 80 percent of initial values are scalars");
}

} // namespace

int main() {
    bool ok = true;
    ok = scalar_forms() && ok;
    ok = not_scalar_is_refused() && ok;
    ok = colours_are_float_entries() && ok;
    ok = initial_values_round_trip() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "computed_value: ok\n";
    return 0;
}
