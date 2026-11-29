## Charts: multi-series raster, hosted stream dashboard, Pie/Donut

Three landings in one branch (rebased on main after #1124).

**#1117 multi-series ChartSurface.** `LineChartConfig::extra_series` puts several series on one raster, column ring, decimation buffer and texture; `ChartSurface` owns one `ChartSeriesRing` per series (`series(i)`, `series_count()`); the raster tracks each series' newest/oldest timestamps and rewrites from the earliest column any changed series reaches. Single-series output is unchanged (`area_scrolled` golden untouched). `multi_scrolled` ThorVG golden and incremental == fresh tests.

**#1111 hosted dashboard.** `HostedStreamDashboard` (samples/stream_dashboard) rebuilds the four panels as two-series `ChartSurface`s hosted in-pass through `ChartSurfaceHost`, sharing the scripted load with the box scene (`stream_load.hpp`). `hosted_dashboard_golden` runs on lavapipe: determinism, band-only uploads past the window, accessibility, frames 40/200/800 baselines. The box scene stays for the CPU goldens and the zero-allocation proof.

**Latent CMake bug fixed.** `tessera_rhi_vulkan` is defined by a directory added after `src/ui/chart`, so the `if (TARGET tessera_rhi_vulkan)` blocks of `chart_line_golden` and `chart_area_golden` were always false: their lavapipe halves (#1097, #1112) were never compiled or run. They are now linked through a deferred call and pass on lavapipe (one unused variable fixed).

**#1076 Pie/Donut.** `PieChartRaster` (path seam, redraw only on a value change), `ChartSurface::make_pie` (a slice is a series; `set_value`), accessibility text with every slice's value and share, TSX `PieChart`/`DonutChart` boxes plus `chart.css`, gallery page entry (the charts goldens are re-baselined on lavapipe at the taller 900 px page, because the page already squeezed its content at 520). `chart_pie_surface` and `chart_pie_golden` (exact slice colours, golden).

### Verification
- Linux (GCC 15 -Werror, lavapipe): chart_line, chart_pie, chart_surface, chart_pie_surface, chart_surface_scene, chart_surface_host, chart_surface_host_inpass, chart_line_golden, chart_area_golden, chart_pie_golden, hosted_dashboard_golden, chart_node*, chart_series_ring, gallery_charts_runtime, gallery_golden_charts_*, library_controls_style, stream_dashboard_golden/allocation all pass.
- `python -B scripts/gates.py --quiet` 15/15; public-api baseline updated (additive).

Closes #1117
Closes #1111 (remainder split to #1127)
Closes #1076 (remainder split to #1128)

🤖 Generated with [Claude Code](https://claude.com/claude-code)
