# Dropzone

The file drop area, written against the [template](_template.md), following the catalogue row in [form-controls](../../design/component-catalogue/form-controls.md).

```text
---
component: Dropzone
family: Form Controls
tier: 3
status: current
implementation: partial (packages/tessera-ui/Dropzone.tsx, dropzone.css; theme goldens not recorded)
verified_by: [gallery_files_runtime]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `description`, `browseLabel`, `overLabel`, `accept`, `multiple`, `error`, `disabled`, `onFile`, `onFilesRejected` | section 3 |
| Behavior | Takes dropped files; a press opens the file dialog | DZ1 to DZ6 |
| Accessibility | One `button` | AR1 to AR3 |
| Theming | Parts `tdzn*`; `dropzone.css` | section 6 |
| Compatibility | Prop names, classes | AV1 |

## 2. Intent and ownership

An area that takes files from the desktop, with the file dialog as the second way in. An app needs no C++.

- **Owns:** The drop target, the dialog it opens, the look while files are over it.
- **Does not own:** The list of files, their contents, size checks and upload (the caller).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Title, name prefix and dialog title | Compile error when missing |
| `description` | text | `""` | Muted help | n/a |
| `browseLabel` | text | `"Browse files"` | Visible hint and name suffix | n/a |
| `overLabel` | text | `"Release to add"` | Title while files are over the area | n/a |
| `accept` | comma-separated extensions | `""` | Files taken (`"png,.jpg"`); empty takes any | A MIME type is ignored |
| `multiple` | bool | true | Several files; otherwise the first only | n/a |
| `error` | text | `""` | Status message; invalid look | n/a |
| `disabled` | bool | false | No drop, no press | n/a |
| `onFile` | `(path: string, name: string, index: int, count: int) => void` | none | One chosen or dropped file | n/a |
| `onFilesRejected` | `(count: int) => void` | none | Dropped files that were refused | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| DZ1 | A drop MUST report each accepted file through `onFile`, in the offered order, and then the refused count through `onFilesRejected`. | Nothing is lost without a word. |
| DZ2 | A file whose extension `accept` does not list MUST be refused. | The drop and the dialog take the same files. |
| DZ3 | While files are over the area it MUST carry `tdzn-over` and show `overLabel`. | The target is visible before the release. |
| DZ4 | A press (click, Enter, Space) MUST open the file dialog, and no second one while one is up. | Keyboard and pointer reach the same result. |
| DZ5 | A disabled area MUST take neither a drop nor a press. | Disabled means inert. |
| DZ6 | The component MUST NOT open or read a file. | Paths only; the UI thread does no I/O. |
| AV1 | A theme may restyle the border and icon; the dashed border is not a contract. | Look is themeable. |

The limits of a drop (16 files, path rules) and the platforms are in [drag-and-drop-v1](../drag-and-drop-v1.md) section 9; the dialog is [behavior-hooks-v1](../behavior-hooks-v1.md) section 12.1. Web and Android have neither: a press shows "Could not choose a file".

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The area is one focusable `button` named "<label> <browseLabel>" with `aria-disabled`. | 4.1.2 |
| AR2 | Everything a drop does MUST be reachable from the keyboard through the dialog. | 2.1.1, 2.5.7 |
| AR3 | The error and a dialog failure are visible text. | 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `root` | target | `tdzn` |
| `dropArea` | target | `tdzn-area` |
| `uploadIcon` | delegatesTo Icon | `tabler:upload` |
| `title` | target | `tdzn-title` |
| `description` | target | `tdzn-description` |
| `browse` | target | `tdzn-browse` |
| `statusMessage` | target | `tdzn-error`, shared `field-status` part |

- **Attributes:** `aria-label`, `aria-disabled`.
- **Variables:** none; the sheet reads role tokens only.
- **Theme keys:** `base`, `tdzn-over`, `tdzn-invalid`, `tdzn-disabled`.
- **Tokens read:** `--surface`, `--surface-hover`, `--on-surface`, `--on-surface-muted`, `--border-strong`, `--border-width`, `--accent`, `--danger`, `--focus-ring`, `--radius-md`, `--space-*`, the font tokens.

## 7. Relationships

- **Composes:** `Icon`.
- **Hooks:** `useDropTarget`, `useFileDialog`.
- **Families:** Form Controls, beside [`FileInput`](FileInput.md).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| DZ1 to DZ5, AR1 to AR3 | `gallery_files_runtime` | rest, over, disabled, failed | Wrong files, no dialog |
| DZ6 | `file_drop` (the engine never opens a path) | n/a | Review |
| AV1 | Evidence gap: the `files` page has no recorded goldens yet | rest, invalid, disabled, per theme and RTL | Unreadable theme |

## 9. Current state

Built for Win32, X11 and Wayland; the theme goldens of the `files` gallery page are not recorded yet. Not covered: previews, progress and upload, which are the caller's; a per-file size limit, since a drop carries no size.

## 10. Decisions and open questions

- **DEC1:** One callback per file, because a behavior callback carries scalar values only.
- **DEC2:** The component keeps no file list: the caller owns the value.
