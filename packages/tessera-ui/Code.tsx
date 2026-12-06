// SPDX-License-Identifier: MIT

// `Code`, the tier-1 inline code primitive (ADR-064 item 3, docs/specs/components/Code.md): a short
// span of code inside prose ("call <Code>build()</Code> first"). It is presentational: `label` is
// the code text, drawn in the mono font on a sunken surface by `code.css`. It is the inline sibling
// of a code block, which v1 does not ship (no syntax highlighter).
//
// Accessibility: a Code span is text, not a control; it has no role and is not focusable. A screen
// reader reads its characters in document order; the mono face is a visual signal only.

export type CodeProps = { label: string };

export function Code({ label }: CodeProps) {
  return <View className="tcode"><Text className="tcode-text">{label}</Text></View>;
}
