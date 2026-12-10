# Thumbnail

A small framed image with placeholder, skeleton, upload overlay and remove button, against the [template](_template.md); anatomy from the [component catalogue](../../design/component-catalogue/content.md) (Image; Placeholder; Remove button; Upload overlay; Skeleton).

```text
component: Thumbnail
family: Content
tier: 3
status: draft
implementation: partial (packages/tessera-ui/Thumbnail.tsx, thumbnail.css; the image is a child, no src prop)
verified_by: [library_content]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `size`, `loading`, `empty`, `uploading`, `progress`, `removable`, `removeLabel`, `uploadingLabel`, `placeholder`, `onRemove`, Children (the Image) | section 3 |
| Behavior | Frame shows image, placeholder or skeleton; overlay while uploading | FR1 to FR5 |
| Accessibility | `group`; remove is a `button`; upload is a polite `status` | AR1 to AR3 |
| Theming | Targets `image`, `placeholder`, `skeleton`, `upload`, `remove` | section 6 |

## 2. Intent and ownership

Attachments and galleries need a uniform small picture with all its transient states in one place.

- **Owns:** the frame, the state switching, the overlay and the remove button.
- **Does not own:** loading the picture (the owner's `Image` child; `src` must be a compile-time literal until network images land, #1300), the upload (the owner supplies `progress`), and deleting the file (`onRemove`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | What the picture is | Compile error when missing |
| children | `Image` node | none | The picture | Anything else is drawn as is |
| `size` | `sm`, `md`, `lg` | `md` | 48, 72, 120 px | Unknown value has no size rule |
| `loading`, `empty` | bool | false | Skeleton / placeholder instead of the image | `loading` wins over `empty` |
| `uploading`, `progress` | bool, int | false, 0 | Overlay and percent; progress clamped 0 to 100 | none |
| `removable`, `removeLabel`, `onRemove` | bool, text, () => void | false, "Remove", none | Remove button | none |
| `placeholder`, `uploadingLabel` | text | "▣", "Uploading" | Placeholder glyph and overlay name | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The image child MUST be shown unless `loading` or `empty`. | No flash of both. |
| FR2 | `loading` MUST show the skeleton and hide the image and the placeholder. | Loading state. |
| FR3 | `empty` (not loading) MUST show the placeholder. | No image yet. |
| FR4 | `uploading` MUST draw the overlay with the clamped percent. | Progress feedback. |
| FR5 | `removable` MUST draw a button that calls `onRemove`; without it no button exists. | No dead control. |
| PR1 | State switching is style display; no allocation per frame. | Many thumbnails per grid. |

| State | Carried by | Painted by |
|---|---|---|
| idle / uploading | `tth-idle` / `tth-uploading` | overlay |
| loading, empty | style display on the three layers | skeleton, placeholder |

ORD1: `loading` wins over `empty`; `uploading` overlays whatever is shown.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root MUST be a `group` named `label`. | 1.3.1 |
| AR2 | The remove control MUST be a focusable `button` named `removeLabel`, with a visible focus ring. | 4.1.2, 2.4.7 |
| AR3 | The overlay MUST be a polite `status` named "<uploadingLabel> <N>%" only while uploading; skeleton and placeholder are `aria-hidden`. | 4.1.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Image | delegatesTo | `Image` (the child) owns decoding and `alt`. |
| Placeholder | target | `tth-placeholder` |
| Remove button | target | `tth-remove` |
| Upload overlay | target | `tth-upload` |
| Skeleton | delegatesTo | `Skeleton` (`shape="rect"`). |

- **Attributes:** `role="group"`, `role="button"`, `role="status"`.
- **Variables:** none yet (tokens only).
- **Theme keys:** `base`.
- **Tokens read:** `--surface-sunken`, `--surface-raised`, `--border`, `--focus-ring`, `--radius-md`, `--on-surface(-muted)`, font and space tokens.

## 7. Relationships

Composes `Skeleton`, `View`, `Text`; Children slot for `Image`. Family: Content.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR5, AR1 to AR3 | `library_content` (lowers with Skeleton) | all | Lowering error |
| PR1 | Evidence gap: no headless test | all | Visible flash |

## 9. Current state

Implemented with the Image as a child. Gap: no `src` prop (dynamic Image source is `TESSERA_CODEGEN_UNSUPPORTED` until #1300); no headless test.

## 10. Decisions and open questions

- **DEC1:** The picture is a child, as `BannerSlide` does, because an Image `src` must be a literal.
