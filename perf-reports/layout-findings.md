# Layout findings (tessera_layout_dump)

GCC 15 (libstdc++) and MSVC 19 (Release and Debug) on x64, from `perf-reports/guibench/*/layout.txt`,
`layout_msvc.txt` and `layout_msvc_debug.txt`. Sizes are identical between GCC and MSVC Release
except where noted. `ui::Node` heap objects start on a 64-byte line (`operator new`); the other
types below start where the allocator puts them (16-byte alignment), so a "line" figure is the best case.

| object | bytes | lines | note |
|---|---:|---:|---|
| `std::string` | 32 (MSVC Debug 40) | 1 | |
| `pair<string, string>` (a style delta entry) | **64** (MSVC Debug 80) | 1 | confirmed on MSVC Release and GCC; two lines in an MSVC Debug build |
| `ComputedStyle` | 16 | 1 | one `shared_ptr` |
| `ComputedStyle::Storage` | 64 (MSVC Debug 72) | 1 | |
| `ComputedStyle::Properties::const_iterator` | 80 | 2 | a stack object, but `advance()` is the top self symbol of the style passes |
| `StyleDefaults::Slot` | 64 | 1 | |
| `MatchedStyleMemo::Item`, `SelectorMatch` | 16, 24 | 1 | |
| `ui::Node` | 320 | 5 | line 0 holds the tree links and hot flags; see below |
| `style::StyleNode` | 216 | 4 | one per node in the selector tree |
| `SceneStyleTree::Entry` | 256 | 4 | `StyleNode` view plus the class string copy, one per node |
| `SyncMemo::Entry` | 32 | 1 | hash node about 48 B on libstdc++ (value 40 + next) |
| `frame::StyleBaseline` | 48 | 1 | hash node about 64 B |
| `layout::LayoutInput` | 96 | 2 | `text` straddles lines 0-1 |
| `layout::LayoutBox`, `LayoutReadModel::Entry` | 48, 40 | 1 | |
| `layout::detail::RetainedNode` | 320 | 5 | the box-walk fields (`id`, `box_valid`, `box_left`..) sit on lines 0 and 2 |
| `ui::PaintData`, `paint::PaintCache::Entry` | 232, 688 | 4, 11 | |
| `a11y::A11yNode` | **600** | 10 | three 128-byte inline strings and a 128-byte child array, written for every node |

## Flags

- **64-byte pairs.** A `pair<string,string>` delta entry and a `StyleDefaults::Slot` are exactly one line only
  when the array they live in starts on a line. A `std::vector` of them starts at the allocator's 16-byte
  alignment, so each element spans two lines (and the Debug MSVC pair is 80 B regardless).
- **`Node::id_` is off line 0** (offset 192, line 3). The layout comment says a whole-scene visit touches line
  0 only, but every pass that keys a table by node id (`SyncMemo`, `DiffingStyleProvider`, the layout input,
  a11y) calls `id()`, which is one more line per node. `Node::metadata_` (offsets 200-319) straddles lines 3
  and 4; the a11y walk reads it for every node (`last_modal` and `aria_value` are the top cache-miss symbols of
  an a11y-bound frame, see the HEAD report), and `placement_` (offset 104, 40 B) straddles lines 1 and 2.
- **Per-node tables at 200-600 B**: `SceneStyleTree::Entry` (256), `RetainedNode` (320), `A11yNode` (600) are
  written or read for every node on every whole-tree pass; `PaintCache::Entry` is 688 B in a `std::map`.
