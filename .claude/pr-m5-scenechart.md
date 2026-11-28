## Chart surface scene hookup (#1086)

Refs #1086. Builds on the ChartSurface commit of #1082 (d07b449c, branch farm-31); merge after it.

- `PaintSink::draw_texture(TextureDraw)`: optional hook (default no-op) for a caller-owned RHI texture quad. `Batched2DSink` maps it to `push_texture`; `ClippedPaintSink` replays it per damage region; the LCD and text-shadow wrapper sinks forward it; the paint cache recorder forwards without recording (the texture is borrowed and changes). `TextureDraw` lives in `texture_draw.hpp`, because `paint_sink.hpp` and `paint_cache.hpp` sit at the 500-line limit.
- `chart_surface_scene.hpp` (header-only): `paint_chart_surface` (quads stretched over a node box), `ChartAccessibilityBinding` (role img, aria-label, value text as aria-description, owning the strings because node metadata is borrowed; the existing tree builder emits it unchanged) and `restore_chart_surfaces` (device-loss recreation after `recover()`). `node.hpp` and `PaintKind` are untouched.
- Tests: `chart_surface_scene` (null device) and, on Vulkan, `chart_line_golden` paints a surface through `Batched2DSink` and compares with the bit-exact `panel_scrolled` CPU composite (3 levels).
- Fix: `src/ui/chart` is added before the top-level `enable_testing()`, so none of its tests (chart_line, chart_surface, chart_line_golden) were registered with ctest. Added `enable_testing()` in the directory like its siblings.

Not in this PR: FramePipeline-driven hosting of surfaces (update, paint and restore called by the frame loop instead of the owner), and the TSX components (#1087).

🤖 Generated with [Claude Code](https://claude.com/claude-code)
