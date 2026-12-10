// SPDX-License-Identifier: MIT

// `LineClamp`, a text block that ends after `lines` lines with an ellipsis (the experimental `lab`
// package of the catalogue, docs/specs/components/LineClamp.md). The engine's `line-clamp` property
// does the work (layout keeps N lines, paint ends the last with an ellipsis; stylesheet-property-
// status-v1.md), so the component is one Text and a class. `lines` is 1 to 6; any other value draws
// the unclamped text. Parts: `tlc`, `tlc-<lines>`, from `line-clamp.css`.
//
// Accessibility: the full text stays in the accessibility tree (the clamp is visual only), so a
// screen reader reads all of it.

export type LineClampProps = { text: string; lines?: int };

export function LineClamp({ text, lines = 3 }: LineClampProps) {
  return <Text className={`tlc tlc-${lines}`}>{text}</Text>;
}
