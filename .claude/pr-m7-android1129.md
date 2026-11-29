## Summary
- Android `OpenUrl` back end (`create_android_shell_backend`) as pure C++ over an injected launcher, tested on every host lane; JNI bridge plus `TesseraUrlOpener` (ACTION_VIEW, CATEGORY_BROWSABLE) for the APK lane.
- Linux portal `OpenURI` launcher over the in-tree D-Bus client, used when `xdg-open` is not on PATH; bounded by one deadline.
- `docs/specs/media-capture-v1.md` (camera, microphone, recording, fake device, 13-point contract list).

## Verification
- Linux box (GCC 15 -Werror): `appfw_shell_open_url`, `appfw_shell_android`, `appfw_shell_portal` pass.
- Windows vs2026 Release: `appfw_shell_android`, `appfw_shell_open_url` pass.
- `scripts/gates.py --quiet` 15/15, `format.sh --check` clean after formatting, docs gate 0 errors.
- Not run: the JNI bridge and Java (no NDK/device), a live portal.

Refs #1129 (follow-up: #1160). Closes #455.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
