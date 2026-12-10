# MediaTheme

A nested theme scope for media chrome; the catalogue lists it with no named parts, so this spec supplies the variable contract. Mechanism: [theme-scoping.md](../../design/theme-scoping.md).

```text
---
component: MediaTheme
family: Utility
tier: 0
status: draft
implementation: partial (packages/tessera-ui/MediaTheme.tsx, media-theme.css); no media component reads the variables yet
verified_by: [library_layout_utility]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `scheme`, `children` | section 3 |
| Behavior | Defines the `--media-*` variables for the subtree | FR1, FR2 |
| Accessibility | None; colours only | AR1 |
| Theming | One target and four variables | section 6 |
| Compatibility | New variables are additive | AV1 |

## 2. Intent and ownership

Captions and controls over a frame need a stable contrast independent of the page theme. A scope class does it with no runtime.

- **Owns:** the `--media-*` variables and the scope box.
- **Does not own:** the media components that read them (Image, Video, a gallery), or the page theme.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `scheme` | `auto`, `light`, `dark` | `auto` | `auto` derives from page tokens; the others pin values | Unknown defines nothing (inherits) |
| `children` | nodes | empty | The scoped subtree | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | `light` and `dark` MUST pin every `--media-*` variable to a fixed value. | Chrome over a frame must not follow the page. |
| FR2 | `auto` MUST define the same variables from page tokens. | Consumers need one contract. |
| AV1 | A theme may retune the pinned values; it may not remove a variable. | Consumers rely on the names. |

| State | Carried by | Painted by |
|---|---|---|
| scheme | class `tmt-<scheme>` | `scope` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | No role; pinned pairs keep 4.5:1 for text and 3:1 for controls. | 1.4.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `scope` | target | `tmt` box (`tmt-<scheme>` sets the variables) |

- **Attributes:** none.
- **Variables:** `--media-scrim`, `--media-on-scrim`, `--media-control-surface`, `--media-control-on`.
- **Theme keys:** `base`, `variant:light`, `variant:dark`.
- **Tokens read:** `auto`: `--surface-sunken`, `--surface`, `--on-surface`.

## 7. Relationships

- **Composes:** nothing. **Families:** Utility, with Theme.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, AR1 | `library_layout_utility` (lowers; sheet defines the three schemes) | all schemes | Missing scheme rule |
| AV1 | Evidence gap: no contrast check | dark, light | Low contrast |

## 9. Current state

The scope exists. Gap: Image/Video chrome does not consume the variables yet; no contrast check.

## 10. Decisions and open questions

- **DEC1:** a class scope rather than a runtime provider: no context is needed for plain custom properties.
