// SPDX-License-Identifier: MIT

// `StatusDot`, the tier-1 feedback primitive (ADR-064 item 3; docs/specs/components/StatusDot.md):
// a small coloured dot that marks a state, with no text of its own. It is presentational: `tone` is
// `neutral` (default), `accent`, `success`, `warning` or `danger`, and `pulse` adds a slow opacity
// animation that `prefers-reduced-motion` turns off. Parts: `stdot` and `stdot-<tone>` from
// `status-dot.css`, theme tokens only.
//
// Accessibility: the dot is always decorative (`aria-hidden`), so a screen reader reads the
// caller's text, which is what actually states the state. A tone is never the only signal for the
// same reason. A dot that is itself a named `status` region needs a conditional `role`, which the
// JSX subset does not accept (`role` is a literal); section 9 of the spec records that gap, and a
// caller who needs an inline announcement wraps the dot in its own `role="status"` element.

export type StatusDotProps = {
  // neutral, accent, success, warning or danger.
  tone?: string;
  // A slow opacity pulse for an in-progress state; reduced motion keeps it static.
  pulse?: boolean;
};

export function StatusDot({ tone = "neutral", pulse = false }: StatusDotProps) {
  return (
    <View
      role="presentation"
      aria-hidden={true}
      className={`stdot stdot-${tone} ${pulse ? "stdot-pulse" : ""}`}
    />
  );
}
