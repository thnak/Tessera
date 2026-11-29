Ports the last two stale WebGPU developer scripts onto the workbench and adds them to the Pages WebGPU gate runner.

- `preview_browser_override_commit.mjs`: opens a Counter project through `ensureProject`/`editEntry`, finds the node with the engine picker (`uiIdAt`), reads the colour through `computedStyle` instead of a flat canvas screenshot, and selects the entry file before the commit so the editor's undo history is the commit's. The 390 px phone section is dropped; `--shots` still writes light/dark inspector shots.
- `preview_browser_project_io.mjs`: component choice through `run.component` (context key, no `#component-select`), collapsed tree folders are revealed before asserting nested rows, and the draft Restore check reselects through another file (the open editor is not refreshed by Restore: #1173).
- `scripts/ci/run_webgpu_browser_gates.sh` now runs `override_commit` and `project_io`; `docs/design/studio-page.md` and a `pages.yml` comment updated.

Verified: both scripts pass against a freshly assembled `build/pages` (wasm-webgpu build on the Linux box, SwiftShader Chromium) alone and through the runner; `gates.py --quiet` 15/15.

Closes #1163
Closes #590

🤖 Generated with [Claude Code](https://claude.com/claude-code)
