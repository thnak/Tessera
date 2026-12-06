// SPDX-License-Identifier: MIT

// `Label`, the tier-1 form label (ADR-064 item 3, docs/specs/components/Label.md): the visible text
// a control is named by, with an optional `required` marker. It wraps the `Text` intrinsic so a
// theme has one stable class to style, and so every form in the library spells its label the same
// way. Part names: `label` (the text) and `required` (the marker).
//
// Accessibility: the label is ordinary text; the control it names owns the label association
// (`aria-label` or a `Field`), so a Label adds no role. A required marker is `aria-hidden`: the
// control already reports `aria-required`, and reading "asterisk" adds nothing.

export type LabelProps = {
  label: string;
  // Draws a trailing marker after the text (a required field); the marker itself is decorative.
  required?: bool;
  // The marker's text, so a locale or theme can choose "•" or "required".
  requiredText?: string;
};

export function Label({ label, required = false, requiredText = "*" }: LabelProps) {
  return (
    <View className="tlbl">
      <Text className="tlbl-text">{label}</Text>
      {required && <Text className="tlbl-required" aria-hidden={true}>{requiredText}</Text>}
    </View>
  );
}
