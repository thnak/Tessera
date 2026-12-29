// SPDX-License-Identifier: MIT

// `Link`, the inline text action of the Instrument library (issue #240, stage 1, ADR-047). It
// looks like a hyperlink (accent text, underlined; `link.css`, parts `tlnk` and `tlnk-label`) and
// does what the caller says in `onFollow`: navigation is the caller's (a router call, a deep link),
// the component only fires it.
//
// Accessibility: a focusable `link` named by `label` that reports `aria-disabled`. A click and
// Enter follow it; Space does not, as in a browser (the runtime's keyboard click synthesis for the
// `link` role). A disabled Link never calls `onFollow`.

import { Children, ClickEvent } from "tessera";

export type LinkProps = {
  label: string;
  onFollow: () => void;
  disabled?: boolean;
  children: Children;
};

export function Link({ label, onFollow, disabled = false, children }: LinkProps) {
  return (
    <View
      role="link"
      tabIndex={0}
      aria-label={label}
      aria-disabled={disabled}
      className={`tlnk ${disabled ? "tlnk-disabled" : "tlnk-enabled"}`}
      onClick={(e: ClickEvent) => {
        disabled && e.stopPropagation();
        !disabled && onFollow();
      }}
    >
      <View className="tlnk-label">{children}</View>
    </View>
  );
}
