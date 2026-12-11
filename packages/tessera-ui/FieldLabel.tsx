// SPDX-License-Identifier: MIT

// `FieldLabel`, the programmatic label line of a field (ADR-064 tier 4, issue #1386). `Field`,
// `TextField` and `TextAreaField` compose it, so the label is one part across every field
// component: a theme styles `::part(field-label)` once.
//
// It is a multi-root component (ADR-132): it returns a fragment, so an instance has no node of its
// own and its `Text` lands directly in the caller's parent, where a field always had it. Composing
// it therefore leaves the field's scene tree exactly as it was. `className` adds the caller's own
// class (`ttf-label` for the text fields); `Field` passes none.
//
// Accessibility: the text is the visible label. The control it names carries the accessible name
// itself (`aria-label` on the text input), so this node adds no role.

export type FieldLabelProps = {
  label?: string;
  className?: string;
};

export function FieldLabel({ label = "", className = "" }: FieldLabelProps) {
  return (
    <>
      <Text part="field-label" className={className}>{label}</Text>
    </>
  );
}
