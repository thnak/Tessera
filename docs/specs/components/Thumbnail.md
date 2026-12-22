# Thumbnail

A small framed image with placeholder, skeleton, upload overlay and remove button, against the [template](_template.md); anatomy from the [component catalogue](../../design/component-catalogue/content.md) (Image; Placeholder; Remove button; Upload overlay; Skeleton).

```text
component: Thumbnail
family: Content
tier: 3
status: built
implementation: built (packages/tessera-ui/Thumbnail.tsx, thumbnail.css; `src` is an asset path or an https URL, #1300; frame states verified headless by library_thumbnail_states)
verified_by: [library_content, library_thumbnail_states]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `src`, `onLoad`, `onError`, `size`, `loading`, `empty`, `uploading`, `progress`, `removable`, `removeLabel`, `uploadingLabel`, `placeholder`, `onRemove`, Children | section 3 |
| Behavior | Frame shows image, placeholder or skeleton; overlay while uploading; network picture lazy | FR1 to FR7 |
| Accessibility | `group`; remove is a `button`; upload is a polite `status` | AR1 to AR3 |
| Theming | Targets `image`, `placeholder`, `skeleton`, `upload`, `remove` | section 6 |

## 2. Intent and ownership

Attachments and galleries need a uniform small picture with all its transient states in one place.

- **Owns:** the frame, the state switching, the overlay and the remove button.
- **Does not own:** fetching, caching and decoding the picture (the platform `Image`: an `https://` `src` goes through the installed `NetImageLoader`, [network-images.md](../../design/network-images.md)), the upload (the owner supplies `progress`), and deleting the file (`onRemove`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | What the picture is | Compile error when missing |
| `src` | text: an asset path or an `https://` URL, literal or runtime value | `""` | The picture, drawn `fit="cover"`, `loading="lazy"` | Another scheme fails at run time (`onError`); `""` draws nothing |
| `onLoad`, `onError` | () => void | none | The picture decoded / every source failed (#1300) | none |
| children | any node | none | A picture `src` cannot express (drawn under the `src` picture) | none |
| `size` | `sm`, `md`, `lg` | `md` | 48, 72, 120 px | Unknown value has no size rule |
| `loading`, `empty` | bool | false | Skeleton / placeholder instead of the image | `loading` wins over `empty` |
| `uploading`, `progress` | bool, int | false, 0 | Overlay and percent; progress clamped 0 to 100 | none |
| `removable`, `removeLabel`, `onRemove` | bool, text, () => void | false, "Remove", none | Remove button | none |
| `placeholder`, `uploadingLabel` | text | "", "Uploading" | Placeholder text (empty draws the `tabler:photo` icon) and overlay name | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The picture (`src`, then children) MUST be shown unless `loading` or `empty`. | No flash of both. |
| FR2 | `loading` MUST show the skeleton and hide the image and the placeholder. | Loading state. |
| FR3 | `empty` (not loading) MUST show the placeholder. | No image yet. |
| FR4 | `uploading` MUST draw the overlay with the clamped percent. | Progress feedback. |
| FR5 | `removable` MUST draw a button that calls `onRemove`; without it no button exists. | No dead control. |
| FR6 | A network `src` MUST load lazily (only when the thumbnail comes near the viewport) and be cancelled when the thumbnail leaves the tree. | Grids of hundreds of thumbnails. |
| FR7 | `onLoad` MUST fire once the picture is decoded, `onError` once every source failed; neither while pending. | Owner shows retry or a broken state. |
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
| Image | delegatesTo | `Image` (`tth-picture`, decorative `alt=""`; the group carries the name) owns fetching and decoding. |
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
| FR1 to FR5, AR1 to AR3 | `library_content` (lowers with Skeleton; a call site with an `https://` `src` generates `apply_image_src`) | all | Lowering error |
| FR6, FR7 | `paint_image_remote`, `remote_image_binding`, `codegen_image_remote_runtime`, `appfw_net_image` (the platform `Image` the picture delegates to) | pending, ready, failed, left the tree | Placeholder stuck, lease leak |
| PR1 | `library_thumbnail_states` (generated Host; loading/empty/both/uploading/clamped/remove frames) | all | Visible flash |

## 9. Current state

Built and verified: `library_content` lowers it (with the `apply_image_src` call site) and `library_thumbnail_states` runs every frame state headless against generated C++ (loading wins over empty, progress clamps, remove calls `onRemove`). `src` takes an asset path or an `https://` URL (also a runtime value) since #1300; the child slot remains for anything else. No remaining gap in PR1.

## 10. Decisions and open questions

- **DEC1 (revised, #1300):** The picture is the `src` prop now that an Image `src` may be a runtime value or a URL; the child slot stays for compatibility and for pictures `src` cannot express.
- **DEC2:** The picture is always `loading="lazy"` and `fit="cover"`: a thumbnail grid is the case lazy loading exists for, and a square frame crops rather than letterboxes.
