// SPDX-License-Identifier: MIT

// `Citation`, a source reference chip of the Instrument library (docs/specs/components/Citation.md): an
// optional number badge ("1"), the source `label` ("RFC 9110") and a trailing arrow glyph. It does what
// the caller says in `onFollow` (open the source, scroll to the footnote): navigation is the caller's,
// as for `Link`. Parts: `tcit`, `tcit-number`, `tcit-label` and `tcit-icon`, from `citation.css`.
//
// Accessibility: a focusable `link` named "<label>" or "<number>, <label>"; click and Enter follow it
// (the runtime's keyboard click for `link`). The number badge and the arrow are decorative
// (`aria-hidden`); the name carries the number so a reader hears which footnote it is. A disabled
// Citation never calls `onFollow`.

export type CitationProps = {
  label: string;
  onFollow: () => void;
  number?: int;
  disabled?: boolean;
};

export function Citation({ label, onFollow, number = 0, disabled = false }: CitationProps) {
  return (
    <View
      role="link"
      tabIndex={0}
      aria-label={number > 0 ? `${number}, ${label}` : label}
      aria-disabled={disabled}
      className={`tcit ${disabled ? "tcit-disabled" : "tcit-enabled"}`}
      onClick={() => !disabled && onFollow()}
    >
      <View
        aria-hidden={true}
        className="tcit-number"
        style={{ display: number > 0 ? "flex" : "none" }}
      >
        <Text className="tcit-number-text">{number}</Text>
      </View>
      <Text className="tcit-label">{label}</Text>
      <Text aria-hidden={true} className="tcit-icon">↗</Text>
    </View>
  );
}
