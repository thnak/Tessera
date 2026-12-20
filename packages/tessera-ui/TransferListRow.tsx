// SPDX-License-Identifier: MIT

// `TransferListRow`, one row of either column of a `TransferList` (TransferList.tsx,
// docs/specs/components/TransferList.md). Presentational: `onMove` is called once for an activation
// (click, Enter or Space, which the engine turns into a click for an `option`) and `hidden` (the
// other column's rows and the search filter, ADR-100) adds `xfl-row-hidden`, which is
// `display: none` so the row leaves layout, focus and the accessibility tree. `actionLabel` is the
// visible hint of what the activation does (`+` in the available column, `-` in the selected one) and
// `direction` ("add" or "remove") names it for assistive technology: the row's name is
// "<label>, <direction>". `actionIcon`, `moveUpIcon` and `moveDownIcon` are optional icon names
// (from the caller's data): when non-empty the corresponding control draws `Icon` instead of the
// text glyph. `reorderable` adds Move up and Move down buttons ("Move up <label>" and "Move down
// <label>"); they stop their click (`e.stopPropagation()`, ADR-100) so a reorder never also removes
// the row, and the first row's up and the last row's down are disabled. Parts: `xfl-row`,
// `xfl-row-label`, `xfl-row-action`, `xfl-row-reorder`, `xfl-row-move` from `transferlist.css`.

import { ClickEvent } from "tessera";
import { Icon } from "./Icon";

export type TransferListRowProps = {
  label: string;
  direction: string;
  actionLabel: string;
  actionIcon?: string;
  moveUpIcon?: string;
  moveDownIcon?: string;
  hidden?: boolean;
  disabled?: boolean;
  reorderable?: boolean;
  first?: boolean;
  last?: boolean;
  onMove?: () => void;
  onMoveUp?: () => void;
  onMoveDown?: () => void;
};

export function TransferListRow({
  label,
  direction,
  actionLabel,
  actionIcon = "",
  moveUpIcon = "",
  moveDownIcon = "",
  hidden = false,
  disabled = false,
  reorderable = false,
  first = false,
  last = false,
  onMove,
  onMoveUp,
  onMoveDown,
}: TransferListRowProps) {
  return (
    <View
      role="option"
      tabIndex={0}
      aria-label={label + ", " + direction}
      aria-selected={false}
      aria-disabled={disabled}
      className={`xfl-row ${hidden ? "xfl-row-hidden" : "xfl-row-shown"} ${disabled ? "xfl-row-disabled" : "xfl-row-enabled"}`}
      onClick={() => !disabled && onMove && onMove()}
    >
      <Text className="xfl-row-label">{label}</Text>
      {reorderable && (
        <View className="xfl-row-reorder">
          <View
            role="button"
            tabIndex={0}
            aria-label={"Move up " + label}
            aria-disabled={disabled || first}
            className={`xfl-row-move ${disabled || first ? "xfl-row-move-off" : "xfl-row-move-on"}`}
            onClick={(e: ClickEvent) => {
              e.stopPropagation();
              !disabled && !first && onMoveUp && onMoveUp();
            }}
          >
            {moveUpIcon === "" && <Text aria-hidden={true}>↑</Text>}
            {moveUpIcon !== "" && <Icon name={moveUpIcon} size="sm" />}
          </View>
          <View
            role="button"
            tabIndex={0}
            aria-label={"Move down " + label}
            aria-disabled={disabled || last}
            className={`xfl-row-move ${disabled || last ? "xfl-row-move-off" : "xfl-row-move-on"}`}
            onClick={(e: ClickEvent) => {
              e.stopPropagation();
              !disabled && !last && onMoveDown && onMoveDown();
            }}
          >
            {moveDownIcon === "" && <Text aria-hidden={true}>↓</Text>}
            {moveDownIcon !== "" && <Icon name={moveDownIcon} size="sm" />}
          </View>
        </View>
      )}
      {actionIcon === "" && (
        <Text aria-hidden={true} className="xfl-row-action">{actionLabel}</Text>
      )}
      {actionIcon !== "" && (
        <View className="xfl-row-action"><Icon name={actionIcon} size="sm" /></View>
      )}
    </View>
  );
}
