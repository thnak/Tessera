# Overlay

Layered surfaces above the page: dialogs, popovers, menus, sheets and tooltips. One family
contract owns dismissal, focus return and the layer.

Part of the [component catalogue](README.md). Columns: the Astryx public name, the
package it ships in (`core`, `charts`, `richtext`, `vega`, or the experimental `lab`),
its named anatomy parts, and the Tessera component that fills the role today.

| Component | Package | Anatomy (named parts) | Tessera |
|---|---|---|---|
| `AlertDialog` | core | Title; Description; Cancel button; Action button; Backdrop; Dialog surface | Built — AlertDialog |
| `BottomSheet` | core | Sheet panel; Content area; Handle; Scrim | Planned |
| `BottomSheetSwitcher` | core | Sheet dialogs; Sheet panels; Scrim | Planned |
| `CommandPalette` | core | Dialog; Input; Search glyph; Query field; Loading spinner; List; Item; Group; Group heading; Empty; Footer; Keyboard shortcut | Planned |
| `Dialog` | core | Header; Body; Footer; Backdrop | Built — Dialog |
| `DialogHeroHeader` | lab | — | Planned |
| `Drawer` | core | Panel; Content area; Header; Scrim | Planned |
| `HoverCard` | core | Trigger; Card; Body; Actions | Planned |
| `Lightbox` | core | Viewer overlay; Media; Close button; Previous button; Next button; Caption; Counter | Planned |
| `Overlay` | core | Base content; Scrim; Overlay content | Spec — Overlay (ADR-081) |
| `Popover` | core | Trigger element; Popover surface; Touch sheet; Popover content; Fallback close control | Built — Popover |
| `Toast` | core | Body; End content; Dismiss button | Built — Toast |
| `Tooltip` | core | Tooltip surface; Tooltip text | Built — Tooltip |
