# Chart export and the data table

Status: implemented for the options chart (`chart_export.hpp`, `chart_export_png.hpp`).

## 1. Writers

| Format | Function | Notes |
| --- | --- | --- |
| CSV | `chart_to_csv(spec, options)` | one row per category and a column per series (a point per row, with the series name, for scatter and bubble); RFC 4180 quoting; a text cell starting with `=`, `+`, `-`, `@`, tab or CR gets a leading apostrophe (spreadsheet formula injection); numbers are shortest round-trip, a gap is empty; lines end in `\n` |
| SVG | `chart_to_svg(spec, w, h, text, options)` | a standalone document: the scene's shapes as `<path>`, text runs as `<text>` (only with a text backend, as in the raster), `<title>` and `<desc>` (the text alternative), a background when asked; deterministic; the final data, never an animation frame; an annotation image is not embedded |
| PNG | `chart_export_png(raster, background)` | the retained raster ("capture") through the harness PNG encoder, in the separate library `tessera_chart_export_png`; with a background the image is composited opaque |

The SVG resolves responsive rules for its width and draws the no-data and loading states as their first
frame.

## 2. The data table (accessibility fallback)

`chart_data_table(spec, max_rows)` returns the caption (the title, or "<type> chart"), the column names and
the rows as strings (at most six significant digits, a gap is "no data"), capped at `max_rows` (200, like
the description) with `truncated`. `chart_data_table_text` is the tab-separated form: caption, columns,
rows. `ChartSurface::accessibility()` carries it in `data_table` next to the role, label, description
and live text, so a binding can expose the table a screen reader reads in place of the picture. The
per-point focus children of the accessibility tree stay open (see [`chart-interaction.md`](chart-interaction.md)).

## 3. Tests

`chart_export` (CSV quoting and injection, data table and its surface form, SVG document structure and
determinism, PNG round trip and background).
