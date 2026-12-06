// SPDX-License-Identifier: MIT

// `Kbd`, the tier-1 keyboard-key primitive (ADR-064 item 3, docs/specs/components/Kbd.md): the small
// key cap that names a shortcut in help text ("Press <Kbd>Ctrl</Kbd> then <Kbd>S</Kbd>"). It is
// presentational: `label` is the key or chord text, and the cap is drawn by `kbd.css` in the mono
// font on a sunken surface.
//
// Accessibility: a Kbd is inline text, not a control; it has no role and is not focusable. The
// caller's sentence reads the key in document order, so a shortcut is never conveyed by the cap
// alone.

export type KbdProps = { label: string };

export function Kbd({ label }: KbdProps) {
  return <View className="tkbd"><Text className="tkbd-key">{label}</Text></View>;
}
