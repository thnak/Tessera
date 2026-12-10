// SPDX-License-Identifier: MIT

// `SyntaxTheme`, a theme scope for code colours (ADR-064 Utility family, docs/specs/components/
// SyntaxTheme.md): it defines the `--syntax-*` variables (keyword, string, number, comment, function,
// type, punctuation) that a highlighted code block reads, so one block can be dark inside a light
// page. It is a nested theme region (docs/design/theme-scoping.md). `scheme` is `auto` (default;
// follows the page tokens), `light` or `dark`. Parts: `tsyn`, `tsyn-<scheme>`, from `syntax-theme.css`.
//
// Accessibility: no role and no tab stop. Colour is never the only signal for a token's meaning
// (1.4.1); every pairing below keeps 4.5:1 against its scheme's code surface (1.4.3).

import { Children } from "tessera";

export type SyntaxThemeProps = { scheme?: string; children: Children };

export function SyntaxTheme({ scheme = "auto", children }: SyntaxThemeProps) {
  return <View className={`tsyn tsyn-${scheme}`}>{children}</View>;
}
