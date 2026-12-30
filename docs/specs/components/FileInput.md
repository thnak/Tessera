# FileInput

The file chooser field, written against the [template](_template.md), following the catalogue row in [form-controls](../../design/component-catalogue/form-controls.md): label, description, drop zone, upload icon, placeholder, file name display, clear button, spinner and status message.

```text
---
component: FileInput
family: Form Controls
tier: 3
status: current
implementation: complete (packages/tessera-ui/FileInput.tsx, file-input.css)
verified_by: [library_forms_inputs, gallery_files_runtime, gallery_golden_files_light, gallery_golden_files_dark, gallery_golden_files_high_contrast, gallery_golden_files_rtl]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `description`, `fileName`, `placeholder`, `browseLabel`, `clearLabel`, `error`, `loading`, `disabled`, `accept`, `multiple`, `manual`, `onFile`, `onFilesRejected`, `onBrowse`, `onClear` | section 3 |
| Behavior | A zone that opens the file dialog, takes dropped files and shows the caller's file name | FR1 to FR8 |
| Accessibility | Zone and clear are separate `button`s; `progressbar` | AR1 to AR4 |
| Theming | Parts `tfin*`; `file-input.css` | section 6 |
| Compatibility | Prop names, classes | AV1 |

## 2. Intent and ownership

A form field for choosing a file: a press opens the operating system's file dialog, and files dragged from the desktop can be dropped on it. An app needs no C++.

- **Owns:** The zone, the dialog and drop target behind it, the display of `fileName` and the clear button.
- **Does not own:** The value (the caller sets `fileName` from `onFile`), the file contents, size checks (the caller sets `error`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Visible label and name prefix | Compile error when missing |
| `description` | text | `""` | Muted help | n/a |
| `fileName` | text | `""` | Display text of the chosen file; non-empty shows the filled state | n/a |
| `placeholder` | text | `"Choose a file"` | Shown while no file | n/a |
| `browseLabel` | text | `"Browse"` | Suffix of the zone name | n/a |
| `clearLabel` | text | `"Clear file"` | Clear button name | n/a |
| `error` | text | `""` | Status message; invalid look | n/a |
| `loading` | bool | false | Spinner in the zone; the zone and clear do nothing | n/a |
| `disabled` | bool | false | No press, no clear | n/a |
| `accept` | comma-separated extensions | `""` | Files the dialog shows and a drop takes | A MIME type is ignored |
| `multiple` | bool | false | Report every chosen or dropped file; otherwise the first only | n/a |
| `manual` | bool | false | No dialog and no drop: the caller obtains the file | n/a |
| `onFile` | `(path: string, name: string, index: int, count: int) => void` | none | A chosen or dropped file | n/a |
| `onFilesRejected` | `(count: int) => void` | none | Dropped files that were refused | n/a |
| `onBrowse` | `() => void` | none | The zone was pressed (click, Enter, Space) | n/a |
| `onClear` | `() => void` | none | The clear button | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A press MUST call `onBrowse` and, unless `manual`, open the file dialog; it MUST NOT when disabled or loading. | One way to choose. |
| FR2 | A non-empty `fileName` MUST replace the placeholder and show the clear button. | Filled state. |
| FR3 | The clear button MUST call `onClear` and MUST NOT be nested in the zone. | Separate hit targets and names. |
| FR4 | While `loading` the zone MUST show a Spinner. | Progress is visible. |
| FR5 | A non-empty `error` MUST render as text and mark the zone invalid. | Color is never the only signal. |
| FR6 | The component MUST NOT read or store the file. | The caller owns the value; the UI thread does no I/O. |
| FR7 | Unless `manual`, disabled or loading, a drop MUST report through `onFile`, with `accept` applied, and the zone MUST carry `tfin-over` while files are over it. | Drop and dialog take the same files. |
| FR8 | A dialog that cannot be shown MUST say so in text. | Web and Android have no dialog. |
| AV1 | A theme may restyle the zone border and icon; the dashed zone is a convention, not a contract. | Look is themeable. |
| PR1 | The component MUST NOT allocate or relayout the surrounding page per keystroke or per repaint beyond its own subtree. | A form of many fields must stay cheap. |

| State | Carried by | Painted by |
|---|---|---|
| filled | `tfin-filled` | `file-input.css` |
| invalid | `tfin-invalid` | `file-input.css` |
| disabled | `tfin-disabled`, `aria-disabled` | `file-input.css` |
| loading | Spinner in the zone | `spinner.css` |

ORD1: disabled and loading both stop the press; disabled additionally dims.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The zone is one focusable `button` named "<label> <browseLabel>" with `aria-disabled`. | 4.1.2 |
| AR2 | The clear control is a separate `button` named `clearLabel`. | 2.5.3 |
| AR3 | The Spinner is a `progressbar` named "Loading". | 4.1.3 |
| AR4 | The error is visible text. | 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `label` | target | Shared `field-label` part |
| `description` | target | Shared `field-status` part: `tfin-description` |
| `dropZone` | target | `tfin-zone` |
| `uploadIcon` | delegatesTo Icon | `tabler:upload`, shipped with the library |
| `placeholder` | target | `tfin-placeholder` |
| `fileNameDisplay` | target | `tfin-name` |
| `clearButton` | target | `tfin-clear` |
| `spinner` | delegatesTo Spinner | In the zone |
| `statusMessage` | target | `tfin-error` |

- **Attributes:** `aria-label`, `aria-disabled`.
- **Variables:** none; the sheet reads role tokens only.
- **Theme keys:** `base` and the state classes of section 4.
- **Tokens read:** `--surface`, `--surface-raised`, `--surface-hover`, `--on-surface`, `--on-surface-muted`, `--border-strong`, `--border-width`, `--accent`, `--danger`, `--focus-ring`, `--radius-md`, `--control-height`, `--control-height-compact`, `--control-padding-x`, `--space-*`, the font tokens.

## 7. Relationships

- **Composes:** `Icon`, `Spinner`.
- **Hooks:** `useFileDialog`, `useDropTarget`; the value is controlled.
- **Families:** Form Controls, beside `TextField`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR6, AR1 to AR4 (structure, roles, classes) | `library_forms_inputs` (lowers, validates, generates; the sheet styles every class) | rest | Lowering error, an unstyled class, a color literal |
| Interaction rules | Headless expectations in `packages/tessera-ui/_registration/FileInput.txt` section (c); evidence gap until a runtime test is registered | all | Wrong role, focus or callback |
| FR1, FR7, FR8 | `gallery_files_runtime` | rest, over, disabled, failed | Wrong file, no dialog |
| AV1 | `gallery_golden_files_*`, `gallery_golden_fields_*` | rest, filled, invalid, per theme | Pixel difference |
| PR1 | Evidence gap: no repaint probe | all | Parent relayout |

## 9. Current state

Complete on Win32, X11 and Wayland ([drag-and-drop-v1](../drag-and-drop-v1.md) section 9, [behavior-hooks-v1](../behavior-hooks-v1.md) section 12.1). Web and Android have neither drop nor dialog. `HtmlFileInput` (`input type="file"`) uses `manual`.

## 10. Decisions and open questions

- **DEC1:** The component opens the dialog itself; `manual` keeps the earlier caller-run picker.
- **DEC2:** The caller owns the displayed name, so a form can reset it.
