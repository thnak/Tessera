# Platform shell v1: clipboard, drag/drop, menus, file dialogs

Status: proposed (Big Step F, defined in [AGENTS.md](../../AGENTS.md#big-steps-group-work-dont-micro-step), section "Big Steps").
Decision: [ADR-030](../../decisions/ADR-030-app-platform-completeness.md) (app-platform
completeness: navigation, restore, shell, i18n, accessibility, data). Companion to
[`services/README.md`](../design/services/README.md), [`input.md`](../design/input.md),
[`security.md`](../design/security.md), and [`mobile-integration.md`](../design/mobile-integration.md).

The platform shell is the OS-facing app surface outside the render tree. It is async,
permission-aware, and never blocks the UI thread.

## 1. Capabilities

| Capability | Windows | macOS | Linux | Android | iOS |
|---|---|---|---|---|---|
| Clipboard text | yes | yes | yes | yes | yes |
| Clipboard files/URI | later | later | later | later | later |
| Drag/drop internal | yes | yes | yes | limited | limited |
| Drag/drop external files | yes | yes | yes | yes | yes |
| Context menu | yes | yes | yes | long-press | long-press |
| File open/save dialog | yes | yes | portal/dialog | SAF | UIDocumentPicker |
| Menu bar | yes | yes | app menu | no | no |
| Tray/status item | yes | yes | later | no | no |
| Window full-screen | yes | post-V1 | yes (X11) | post-V1 | post-V1 |
| Cursor shape (CSS `cursor`) | yes | post-V1 | yes (X11) | post-V1 | post-V1 |
| Global shortcuts | later | later | later | no | no |

In the table, "later" means not in V1 (V1 = first-release scope, [AGENTS.md](../../AGENTS.md#non-negotiables) rule 8);
no later release is assigned in this spec. "post-V1" means the platform backend itself is out of V1 scope
(macOS is deferred by [ADR-010](../../decisions/ADR-010-macos-via-moltenvk-deferred.md); Android and iOS
are Big Step F), so there is nothing to claim in V1. Wayland full-screen is deferred with the Wayland
window backend (#155); X11 is the Linux V1 path. SAF = Android Storage Access Framework;
`UIDocumentPicker` = the iOS document picker; "portal/dialog" = the XDG desktop portal or a
toolkit dialog on Linux. Unsupported capabilities degrade explicitly; no silent no-op.

## 2. Clipboard

```cpp
Task<ClipboardContent> read_clipboard();
Task<void> write_clipboard(ClipboardContent);
bool has_clipboard_format(ClipboardFormat);
```

- V1: `text/plain`; after V1 (no release assigned): HTML/RTF/image/file list.
- Read/write async, bounded size, permission-aware; never block the UI thread.
- Copy/cut/paste commands in text editing use this service.
- Secure fields disable clipboard by default; never log content.
- Preserve line endings/trailing newline policy; normalize on paste.
- Clipboard content is untrusted: no HTML/JS execution, no path traversal.

## 3. Drag and drop

```cpp
struct DragSource {
    DragPayload payload;       // text/uri/file promise
    DragImage image;
    DragActions actions;       // copy/move/link
};

struct DropTarget {
    bool can_accept(const DragPayload&);
    DropAction on_drop(const DropPayload&, Point local);
};
```

- Internal drag: stable ids/payload, no serialization unless crossing processes.
- External drag: file promises/URIs; validate paths, types, sizes; no arbitrary file reads
  until drop is accepted.
- Drag image/preview is a snapshot; autoscroll at edges; keyboard alternative required.
- Drop target decides copy/move/link; destructive move asks/confirms.
- Cancel/escape cancels; no callbacks after window/context teardown.
- Touch: long-press drag with platform-native behavior (the platforms that provide it are not
  enumerated here; the table in section 1 marks Android/iOS internal drag/drop as limited).

## 4. Context menus

- Declarative menu model (items, submenu, shortcut, enabled/checked, separators).
- Open at pointer/keyboard focus; flip/shift/clamp to window/safe area.
- Focus/dismiss/escape/back follow overlay rules; menu is a modal-ish overlay.
- Destructive items require confirmation; disabled reasons are accessible.
- Menus are app-owned; no arbitrary native command execution.

## 5. File dialogs

```cpp
Task<std::optional<FileHandle>> open_file(OpenDialogSpec);
Task<std::optional<Path>> save_file(SaveDialogSpec);
Task<std::optional<Path>> pick_folder(FolderDialogSpec);
```

- Filters, multi-select, default directory, overwrite confirmation.
- Paths are validated/sandboxed; no traversal; returned handles are capability-based.
- Async; cancellation is first-class; no blocking modal loop on the UI thread.
- Recent documents/favorites are platform services, not framework globals.
- Mobile document pickers map to the same API; security-scoped URLs handled by the HAL (hardware/OS abstraction layer,
  [`hal.md`](../design/hal.md)).
- Back ends as implemented (issue #1247): Win32 uses `IFileOpenDialog`/`IFileSaveDialog`;
  Linux uses `org.freedesktop.portal.FileChooser` (`OpenFile`/`SaveFile`, `directory=true` for a
  folder pick) over D-Bus with the same sender+serial authentication and Response-signal parsing as
  OpenURI. The in-tree `FakeShell` scripts paths, a cancel or a delay for TestApp/headless tests.
  Web, Android and macOS return `Unsupported` for the dialog capabilities; the module still enforces
  the one-at-a-time rule, capability handles and `shell_path_check` on every returned path.

## 6. Menu bar, tray, shortcuts

The menu *model* is owned here; window decoration and system-bar appearance are specified in
[`window-chrome-v1.md`](window-chrome-v1.md).

- App menu model: app/file/edit/view/window/help; platform conventions win.
- Tray/status items: icon, tooltip, menu, click action; battery/visibility policy (the policy
  is not specified here).
- Global/menu shortcuts are registered declaratively; conflicts are diagnostics.
- Shortcuts are disabled while IME (input method editor) composition is active unless
  a shortcut declares `allowDuringComposition` (boolean, default `false`) when it is registered; the registration API itself is not specified, see [`input.md`](../design/input.md).
- No command execution from untrusted labels/paths.

## 6.1 Window full-screen

Full-screen is a V1 shell capability on Windows and Linux/X11; the normative contract (operation,
bounds ownership, per-platform mechanism, diagnostics, tests) is
[`window-chrome-v1.md`](window-chrome-v1.md) section 8.4. In brief:

- The app requests it through `app::WindowHost::set_fullscreen(bool)` and reads the resolved state
  from `WindowHost::fullscreen()` / `WindowMetrics::fullscreen`; `fullscreen_supported()` says whether
  the platform can do it at all. The platform owns the mechanism and the pre-full-screen bounds, so
  the app never caches a rectangle, and a repeated request is a no-op.
- Windows covers the monitor the window is on with a borderless window; X11 uses EWMH
  `_NET_WM_STATE_FULLSCREEN` and requires a window manager advertising `_NET_WM_STATE` in
  `_NET_SUPPORTED`. Wayland is deferred with the Wayland window backend (#155), and macOS, Android
  and iOS are post-V1.
- Escape and the platform shortcuts stay with the app and the window manager (same rule as
  [`media-components-v1.md`](media-components-v1.md) section 8); a mode change made outside the app is
  observed through the metrics rather than a dedicated event.
- A platform that cannot do it warns once with `TESSERA_WINDOW_UNSUPPORTED` and the window keeps its
  windowed mode.

### 6.2 Cursor shape

The CSS `cursor` property reaches the native pointer on Windows and X11; the normative contract
(grammar, layers, HAL seam, diagnostics, tests) is
[`window-chrome-v1.md`](window-chrome-v1.md) section 8.5. In brief:

- `hal::Window::set_cursor(hal::CursorShape)` requests a shape, `supports_cursor()` says whether the
  platform can do it at all, and `WindowMetrics::cursor` reports the shape the platform **resolved**,
  like `fullscreen` reports the resolved mode. X11 maps it onto `XCreateFontCursor`/`XDefineCursor`;
  Win32 maps it onto the stock system cursors through `WM_SETCURSOR`.
- The app maps the hovered scene node's resolved `style::CursorKind` onto the HAL enum and calls
  `set_cursor` only when the shape changed, so a static hover makes no platform call. CSS
  `cursor: none` is the one shape that hides the pointer; a platform that cannot hide it keeps the
  default arrow.
- A platform with no pointer-shape source warns once with `TESSERA_WINDOW_CURSOR_UNSUPPORTED` and the
  pointer keeps its shape; the app keeps running.

### 6.3 External URL schemes

`ShellService::submit_open_url` and every `start_open_url` back end enforce one shared scheme
**allow list** (`check_open_url`, `include/tessera/appfw/shell_url.hpp`; issue #1483):

- Accepted: `http:`, `https:`, `mailto:`, `tel:` (matched case-insensitively).
- Refused: `file:` (a distinct `FileScheme` refusal, so a back end that ever intends it must opt in)
  and **every other scheme** — `javascript:`, `data:`, `vbscript:`, `ms-msdt:`, `shell:`, `ftp:`,
  `blob:`, an unlisted custom scheme, and a string with no scheme at all. The list is
  default-deny, so a scheme nobody anticipated cannot slip through.
- The check also refuses invalid UTF-8, any C0/C1 control character, and a scheme shorter than two
  characters (`C:\...` is a drive path, not a URL).
- The Wasm host import (`src/platform/web/host/library_tessera_web.js`) mirrors the list in
  JavaScript before `window.open`.
- `LinkRouter.external_schemes` (default `https`, `http`, `mailto`, `tel`) is a **caller** policy on
  top of the floor: an app may open a subset, never a scheme the floor refuses.

## 7. Threading and errors

- All shell operations are async tasks on `io`/platform executors (see
  [`async.md`](../design/async.md)); results on UI thread.
- Errors are values (`Result`); permission denial is a normal result, not a crash.
- Bound concurrency/queue; cancel on window/app teardown.
- No OS handles leak into UI/components; use capability handles.

## 8. Security

- Treat clipboard/drop/dialog payloads as untrusted.
- Validate file paths, URIs, sizes, MIME types; reject symlink/traversal attacks.
- Do not auto-open dropped executables; confirm risky actions.
- Redact clipboard/path contents in logs/snapshots.
- Permissions are requested just-in-time with rationale; denial degrades gracefully.

## 9. Testing

- Clipboard round-trip, formats, permissions, size limits, secure fields.
- Internal/external DnD, paths, cancel, autoscroll, drop actions.
- Context menu positioning/focus/dismiss/shortcuts.
- File dialogs: open/save/folder, filters, cancel, overwrite, sandbox.
- Menu/tray/shortcut registration/conflicts.
- Headless shell fakes; deterministic async; no real OS dialogs in CI.

## 9.1 Detail design

Capability negotiation:

```cpp
enum class ShellCapability {
    ClipboardText, ClipboardFiles, DragInternal, DragExternal, DropFiles,
    ContextMenu, FileOpen, FileSave, FolderPick, MenuBar, Tray, GlobalShortcut,
    OpenUrl // hand a URL to the system handler: the external form of `a href` (issue #542)
};

struct ShellCapabilities {
    std::uint64_t supported;   // bitmask
    std::uint64_t permissioned;
};
```

- Query capability/permission at startup and on permission changes; never branch on platform
  `#ifdef` in UI code.
- Unsupported capability returns `Error::Unsupported`; the component hides/disables the action
  with an accessible reason.
- Permission denial is a normal result, not a crash; do not repeatedly prompt.

`ShellService` contract:

```cpp
class ShellService {
public:
    Task<Result<ClipboardContent>> read_clipboard();
    Task<Status> write_clipboard(ClipboardContent);
    Task<Result<std::optional<FileHandle>>> open_file(OpenDialogSpec);
    Task<Result<std::optional<Path>>> save_file(SaveDialogSpec);
    Task<Result<std::optional<Path>>> pick_folder(FolderDialogSpec);
    Status submit_open_url(std::string url, WriteCallback);   // fire and forget; scheme policy is the caller's
};
```

- All operations return cancellable tasks; completion is posted to the UI thread.
- Results carry capability handles, not raw OS pointers; handles are validated on use.
- One operation at a time per dialog/menu; whether a second request is queued or rejected is
  not specified here.

Drag/drop state machine:

```text
Idle -> DragEnter -> DragOver <-> DragLeave
                    \-> Drop -> Accepted/Rejected
Any -> Cancelled (escape/window blur/target removed)
```

- `DragPayload` variants: text, URI, file promise, internal node/key. File promises are read only
  after an accepted drop and within a size/time budget.
- Drag source declares copy/move/link; target accepts a subset; move requires an explicit opt-in (its form is not specified).
- Autoscroll is driven by the scroll system; no blocking loop.
- Internal DnD uses stable `(UiId, ItemKey)`/payload ids, never screen coordinates.

Menus/shortcuts:

- Menu model is declarative (id, label key, shortcut, enabled/checked, children).
- Shortcut conflicts are detected at build/startup; platform-reserved shortcuts are not stolen.
- Menus/shortcuts are disabled during IME composition unless a shortcut declares `allowDuringComposition` (boolean, default `false`) when it is registered; the registration API itself is not specified, see [`input.md`](../design/input.md).
- Context menu opening follows overlay positioning/focus/dismiss rules.

Failure/edge cases:

- Window/app teardown cancels pending dialogs/drag; no callbacks after teardown.
- Path traversal/symlink/executable drop -> reject with diagnostic.
- Clipboard oversized/unsupported format -> error/ignore, never partial decode.
- Mobile SAF/security-scoped URLs are held only for the operation lifetime.
- Tray/menu bar unavailable -> hide action; no silent no-op.

Gap-closure decisions:

Gap/question IDs (`G-15`, `Q-14`) refer to
[`app-completeness-gap-resolutions-v1.md`](../architecture/app-completeness-gap-resolutions-v1.md).

- **G-15/Q-14**: capabilities are a bitmask; unsupported/permission-denied returns
  `Unsupported/Denied`, never a silent no-op. External file promises read only after an accepted
  drop, capped at 64 MiB/16 files (configurable). Component shortcuts are scoped to the focused
  subtree; app/global shortcuts win; conflicts are startup diagnostics. Cross-process DnD and
  Linux tray are best-effort and not in V1.

## 10. Deferred/open questions

Items are open (no decision yet).

- Clipboard file/URI formats and per-platform permission prompts.
- Global shortcuts vs accessibility conflicts.
- Linux tray/status-item matrix.
- Security-scoped URL lifetime on iOS/macOS.
- Cross-process drag promise implementation.
