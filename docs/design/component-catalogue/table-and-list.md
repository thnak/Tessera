# Table & List

Collections of records or items, from a static list to a sortable table.

Part of the [component catalogue](README.md). Columns: the Astryx public name, the
package it ships in (`core`, `charts`, `richtext`, `vega`, or the experimental `lab`),
its named anatomy parts, and the Tessera component that fills the role today.

| Component | Package | Anatomy (named parts) | Tessera |
|---|---|---|---|
| `Item` | core | Marker; Start content; Label; Description; End content | Built — Item |
| `List` | core | Header; List items; Item description; Reorder handle; Reorder hint | Built — List |
| `MetadataList` | core | Title; Label; Metadata; Disclosure | Built — MetadataList |
| `OverflowList` | core | List; Items; Overflow indicator | Partial — OverflowList (clips, no item drop) |
| `Table` | core | Table; Scroll region; Header section; Column header cell; Sort control; Sort indicator glyph; Sort priority; Selection control; Body section; Row; Cell; Default empty state; Expansion control; Expansion glyph; Expanded detail panel; Footer section | Built — Table |
| `TreeList` | core | Tree list; Header; Item; Chevron; Chevron glyph; Item label; Item description; Start content; End content; Guide | Built — Tree |
