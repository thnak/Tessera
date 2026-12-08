// SPDX-License-Identifier: MIT

// `MenuSeparator`, the rule between groups of a `Menu` (Menu.tsx). Purely visual: `separator` is not
// a role token in V1 ([common-and-events.md] section 1.1), so it is `presentation` and hidden from the
// accessibility tree, and it takes no focus, so the arrows skip it. Part: `tmenu-sep`, from `menu.css`.

export function MenuSeparator() {
  return <View role="presentation" aria-hidden={true} className="tmenu-sep" />;
}
