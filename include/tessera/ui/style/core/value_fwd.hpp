// SPDX-License-Identifier: MIT

#pragma once

// Forward declarations of the style value types that headers on the node and computed-style path
// only point to or return. Naming them here keeps `color.hpp`, `aggregate_values.hpp`,
// `sampled_paint_values.hpp` and `typed_tables.hpp` (and the aggregate types behind them) out of
// every translation unit that merely holds a `ComputedStyle`. Include the real header where a
// value is read or built.
namespace tessera::ui::style {

struct AggregateValue;
struct ColorRgba;
struct SampledPaintValues;
struct SampledRawPaintValues;
struct TypedTables;

} // namespace tessera::ui::style
