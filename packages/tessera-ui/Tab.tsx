// SPDX-License-Identifier: MIT

// `Tab`, one tab of `Tabs` (issue #240, stage 1, ADR-047). It is controlled: the caller passes
// `selected` and writes the new index in `onSelect`. Parts: `ttab` and `ttab-label`, from `tabs.css`.
//
// Accessibility: a focusable `tab` named by `label` that reports `aria-selected` and
// `aria-disabled`. A click, Space and Enter select it; an arrow key that lands on it selects it
// (the runtime, as for a radio); the enclosing `Tabs` skips `aria-disabled` tabs while roving. A
// disabled Tab never calls `onSelect`.

import { Children } from "tessera";

export type TabProps = {
  label: string;
  selected?: boolean;
  onSelect: () => void;
  disabled?: boolean;
  children: Children;
};

export function Tab({ label, selected = false, onSelect, disabled = false, children }: TabProps) {
  return (
    <View
      role="tab"
      tabIndex={0}
      aria-label={label}
      aria-selected={selected}
      aria-disabled={disabled}
      className={`ttab ${selected ? "ttab-on" : "ttab-off"} ${disabled ? "ttab-disabled" : "ttab-enabled"}`}
      onClick={() => !disabled && onSelect()}
    >
      <View className="ttab-label">{children}</View>
    </View>
  );
}
