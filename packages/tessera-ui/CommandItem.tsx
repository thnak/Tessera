// SPDX-License-Identifier: MIT

// `CommandItem`, one row of a `CommandPalette` (CommandPalette.tsx,
// docs/specs/components/CommandPalette.md). Presentational: `disabled` and `hidden` are the owner's
// values and an activation (click, Enter or Space; the engine turns Enter and Space on a focused
// `option` into a click) calls `onSelect` once; a disabled row never calls it. `shortcut` is the
// optional key hint drawn at the end of the row (empty draws none); it is text for the eye and the
// accessible description, never a registered hotkey. `hidden` (the owner's filter, as in
// SelectOption) adds `tcmd-item-hidden`, which is `display: none`.
// Parts: `tcmd-item`, `tcmd-item-label` and `tcmd-item-shortcut`, from `commandpalette.css`.

export type CommandItemProps = {
  label: string;
  shortcut?: string;
  disabled?: boolean;
  hidden?: boolean;
  onSelect?: () => void;
};

export function CommandItem({
  label,
  shortcut = "",
  disabled = false,
  hidden = false,
  onSelect,
}: CommandItemProps) {
  return (
    <View
      role="option"
      tabIndex={0}
      aria-label={label}
      aria-disabled={disabled}
      className={`tcmd-item ${disabled ? "tcmd-item-disabled" : "tcmd-item-enabled"} ${hidden ? "tcmd-item-hidden" : "tcmd-item-shown"}`}
      onClick={() => !disabled && onSelect && onSelect()}
    >
      <Text className="tcmd-item-label">{label}</Text>
      {shortcut !== "" && <Text className="tcmd-item-shortcut">{shortcut}</Text>}
    </View>
  );
}
