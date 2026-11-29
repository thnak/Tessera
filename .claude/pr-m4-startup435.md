Studio preview: held press repaints in the tree (rest of #642) and startup-phase stage machine (slice of #435).

- `PreviewSession` records the PointerDown still held and replays it (plus the hover/pointer) onto the tree rebuilt by an output-driven settle, so `press.pressed` paints while the pointer is down. The replay only reaches the router; slots are not run, so no handler fires twice. New `scene_behavior` test fails without the fix.
- `designer/web/startup-phase.js`: P0/P2/P4 stage ids matching startup-api-v1, layers per stage (custom title bar never frameless), deterministic snapshot; node gate `scripts/ci/studio_startup_phase.mjs`, wired in pages.yml.

Refs #435 (needs startup S3/S5 in Wasm). Closes #642; callback options split to https://github.com/thnak/Tessera/issues/1145.

Verified: Linux GCC 15 scene_behavior; gates 15/15; clang-format 22.1.3.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
