// SPDX-License-Identifier: MIT

// `Spinner`, the indeterminate activity ring of the Instrument library (issue #240, stage 1,
// ADR-047). `label` names what is loading; `size` is `sm` (16 px) or `md` (default, 24 px). The ring turns (`tspn-spin` in
// `spinner.css`, #1068) and stops under `prefers-reduced-motion`.
// Parts: `tspn`, `tspn-<size>` and `tspn-dot` (the mark that makes the turn visible) from `spinner.css`.
//
// Accessibility: a `progressbar` named by `label` with no `aria-valuenow`, which is how an
// indeterminate progress is exposed. It is not focusable.

export type SpinnerProps = { label: string; size?: string };

export function Spinner({ label, size = "md" }: SpinnerProps) {
  return (
    <View role="progressbar" aria-label={label} className={`tspn tspn-${size}`}>
      <View className="tspn-dot"></View>
    </View>
  );
}
