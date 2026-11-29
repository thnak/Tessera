# Android ShellService wiring, live portal check, store imports in the whole-project tools

Refs #1160, Refs #1121

## What

- **#1160 (Android)**: the shell now owns a `ShellService` over `create_android_shell_backend(..., android_open_url)` (`android/app/src/main/cpp/shell_services.hpp`: completion queue, `WorkerIoExecutor`, back end, service in one owner with a fixed destruction order). New additive `WindowHost::attach_completions` hands the queue to the host's loop (drain each tick, wake the park); `start_host` attaches, `stop_host` detaches, and a leaked host leaks the services with it. Host-tested (`app_window_tray` has a new case); the NDK/emulator run is not possible here and is tracked in #1205.
- **#1160 (portal)**: new `appfw_shell_portal_live` runs the OpenURI launcher against a real session bus (skips with none; `TESSERA_LIVE_PORTAL_EXPECT=accept|refuse`). It found a real bug the loopback suite could not: the AUTH line was sent twice, so a live `dbus-daemon` answered `ERROR` after BEGIN and the launcher stalled to its deadline. Fixed (`out.clear()`), with a loopback regression assertion. Against `dbus-run-session` the refusal is now immediate.
- **#1121**: design note (`docs/design/store-i18n-shims.md`, "Single-source tools and multi-file input"). First slice: `ProjectWalk` (whole-project diagnostics, scene preview, CSS report) now binds store imports with `import_stores` before the importer's expansion, from a side cache of declaring files, keeping the unit/sheet order. The import list is snapshotted before expansion because the store import is dropped from the tree. New `scene_store_import` test.

## Follow-ups

- #1204: MCP `get_ir` (does not expand shims at all) multi-file input.
- #1205: Android emulator run, first caller, live portal in a Flatpak.

## Verification

Linux box (GCC 15, lavapipe): `app_window_tray`, `appfw_shell_portal`, `appfw_shell_portal_live` (under `dbus-run-session`), `appfw_shell_android`, `scene_store_import`, `scene_project`, `scene_catalog` and the other built `scene_*` tests pass. `gates.py --quiet` 15/15, clang-format 22.1.3 clean. Windows build not run (the worktree build dir resolved to another worktree's tree).

🤖 Generated with [Claude Code](https://claude.com/claude-code)
