// SPDX-License-Identifier: MIT

// `PowerSearchToken`, one filter token of a `PowerSearch` (PowerSearch.tsx,
// docs/specs/components/PowerSearch.md): the committed text of a filter ("status:open") as a pill with
// two sibling controls, never nested, so each has its own name, focus ring and hit target. The main
// button ("Edit <label>") calls `onEdit`, which PowerSearch uses to load the token back into the
// input (the filter editor); the trailing button ("Remove <label>") calls `onRemove`. Enter and Space
// activate either, through the engine's keyboard click for a `button`.
// Parts: `tps-token`, `tps-token-main`, `tps-token-label`, `tps-token-remove`, from `powersearch.css`.

// One committed filter of a `PowerSearch` (`PowerSearch.tsx`): the display label, the typed field
// and operator (both empty for a raw token), and the value. `op` avoids the C++ keyword `operator`.
export type PowerSearchTokenRec = { label: string; field: string; op: string; value: string };

export type PowerSearchTokenProps = {
  label: string;
  disabled?: boolean;
  onEdit?: () => void;
  onRemove?: () => void;
};

export function PowerSearchToken({
  label,
  disabled = false,
  onEdit,
  onRemove,
}: PowerSearchTokenProps) {
  return (
    <View className={`tps-token ${disabled ? "tps-token-disabled" : "tps-token-enabled"}`}>
      <View
        role="button"
        tabIndex={0}
        aria-label={"Edit " + label}
        aria-disabled={disabled}
        className="tps-token-main"
        onClick={() => !disabled && onEdit && onEdit()}
      >
        <Text className="tps-token-label">{label}</Text>
      </View>
      <View
        role="button"
        tabIndex={0}
        aria-label={"Remove " + label}
        aria-disabled={disabled}
        className="tps-token-remove"
        onClick={() => !disabled && onRemove && onRemove()}
      >
        <Text aria-hidden={true}>x</Text>
      </View>
    </View>
  );
}
