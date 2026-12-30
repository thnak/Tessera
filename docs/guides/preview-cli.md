# Headless preview CLI (`tessera_preview`)

Status: implemented. Companion to [`compiler-wasm.md`](../design/compiler-wasm.md)
(the browser Studio preview) and [`agent-automation.md`](agent-automation.md)
(automation ids and scripts).

The web Studio previews a `.tsx` in the browser: the Wasm compiler lowers it, the
WebGPU canvas paints it, and the page's animation clock drives it. `tessera_preview`
is the same evaluation as a native command line — no browser, no window, no wall
clock — for headless development and CI:

```bash
tessera_preview --png out.png path/to/Page.tsx \
    --script clicks.txt --times 0,0.25,0.5 \
    --stylesheet page.css --font designer/web/public/fonts/IBMPlexSans-Latin.ttf
```

## Path, script, times

- **Path** — one `.tsx` file (the first component in it, or `--component NAME`).
  `--stylesheet FILE` supplies the author CSS the source imports as `./Preview.css`
  (the single-file preview's second textarea); omit it for the built-in sheet.
  `--file NAME` overrides the project-relative name the automation ids hash with,
  `--salt` the project salt.
- **Project** — `--project DIR` previews the whole folder instead of one file: the entry
  is `app.entry` of its `tessera.json`, the salt is `app.namespace` (unless `--salt`
  overrides), and the files it imports — relative and package specifiers alike — plus
  its stylesheets, theme, catalog and `ui/services.json` are staged by the shared folder
  loader (`project_load`). It is mutually exclusive with the file path and with
  `--file`/`--stylesheet`. A folder with no `tessera.json`, or no `app.entry`, is a setup
  error (exit 2); a project that does not evaluate prints the whole-project diagnostics
  document. The MCP `snapshot`/`query_style`/`pick` tools without `source` take the same
  folder through the same loader, and the MCP `screenshot` tool runs this CLI as a child process
  ([mcp-server-v1.md](../specs/mcp-server-v1.md) section 7). The sibling CLIs take the same flag: `tessera_scene_preview
  --scene-json OUT --project DIR` (and `--input-json ... --script ... --project DIR`) writes the
  canonical snapshot document, and `tessera_scene_frame --png OUT --project DIR` renders the
  frame — each byte-identical (document) or command-identical (frame) to the direct driver
  over the loaded project. In project mode the folder names its own stylesheet and theme, so
  `--stylesheet`/`--theme`/`--theme-id`/`--file` stay single-file-only on those two.
- **Script** — `--script FILE` (or `-` for stdin) is the interaction grammar the
  snapshot gates already use: one `click <automationId>` step per line (`#` comments
  and blank lines ignored; `platform`/`resource` steps ride along). Pin ids with
  `automationId="101"` on the element so a script survives structural edits. A
  malformed line refuses the whole run before anything is painted.
- **Times** — `--times t0,t1,...` are seconds on the manual clock
  (`runtime::ManualClock`, the same clock the Studio page feeds from
  `requestAnimationFrame`). One frame is painted per time, in order, so a
  transition started by a click can be captured part-way exactly. Times must be
  finite and non-decreasing. The default is `0`.

## Output

- `--png PATH` writes the first frame; with several times, name a `%d` pattern
  (`frame%d.png`) or pass `--png-dir DIR` (frames land as `<stem>1.png`,
  `<stem>2.png`, ...). `-` writes PNG bytes to stdout (single frame only).
- `--backend vulkan` (default where built) renders through a real offscreen
  device — lavapipe (Mesa's software Vulkan driver) in CI; `lavapipe` is the same
  spelling. `--backend null` records the command stream on the memory backend and
  writes no pixels; pair it with `--dump-commands` for the per-frame draw counters.
- `--size WxH[@DPI]` sets the logical viewport and physical target (logical x DPI),
  default `320x240@1` — the fixed rectangle the Wasm preview module uses.
- `--font PATH` loads font bytes: text is measured with that face at layout and
  painted with it. Without it, text boxes use the deterministic stub measurer and
  runs are counted as skipped, exactly as the font-free browser preview behaves.

## Exit codes

- `0` — frames written (or commands dumped on the null backend).
- `1` — the source produced no scene (compiler diagnostics follow on stderr).
- `2` — usage/setup: unreadable input, bad script, bad times, no device.

Per-click results (`found`/`dispatched`) print to stdout, one line per `click`
step, in script order.
