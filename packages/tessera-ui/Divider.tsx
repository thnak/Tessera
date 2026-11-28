// SPDX-License-Identifier: MIT

// `Divider`, a one-pixel rule (issue #1063). A `separator`; `vertical` draws it as a column rule
// inside a row Stack instead of a row rule. The look is `layout.css`.

export type DividerProps = { vertical?: boolean };

export function Divider({ vertical = false }: DividerProps) {
  return (
    <View
      role="separator"
      className={vertical ? "tdiv tdiv-vertical" : "tdiv tdiv-horizontal"}
    ></View>
  );
}
