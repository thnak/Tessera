# Content

Read-only presentation of text, media, identity and metadata.

Part of the [component catalogue](README.md). Columns: the Astryx public name, the
package it ships in (`core`, `charts`, `richtext`, `vega`, or the experimental `lab`),
its named anatomy parts, and the Tessera component that fills the role today.

| Component | Package | Anatomy (named parts) | Tessera |
|---|---|---|---|
| `Avatar` | core | Photo; Initials; Default icon; Status dot | Built — Avatar |
| `AvatarGroup` | core | Avatar children; Overflow indicator | Built — AvatarGroup |
| `Blockquote` | core | Rule; Quotation; Attribution | Built — Blockquote |
| `Citation` | core | Container; Icon; Label text; Number | Built — Citation |
| `Code` | core | Container | Built — Code |
| `CodeBlock` | core | Header Bar; Header Title; Line Numbers; Code Body; Highlighted Lines; Copy Button | Built — CodeBlock (no syntax colouring) |
| `DiffViewer` | lab | — | Planned |
| `EmptyState` | core | Container; Icon; Title; Description; Actions | Built — EmptyState |
| `Icon` | core | Glyph | Built — Icon |
| `Kbd` | core | Shortcut; Key badge | Built — Kbd |
| `LogStream` | lab | — | Planned |
| `Markdown` | core | Document; Heading; Paragraph; List; Code block; Blockquote; Table; Divider; Image | Built — Markdown (#1615; runtime intrinsic and `MarkdownBinding`) |
| `MediaPlayer` | lab | Player root; Media element; Control bar; Timeline; Status layer | Planned (post-V1) |
| `RichTextView` | richtext | — | Planned (post-V1) |
| `SVGIcon` | lab | — | Planned |
| `Schedule` | lab | Header start slot; Header title; Loading spinner; Header end slot; View body; Event; Current time line | Planned |
| `Stat` | lab | — | Built — Stat |
| `Text` | core | Text; Heading; Truncation tooltip | Built — [Heading](../../specs/components/Heading.md) / intrinsic Text |
| `Thumbnail` | core | Image; Placeholder; Remove button; Upload overlay; Skeleton | Built — Thumbnail (`src`: asset or https URL, #1300) |
| `Timer` | core | Elapsed time | Built — Timer (owner-driven clock) |
| `Timestamp` | core | Formatted text; Hover card; Hover card row; Copy button | Built — Timestamp (one-row tooltip; no relative time) |
| `Token` | core | Icon; Label; End content; Remove button | Built — Chip |
| `WeightedSVGIcon` | lab | — | Planned |

`Image` is the intrinsic `<Image>` element, not a wrapper component
([`elements-other.md`](../../specs/jsx-intrinsics-v1/elements-other.md) section 1); `Thumbnail`
frames it and `Avatar` owns its initials/photo look.
