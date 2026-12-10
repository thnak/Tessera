// SPDX-License-Identifier: MIT

// `OutlineItem`, one heading link of an `Outline` (Outline.tsx). `label` is the visible text and the
// accessible name; `level` (1 to 3) indents it under its parent heading; `active` marks the heading
// the user is reading, which draws the active indicator on the track and reports
// `aria-current="location"`. `onSelect` fires on click, Enter and Space (the caller scrolls to the
// heading). Parts: `tol-link`, `tol-level-<n>`, `tol-label` and `tol-indicator`, from `outline.css`.
//
// Accessibility: a focusable `link` named by `label` with `aria-current` ("location" when active,
// otherwise "false"). The indicator is `aria-hidden`: the state is also carried by color and weight
// of the label, so it is not color alone.

export type OutlineItemProps = {
  label: string;
  level?: int;
  active?: boolean;
  onSelect: () => void;
};

export function OutlineItem({ label, level = 1, active = false, onSelect }: OutlineItemProps) {
  const depth: int = clamp(level, 1, 3);
  return (
    <View
      role="link"
      tabIndex={0}
      aria-label={label}
      aria-current={active ? "location" : "false"}
      className={`tol-link tol-level-${depth} ${active ? "tol-on" : "tol-off"}`}
      onClick={() => onSelect()}
    >
      {active && <View aria-hidden={true} className="tol-indicator" />}
      <Text className="tol-label">{label}</Text>
    </View>
  );
}
