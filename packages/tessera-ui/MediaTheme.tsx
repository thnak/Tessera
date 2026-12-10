// SPDX-License-Identifier: MIT

// `MediaTheme`, a theme scope for media chrome (ADR-064 Utility family, docs/specs/components/
// MediaTheme.md): the scrims, captions and controls drawn over an image or a video keep one contrast
// whatever the page theme is, so they read over any frame. It is a nested theme region
// (docs/design/theme-scoping.md): a class on one box that redefines the `--media-*` variables its
// descendants inherit. `scheme` is `auto` (default; the page's own values), `light` or `dark`.
// Parts: `tmt`, `tmt-<scheme>`, from `media-theme.css`.
//
// Accessibility: no role and no tab stop. The scope changes colours only; the caller keeps contrast
// at or above 4.5:1 for captions (1.4.3).

import { Children } from "tessera";

export type MediaThemeProps = { scheme?: string; children: Children };

export function MediaTheme({ scheme = "auto", children }: MediaThemeProps) {
  return <View className={`tmt tmt-${scheme}`}>{children}</View>;
}
