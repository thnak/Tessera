// SPDX-License-Identifier: MIT

// `TransferListRow`, one row of either column of a `TransferList` (TransferList.tsx,
// docs/specs/components/TransferList.md). Presentational: `onMove` is called once for an activation
// (click, Enter or Space, which the engine turns into a click for an `option`) and `hidden` (the
// other column's rows and the search filter, ADR-100) adds `ttl-row-hidden`, which is
// `display: none` so the row leaves layout, focus and the accessibility tree. `actionLabel` is the
// visible hint of what the activation does (`+` in the available column, `-` in the selected one) and
// `direction` ("add" or "remove") names it for assistive technology: the row's name is
// "<label>, <direction>". `reorderable` adds Move up and Move down buttons ("Move up <label>" and
// "Move down <label>"); they stop their click (`e.stopPropagation()`, ADR-100) so a reorder never
// also removes the row, and the first row's up and the last row's down are disabled. Parts:
// `ttl-row`, `ttl-row-label`, `ttl-row-action`, `ttl-row-reorder`, `ttl-row-move` from
// `transferlist.css`.

import { ClickEvent } from "tessera";

export type TransferListRowProps = {
  label: string;
  direction: string;
  actionLabel: string;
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
      className={`ttl-row ${hidden ? "ttl-row-hidden" : "ttl-row-shown"} ${disabled ? "ttl-row-disabled" : "ttl-row-enabled"}`}
      onClick={() => !disabled && onMove && onMove()}
    >
      <Text className="ttl-row-label">{label}</Text>
      {reorderable && (
        <View className="ttl-row-reorder">
          <View
            role="button"
            tabIndex={0}
            aria-label={"Move up " + label}
            aria-disabled={disabled || first}
            className={`ttl-row-move ${disabled || first ? "ttl-row-move-off" : "ttl-row-move-on"}`}
            onClick={(e: ClickEvent) => {
              e.stopPropagation();
              !disabled && !first && onMoveUp && onMoveUp();
            }}
          >
            <Text aria-hidden={true}>↑</Text>
          </View>
          <View
            role="button"
            tabIndex={0}
            aria-label={"Move down " + label}
            aria-disabled={disabled || last}
            className={`ttl-row-move ${disabled || last ? "ttl-row-move-off" : "ttl-row-move-on"}`}
            onClick={(e: ClickEvent) => {
              e.stopPropagation();
              !disabled && !last && onMoveDown && onMoveDown();
            }}
          >
            <Text aria-hidden={true}>↓</Text>
          </View>
        </View>
      )}
      <Text aria-hidden={true} className="ttl-row-action">{actionLabel}</Text>
    </View>
  );
}
