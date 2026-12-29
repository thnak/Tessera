// SPDX-License-Identifier: MIT

// `StatusBarItem`, one indicator of a `StatusBar` (StatusBar.tsx): short `text` with an optional
// `icon` and `tone` (`info`, `success`, `warning`, `danger`; the text carries the meaning, the tone
// only colours it). With `pressable` it is a button that calls `onPress` (a branch picker, a
// language mode). `label` replaces `text` as the accessible name when the text alone is not enough
// ("Ln 3" read as "Line 3").
//
// Accessibility: static items are a `group` named by the label; pressable ones a focusable
// `button` that reports `aria-disabled`; Enter and Space press it.

import { ClickEvent } from "tessera";
import { Icon } from "./Icon";

export type StatusBarItemProps = {
  text: string;
  label?: string;
  icon?: string;
  tone?: string;
  pressable?: boolean;
  disabled?: boolean;
  onPress?: () => void;
};

export function StatusBarItem({
  text,
  label = "",
  icon = "",
  tone = "",
  pressable = false,
  disabled = false,
  onPress,
}: StatusBarItemProps) {
  const look = `tstatusbar-item tstatusbar-tone-${tone} ${disabled ? "tstatusbar-disabled" : "tstatusbar-enabled"}`;
  const name = label !== "" ? label : text;
  return (
    <View className="tstatusbar-slot">
      {pressable && (
        <View
          role="button"
          tabIndex={0}
          aria-label={name}
          aria-disabled={disabled}
          className={`${look} tstatusbar-pressable`}
          onClick={(e: ClickEvent) => {
            disabled && e.stopPropagation();
            !disabled && onPress && onPress();
          }}
        >
          {icon !== "" && <Icon name={icon} size="sm" />}
          <Text className="tstatusbar-item-text">{text}</Text>
        </View>
      )}
      {!pressable && (
        <View role="group" aria-label={name} className={`${look} tstatusbar-static`}>
          {icon !== "" && <Icon name={icon} size="sm" />}
          <Text className="tstatusbar-item-text">{text}</Text>
        </View>
      )}
    </View>
  );
}
