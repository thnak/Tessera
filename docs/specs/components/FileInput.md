# FileInput

The file chooser field, written against the [template](_template.md), following the catalogue row in [form-controls](../../design/component-catalogue/form-controls.md): label, description, drop zone, upload icon, placeholder, file name display, clear button, spinner and status message.

```text
---
component: FileInput
family: Form Controls
tier: 3
status: partial (blocked: no drop events; picker not wired to component)
implementation: partial (packages/tessera-ui/FileInput.tsx, file-input.css; presentational shell)
verified_by: [library_forms_inputs]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `description`, `fileName`, `placeholder`, `browseLabel`, `clearLabel`, `error`, `loading`, `disabled`, `onBrowse`, `onClear` | section 3 |
| Behavior | A zone that reports a press and shows the caller's file name | FR1 to FR6 |
| Accessibility | Zone and clear are separate `button`s; `progressbar` | AR1 to AR4 |
| Theming | Parts `tfin*`; `file-input.css` | section 6 |
| Compatibility | Prop names, classes | AV1 |

## 2. Intent and ownership

A form field for choosing a file. The visible shell is built; the platform picker service now exists (`ShellService` open/save dialogs, issue #1247), and the component still takes a caller-supplied `fileName`/`onBrowse` because there is no file-drop event and no `useFilePicker` binding yet.

- **Owns:** The shell, the display of `fileName`, the zone press and the clear button.
- **Does not own:** Obtaining the file (the caller, once a host capability exists), the file contents, validation of type and size (the caller sets `error`).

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
| `onBrowse` | `() => void` | none | The zone was pressed (click, Enter, Space) | n/a |
| `onClear` | `() => void` | none | The clear button | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The zone MUST call `onBrowse` on a press and MUST NOT when disabled or loading. | The caller owns the picker. |
| FR2 | A non-empty `fileName` MUST replace the placeholder and show the clear button. | Filled state. |
| FR3 | The clear button MUST call `onClear` and MUST NOT be nested in the zone. | Separate hit targets and names. |
| FR4 | While `loading` the zone MUST show a Spinner. | Progress is visible. |
| FR5 | A non-empty `error` MUST render as text and mark the zone invalid. | Color is never the only signal. |
| FR6 | The component MUST NOT read or store the file. | It is a shell. |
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
- **Hooks:** none (controlled).
- **Families:** Form Controls, beside `TextField`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR6, AR1 to AR4 (structure, roles, classes) | `library_forms_inputs` (lowers, validates, generates; the sheet styles every class) | rest | Lowering error, an unstyled class, a color literal |
| Interaction rules | Headless expectations in `packages/tessera-ui/_registration/FileInput.txt` section (c); evidence gap until a runtime test is registered | all | Wrong role, focus or callback |
| AV1, PR1 | Evidence gap: no golden or repaint probe | all | Unreadable theme, parent relayout |

## 9. Current state

The shell is implemented.

**Blocked capabilities.** (1) Opening the OS file picker: `ShellService` open and save dialogs exist (#1247), but no window host owns a service and TSX has no hook over it, so the app's `onBrowse` opens the dialog. (2) Drag and drop of files onto the zone: no external file drag event in the input layer and no window backend delivers one ([component library](../../design/component-library.md) section 3.6, Dropzone).

## 10. Decisions and open questions

- **DEC1:** Ship the shell now so pages can lay out and theme it; wire the picker when the service exists.
- **Open:** whether the picker is a `useFilePicker` hook or an `Overlay`-free service.
