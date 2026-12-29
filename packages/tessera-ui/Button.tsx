// SPDX-License-Identifier: MIT

// `Button`, the styled action control of the Instrument library (issue #239, ADR-047). It is the
// `Press` behavior (focusable `button`, `pressed` class, Enter/Space/pointer) with the library look
// from `button.css`: variants `primary`, `secondary`, `ghost` and `destructive` (`danger` is the
// deprecated alias and normalizes to `destructive`), sizes `md`, `sm` and `lg`, a disabled state and
// a `loading` (pending) state. The look uses theme tokens only, so every theme and density restyles
// it. An unknown variant or size string is not an error: it passes through as a class name with no
// rule, so the Button falls back to the `tbtn` base look in that dimension (the spec's dev
// diagnostic does not exist yet, docs/specs/components/Button.md section 9).
//
// A disabled or loading Button never calls `onPress` and never shows as pressed, and its click stops
// there (a `MobileNav` drawer stays open); it keeps its accessible name and reports
// `aria-disabled`. While `loading`, the content stays in layout but
// transparent (`tbtn-content-hidden` in `button.css`), a `Spinner` draws centred over it, the outer
// size does not change, and the Button reports `aria-busy`. Loading wins over disabled for painting
// (the spinner shows even when both are set); both block activation (Button.md ORD1/FR6). The
// pressed look is the engine's `usePressFeedback` behavior (issue #1189, ADR-064 item 7): it reports
// `pressed` for a pointer or Enter/Space press and clears it on release or when the pointer leaves,
// so the Button holds no press state of its own. The behavior is attached by the owner
// (`bind_behaviors`, `TestApp::mount`), forwarded through every parent component. A pointer press
// also styles the Button through `:active` in the stylesheet.
//
// Loading announcements (Button.md AR4): `useAnnounce` queues its message when the behavior attaches
// or its options change, and drops a repeat of the last message. The previous-value state below
// makes the message non-empty only on an edge: the rising edge announces "`<label>` loading", the
// falling edge announces "`<label>` ready" (polite), and every other render announces nothing, so a
// Button that merely renders does not speak. An initially-loading Button announces nothing on
// mount: the first render is not an edge it witnessed.

import {
  Children,
  ClickEvent,
  useAnnounce,
  useEffect,
  useRef,
  usePressFeedback,
  useState,
} from "tessera";
import { Spinner } from "./Spinner";

export type ButtonProps = {
  label: string;
  onPress: () => void;
  variant?: string;
  size?: string;
  disabled?: boolean;
  loading?: boolean;
  children: Children;
};

export function Button({
  label,
  onPress,
  variant = "primary",
  size = "md",
  disabled = false,
  loading = false,
  children,
}: ButtonProps) {
  const surface = useRef<View>(null);
  const busy = disabled || loading;
  const press = usePressFeedback(surface, { disabled: busy });
  const [wasLoading, setWasLoading] = useState<boolean>(loading);
  useEffect(() => {
    setWasLoading(loading);
  }, [loading]);
  useAnnounce({
    message: loading &&
      !wasLoading ? `${label} loading` : !loading &&
      wasLoading ? `${label} ready` : "",
    channel: "polite",
  });
  const variantName = variant === "danger" ? "destructive" : variant;
  return (
    <View
      ref={surface}
      role="button"
      tabIndex={0}
      aria-label={label}
      aria-disabled={disabled}
      aria-busy={loading}
      className={`tbtn tbtn-${variantName} tbtn-${size} ${loading ? "tbtn-loading" : disabled ? "tbtn-disabled" : press.pressed ? "tbtn-pressed" : "tbtn-idle"}`}
      onClick={(e: ClickEvent) => {
        busy && e.stopPropagation();
        !busy && onPress();
      }}
    >
      <View className={`tbtn-content${loading ? " tbtn-content-hidden" : ""}`}>{children}</View>
      {loading && <View className="tbtn-spinner"><Spinner label="Loading" size="sm" /></View>}
    </View>
  );
}
