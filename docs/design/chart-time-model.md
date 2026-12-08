# Chart time model

Status: design (2026-12-08), requested by the owner. Implemented as pure C++ units, not yet wired into
`ChartSpec`: see section 7. Charts with a time axis must not repeat two failures
seen in other chart libraries: a numeric epoch plus a UTC flag that loses whether a value is an absolute
instant or a wall-clock time, and a chart that turns blank when zoomed far in or out. This note defines the
types, the axis time zone, the precision rules and the evidence. It extends [`chart-options-api.md`](chart-options-api.md)
(`xaxis.type: "datetime"`, `chart_time_ticks`) and serves the stock, gantt and timeline charts of
[`chart-companion-types.md`](chart-companion-types.md). The cause of the failures in other libraries is an
assumption, not a verified finding; the rules below stand on their own.

## 1. Types (C++; no kind flag)

| Type | Meaning | Representation |
| --- | --- | --- |
| `Instant` | an absolute point on the UTC timeline | `int64` microseconds since 1970-01-01T00:00:00Z (about plus or minus 290,000 years) |
| `DateTimeOffset` | an Instant plus the offset it was written with | `Instant` and `int16` offset minutes (-1439 to 1439); equality and order use the Instant only |
| `LocalDateTime` | a civil date and time with no zone | year, month, day, hour, minute, second, microsecond; it cannot be compared with an Instant without a zone |
| `DateOnly` | a civil date | year, month, day |

The distinction is in the type system, not in a `Kind` field (the .NET `DateTimeKind` flag lets an unspecified
value flow into zone arithmetic unnoticed). Data should be `DateTimeOffset` or `Instant`; a `LocalDateTime`
series is accepted only when the axis names a time zone, otherwise a diagnostic.

## 2. Axis time zone

`xaxis: { type: "datetime", timeZone: "utc" | "local" | "+07:00" | "Asia/Ho_Chi_Minh", labelFormat }`.

- The zone is a display and tick-placement property of the axis; the data never changes.
- Ticks of a day or longer are generated in the zone's civil calendar and converted to Instants, so a day is
  23, 24 or 25 hours long across a DST change and labels sit at local midnight.
- A civil time that does not exist (spring forward) or occurs twice (fall back) is resolved by an explicit
  policy (`earlier`, `later`, `reject`; default `later` for gaps, `earlier` for overlaps) with a warning.
- Supported without a database: `utc` and fixed offsets. `local` and IANA ids need a zone provider: the OS
  provider on the platform, or the ICU data lane. If the provider is missing the chart falls back to `utc`
  and reports `TESSERA_CHART_TIME_ZONE_UNAVAILABLE`. Goldens use `utc` or a fixed offset only.

## 3. Precision and the blank-chart rule

- Domain arithmetic is integer: a view is `{origin: Instant, span_us: int64}`; a position is
  `(t - origin)` as `int64`, converted to `double` only as the ratio to `span_us`. Nothing converts an absolute
  epoch to `float`. Geometry handed to the GPU is origin-relative.
- Span limits: a minimum span of 8 ticks of the finest unit shown (so a pixel never maps to less than one
  microsecond) and a maximum of the type's range; zoom and pan clamp to them. A requested domain that is empty,
  inverted, non-finite or outside the limits is replaced by the nearest valid one and reported
  (`TESSERA_CHART_TIME_SPAN`); a chart never draws from a zero-width domain.
- Tick units run continuously from microseconds through milliseconds, seconds, minutes, hours, days, weeks,
  months, quarters, years and decades, chosen from the span and the pixel width.
- Non-increasing or duplicate timestamps in a series are a diagnostic (the line chart already rejects them);
  mixed offsets inside one series are allowed (they are the same timeline).

## 4. Declaring data

- C++: `DateTimeOffset`, `Instant` and `LocalDateTime` values in the series spec.
- TSX: ISO 8601 strings (`"2026-12-08T10:00:00+07:00"`, `"2026-12-08T03:00:00Z"`). A string without an offset is a
  `LocalDateTime` and needs `timeZone`. A bare number is rejected unless the series states its unit
  (`epoch: "s" | "ms" | "us"`), because a number carries no unit and no zone.
- Parsing is exact (no locale, no float); a malformed string is a diagnostic with the record path.

## 5. Business-time axes

A trading calendar (sessions, holidays) is a separate scale that maps instants to a compressed axis; it is
built on the same Instant and zone rules and used by the stock chart (`StockBusinessScale`, see
[`chart-companion-types.md`](chart-companion-types.md) section 2). It is not a mode of the linear scale.

## 6. Evidence

Unit tests with no wall clock: round trips of the types and ISO parsing, ordering and equality, zone ticks
across a fixed-offset change and (with the zone provider) a DST change, civil gap and overlap policies,
zoom across 12 orders of magnitude (1 microsecond to 10,000 years) asserting a non-empty scene and strictly
increasing ticks, origin-relative equality with an exact integer reference, and a golden of an extreme zoom.

## 7. Implementation status

Landed (pure, deterministic, no wall clock; tests under `tests/unit`):

| Piece | Where | Test |
| --- | --- | --- |
| Calendar, `Instant`, `DateOnly`, `LocalDateTime`, `DateTimeOffset` | `include/tessera/time/`, `src/time/` (library `tessera_time`; no existing time location, and the module has no chart dependency) | `time_calendar` |
| Strict ISO 8601 parse and format with error code and byte position | `time/iso8601.hpp` | `time_iso8601` |
| `TimeZone` (Utc, fixed offset), gap and overlap policy, `ZoneProvider` seam | `time/time_zone.hpp`, `time/zone_provider.hpp` | `time_zone` (fake DST provider) |
| Named and local zones: `ZoneDatabase` seam, **not implemented** (`ZoneUnavailable`) | `time/zone_database.hpp` | `time_zone` |
| `ChartTimeView`: integer mapping, exact pixels, clamping, repair (`TESSERA_CHART_TIME_SPAN`) | `ui/chart/chart_time_view.hpp` | `chart_time_view` |
| Zone-aware ticks, microseconds to decades (`chart_zoned_time_ticks`) | `ui/chart/chart_time_axis.hpp` | `chart_time_axis` (zoom sweep) |
| Diagnostics `TESSERA_CHART_TIME_*` (zone, span, order, local without zone, epoch unit, parse) | `ui/chart/chart_time_diagnostics.hpp`, `chart_time_input.hpp` | `chart_time_input` |
| Business-time scale: sessions per weekday, holidays, zone, inverse, ticks | `ui/chart/stock_calendar.hpp` | `stock_calendar` |

Notes: calendar values are limited to years -280000 to 280000 (the int64 microsecond range reaches about
plus or minus 292,000 years, so an `Instant` near either end has no civil form); views live inside years
-279999 to 279999. A zone provider only reports the UTC offset at an instant; civil-to-instant assumes at
most one transition in any two-day window. `chart_time_ticks` (UTC epoch seconds) is unchanged for existing
callers. Still open: wiring into `ChartSpec` / the options object, the OS and ICU zone providers, label
formats and the extreme-zoom golden.
