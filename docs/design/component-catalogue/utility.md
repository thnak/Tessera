# Utility

Cross-cutting providers, theme scopes, layers and helpers that other components depend on.

Part of the [component catalogue](README.md). Columns: the Astryx public name, the
package it ships in (`core`, `charts`, `richtext`, `vega`, or the experimental `lab`),
its named anatomy parts, and the Tessera component that fills the role today.

| Component | Package | Anatomy (named parts) | Tessera |
|---|---|---|---|
| `InternationalizationProvider` | core | Provider boundary | Partial — InternationalizationProvider (runtime locale scope landed #1613; TSX provider pending) |
| `Layer` | core | — | Built — Layer host |
| `LinkProvider` | core | — | Spec — LinkProvider (blocked: callback prop value and Link reading the context; compiler handler contexts landed #1612) |
| `MediaTheme` | core | — | Built — MediaTheme |
| `SyntaxTheme` | core | — | Built — SyntaxTheme |
| `Theme` | core | — | Built — Theme scope |
| `VisuallyHidden` | core | — | Built — VisuallyHidden |
