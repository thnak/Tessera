# Interaction defaults v1

Status: accepted decisions (owner, 2026-12-05); implementation is tracked per issue below and most
rows are not implemented yet. Decision records: [ADR-090](../../decisions/ADR-090-no-imperative-animation-apis.md),
[ADR-091](../../decisions/ADR-091-in-app-drag-and-drop.md). Issues: #1325 (this spec), #1326, #1327, #1328, #1324.

## 1. Principle

Tessera defines its own default interaction behavior, and it is the same on every platform. It does
not copy each operating system. The OS is consulted only where the platform owns the capability
(section 2). A platform difference is a **named profile** an app opts into, never an accident of the
host.

## 2. Where the OS is consulted

| Capability | Source | Why |
|---|---|---|
| Text input method (IME), dead keys | OS | Only the OS knows the user's input method |
| Clipboard contents, file dialogs, external file drops | OS through the platform shell | The OS owns them |
| Accessibility tree delivery | OS bridges (UIA, AT-SPI, NSAccessibility) | Assistive technology reads the OS API |
| Reduced motion, text scale, color scheme | OS setting, read through the HAL into `MediaContext` | A user preference |
| Cursor shape availability, window chrome | OS | The platform draws them |
| Everything else in this document | Tessera | One behavior, testable on every platform |

## 3. Constants

One named table in code (`GestureConfig` and the text-selection settings), overridable through
runtime configuration, never read from the OS. Today `GestureConfig` holds `tap_slop` = 8 px and
`double_tap_ms` = 300 ms. This spec fixes the rule, not new numbers: any threshold in a row below
reads that table, and a change to a value is a change to the table and its test.

## 4. Text selection (static and editable)

- **Word and paragraph.** Double-click (or double-tap) selects a word, triple-click the paragraph
  (the enclosing block). Boundaries follow Unicode UAX #29 (word and grapheme) and UAX #14 (line
  break) and are identical on every platform; the OS word-break is not used. Click count and slop
  come from the table of section 3.
- **Select all (Ctrl+A, Cmd+A on macOS).** Decided 2026-12-05 (#1326):
  1. A focused editable field selects its own content.
  2. Otherwise the selectable text of the nearest **selection scope** ancestor.
  3. When no ancestor declares a scope, the whole window content.
  The way a scope is declared (a CSS value or property) is the open point of #1326 and is decided in
  that issue's slice, with the `user-select` rules of [text-editing-v1.md](text-editing-v1.md) section 6
  unchanged: `user-select: none` islands are skipped.
- **Range across `Text` nodes** inside one scope, in reading order, with a bounded size and a
  plain-text copy that puts a newline between blocks. The controller refuses a range across scopes.
- **Selection paint and handles**: `::selection` (#1306), and touch handles for static text as for
  fields (G-02 in text-editing-v1.md).

## 5. Context menu

Decided 2026-12-05 (#1327): the default menu is **drawn by Tessera on the overlay layer**, identical
on every platform, themed, operable by keyboard and screen reader, and replaceable.

- Items: Copy, Cut, Paste, Select All, Undo, Redo. Enabled state follows the selection, the
  clipboard and the field (secure fields offer no Copy or Cut; read-only fields offer Copy and
  Select All).
- Triggers: secondary button, Shift+F10, the Menu key, and long-press on touch (the arena decides
  between the menu and the selection handles).
- `onContextMenu` on `View` and `Text` carries the position and whether the trigger was the keyboard;
  `preventDefault` suppresses the default menu; the `ContextMenu` library component builds app menus.
- It depends on the overlay work (#1210, #305). Destructive items confirm
  ([platform-shell-v1.md](platform-shell-v1.md) section 4).

## 6. Gesture and pointer props

Open design item #1328, not a rejection (see [react-compat.md](jsx-intrinsics-v1/react-compat.md)):
`onDoubleClick`, `onLongPress`, `onWheel` on ordinary elements. The recognizers exist
([scroll-and-gestures-v1.md](scroll-and-gestures-v1.md) section 5); the work is the names, the
payloads and the click-synthesis rule when a double-click handler is present. Drag is ADR-091.

## 7. Scrolling and overscroll

- **Overscroll default.** One Tessera profile on every platform; the `platform` request of
  [animation-v1.md](animation-v1.md) section 7 is an explicit opt-in, not the default. The default
  effect is `stretch` for touch and pen input and `none` for wheel and trackpad, a rule by **input
  kind**, not by operating system. Decided 2026-12-05 (#1325); the exact default effect for each input
  kind is open to the owner and is the one value to confirm when the implementation slice starts.
- **Not decided here** (rows still to write, #1325): wheel step and smoothness (#1274), scrollbar
  visibility and size (#1280), fling decay, focus ring, press and hover feedback, caret width and
  blink (#1273), undo and redo scope.

## 8. How a row is added

Every behavior in this spec has: the Tessera default, what an app overrides (CSS property, prop or
hook), the OS inputs if any (section 2), and the test that proves it. A row without a test is marked
**not implemented**.
