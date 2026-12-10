// SPDX-License-Identifier: MIT

// `TransferListRow`, one row of either column of a `TransferList` (TransferList.tsx,
// docs/specs/components/TransferList.md). Presentational: `onMove` is called once for an activation
// (click, Enter or Space, which the engine turns into a click for an `option`) and `hidden` (the
// other column's rows and the search filter, ADR-100) adds `ttl-row-hidden`, which is
// `display: none` so the row leaves layout, focus and the accessibility tree. `actionLabel` is the
// visible hint of what the activation does (`+` in the available column, `-` in the selected one) and
// `direction` ("add" or "remove") names it for assistive technology: the row's name is
// "<label>, <direction>". Parts: `ttl-row`, `ttl-row-label`, `ttl-row-action`, from `transferlist.css`.

export type TransferListRowProps = {
  label: string;
  direction: string;
  actionLabel: string;
  hidden?: boolean;
  disabled?: boolean;
  onMove?: () => void;
};

export function TransferListRow({
  label,
  direction,
  actionLabel,
  hidden = false,
  disabled = false,
  onMove,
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
      <Text aria-hidden={true} className="ttl-row-action">{actionLabel}</Text>
    </View>
  );
}
