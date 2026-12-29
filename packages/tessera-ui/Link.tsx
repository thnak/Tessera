// SPDX-License-Identifier: MIT

// `Link`, the inline text action of the Instrument library (issue #240, stage 1, ADR-047), and
// `LinkProvider` (docs/specs/components/LinkProvider.md). A Link looks like a hyperlink (accent
// text, underlined; `link.css`, parts `tlnk` and `tlnk-label`); navigation is the caller's (a
// router call, a deep link), the component only fires it. A Link with its own `onFollow` calls it.
// Otherwise a Link with an `href` calls the `onNavigate` of the nearest `LinkProvider`, and does
// nothing outside one. The two share a static context, which must be declared in the module that
// consumes it, so the provider lives in this file. Limit: a Link made by a `.map` does not receive the
// provider's handler (spec section 9); give it an `onFollow`.
//
// Accessibility: a focusable `link` named by `label` that reports `aria-disabled`. A click and
// Enter follow it; Space does not, as in a browser (the runtime's keyboard click synthesis for the
// `link` role). A disabled Link never calls `onFollow`.

import { Children, ClickEvent, createContext, useContext } from "tessera";

export const LinkNavigation = createContext < (href: string) => void > (null);

export type LinkProps = {
  label: string;
  href?: string;
  onFollow?: () => void;
  disabled?: boolean;
  children: Children;
};

export function Link({ label, href = "", onFollow, disabled = false, children }: LinkProps) {
  const navigate = useContext(LinkNavigation);
  return (
    <View
      role="link"
      tabIndex={0}
      aria-label={label}
      aria-disabled={disabled}
      className={`tlnk ${disabled ? "tlnk-disabled" : "tlnk-enabled"}`}
      onClick={(e: ClickEvent) => {
        disabled && e.stopPropagation();
        if (!disabled) {
          if (onFollow) {
            onFollow();
          } else {
            if (href !== "") {
              navigate(href);
            }
          }
        }
      }}
    >
      <View className="tlnk-label">{children}</View>
    </View>
  );
}

export type LinkProviderProps = { onNavigate: (href: string) => void; children: Children };

export function LinkProvider({ onNavigate, children }: LinkProviderProps) {
  const navigate = (href: string) => onNavigate(href);
  return <LinkNavigation.Provider value={navigate}>{children}</LinkNavigation.Provider>;
}
