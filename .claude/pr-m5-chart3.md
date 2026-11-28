## ChartSurface: texture-backed chart unit with band uploads (#1082)

- New `ChartSurface` (`include/tessera/ui/chart/chart_surface.hpp`, `src/ui/chart/chart_surface.cpp`): owns the RGBA8 RHI texture, a Sparkline or Line raster and the `ChartSeriesRing` handle for developer C++; `update()` uploads only rewritten column bands via `write_region`, retries after a raster or upload failure, `invalidate()` / `recreate_texture()` handle device loss, `accessibility()` gives role/label/value text.
- Bug fix found on the way: `LineChartRaster::invalidate()` / `set_value_range()` never cleared the invalid flag after a successful redraw, so every later update was a full redraw. Regression assertion added to `chart_line`.
- Spec: chart-line-v1.md section 9 (design note). Public-api baseline updated.
- Tests: new `chart_surface` (null device) plus `chart_line` and `chart_line_golden` on lavapipe (Linux, GCC 15 -Werror) and Windows vs2026 Release builds.

Not done, filed: #1086 (scene paint path + accessibility tree), #1087 (TSX Sparkline/LineChart/AreaChart and stream_dashboard move). The engine has no scene paint kind for a texture surface yet, so the TSX components cannot land in this PR.

Refs #1082

🤖 Generated with [Claude Code](https://claude.com/claude-code)
