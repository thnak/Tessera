// SPDX-License-Identifier: MIT

// `FieldStatus`, the status lines under a field (ADR-064 tier 4, issue #1386): the help (or current
// value) line and the error line, two sibling `Text` parts that are both `field-status`, so a theme
// styles them together through `::part(field-status)` or apart through their classes.
//
// It is a multi-root component (ADR-133): it returns a fragment of the two lines, so they land
// directly in the caller's parent with no wrapper node, which is the tree `Field`, `TextField` and
// `TextAreaField` always had. `hideEmpty` drops a line whose text is empty: the text fields show a
// help or error line only when there is one, while `Field` always keeps both (a form's status
// slots stay in place as the values change). A hidden line is a conditional root: the instance
// attaches and detaches it in place among the caller's children.
//
// Accessibility: the error line is text, so the danger color is never the only signal.

export type FieldStatusProps = {
  help?: string;
  error?: string;
  helpClass?: string;
  errorClass?: string;
  hideEmpty?: boolean;
};

export function FieldStatus({
  help = "",
  error = "",
  helpClass = "",
  errorClass = "",
  hideEmpty = false,
}: FieldStatusProps) {
  return (
    <>
      {(!hideEmpty || help !== "") && <Text part="field-status" className={helpClass}>{help}</Text>}
      {(!hideEmpty || error !== "") && (
        <Text part="field-status" className={errorClass}>{error}</Text>
      )}
    </>
  );
}
