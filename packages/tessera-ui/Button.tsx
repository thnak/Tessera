// SPDX-License-Identifier: MIT

// `Button`, the styled action control of the Instrument library (issue #239, ADR-047). It is the
// `Press` behavior (focusable `button`, `pressed` class, Enter/Space/pointer) with the library look
// from `button.css`: variants `primary`, `secondary`, `ghost` and `danger`, sizes `md` and `sm`,
// and a disabled state. The look uses theme tokens only, so every theme and density restyles it.
//
// A disabled Button never calls `onPress` and never shows as pressed; it keeps its accessible name
// and reports `aria-disabled`. The pressed look is the engine's `usePressFeedback` behavior
// (issue #1189, ADR-064 item 7): it reports `pressed` for a pointer or Enter/Space press and clears
// it on release or when the pointer leaves, so the Button holds no press state of its own. The
// behavior is attached by the owner (`bind_behaviors`, `TestApp::mount`), forwarded through every
// parent component. A pointer press also styles the Button through `:active` in the stylesheet.

import { Children, useRef, usePressFeedback } from "tessera";

export type ButtonProps = {
  label: string;
  onPress: () => void;
  variant?: string;
  size?: string;
  disabled?: boolean;
  children: Children;
};

export function Button({
  label,
  onPress,
  variant = "primary",
  size = "md",
  disabled = false,
  children,
}: ButtonProps) {
  const surface = useRef<View>(null);
  const press = usePressFeedback(surface, { disabled: disabled });
  return (
    <View
      ref={surface}
      role="button"
      tabIndex={0}
      aria-label={label}
      aria-disabled={disabled}
      className={`tbtn tbtn-${variant} tbtn-${size} ${disabled ? "tbtn-disabled" : press.pressed ? "tbtn-pressed" : "tbtn-idle"}`}
      onClick={() => !disabled && onPress()}
    >
      {children}
    </View>
  );
}
