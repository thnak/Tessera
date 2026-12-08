// SPDX-License-Identifier: MIT

// `ValidationSummary`, the form-level error list of the Instrument library (ADR-064 tier 4,
// docs/specs/components/ValidationSummary.md, docs/specs/forms-and-validation-v1.md section 3: "announces
// an error summary"). `errors` are the messages, `label` the heading ("2 problems"). Parts: `tvs`,
// `tvs-title`, `tvs-list`, `tvs-item` and `tvs-message`, from `validationsummary.css`.
//
// Accessibility: an `alert` named by `label` (a live region: it is announced when it appears), `polite`
// downgrades the politeness to `aria-live="polite"`. The messages are a `list` of `listitem`s whose
// content is a focusable `link` named by the message; a click and Enter call `onSelect(index)` (0-based,
// the position in `errors`) and the caller moves focus to that field with its ref (`r.focus()`): a
// component cannot focus a node by id (no dynamic paths). An empty `errors` renders nothing at all, so
// an alert never announces an empty box.

export type ValidationSummaryProps = {
  label: string;
  errors?: string[];
  polite?: boolean;
  onSelect?: (index: int) => void;
};

export function ValidationSummary({
  label,
  errors = [],
  polite = false,
  onSelect,
}: ValidationSummaryProps) {
  return (
    <View>
      {length(errors) > 0 && (
        <View
          role="alert"
          aria-live={polite ? "polite" : "assertive"}
          aria-label={label}
          className="tvs"
        >
          <Text className="tvs-title">{label}</Text>
          <View role="list" aria-label={label} className="tvs-list">
            {errors.map((message, i) => (
              <View key={i} role="listitem" className="tvs-item">
                <View
                  role="link"
                  tabIndex={0}
                  aria-label={message}
                  className="tvs-link"
                  onClick={() => onSelect(i)}
                >
                  <Text className="tvs-message">{message}</Text>
                </View>
              </View>
            ))}
          </View>
        </View>
      )}
    </View>
  );
}
