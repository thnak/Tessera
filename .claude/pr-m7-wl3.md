## Wayland IME via zwp_text_input_v3

Closes #1088. Refs #1089 (split into #1096; the HAL API has to be decided first). Follow-up for the dropped `delete_surrounding_text`: #1095.

- `window_wayland_text_input.{hpp,cpp}`: binds `zwp_text_input_manager_v3`, creates the per-seat input (either global order), enables on `enter`, disables on `leave`, maps `set_text_input_rect` to `set_cursor_rectangle` (replayed on every enable, deduplicated otherwise).
- Each `done` batch goes through the existing X11 pre-edit state machine, so Wayland delivers the same contract: Composition Start/Update/End with a byte caret, committed text as `EditText` before `CompositionEnd` (split on character boundaries past one payload), focus loss ends an uncommitted pre-edit without committing it. A stale `done` serial is still applied.
- CMake: the text-input-v3 XML is optional; without it the window builds with no IME and the fake-compositor tests are skipped.
- Fake compositor: `harness/fake_wayland_text_input.hpp` (manager, request recording with commit semantics, enter/leave/preedit/commit/delete/done commands) and `window_wayland_text_input_tests`.

Verification: gates 15/15, clang-format check, Linux (GCC 15 -Werror, lavapipe box) `ctest -R window_wayland` passes. Real IBus/fcitx5 behaviour is a manual check. No Windows build run: only Linux-guarded sources and tests changed.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
