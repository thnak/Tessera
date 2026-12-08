// SPDX-License-Identifier: MIT

// `PaginationPage`, one numbered button of `Pagination` (ADR-064 item 3). `n` is the page number
// (also the visible text), `current` marks it as the open page and `onSelect` fires on click, Enter
// and Space. Parts: `tpg-btn`, `tpg-on`, `tpg-off`, from `pagination.css`.
//
// Accessibility: a focusable `button` named "<pageLabel> <n>" with `aria-current="page"` when
// current ("false" otherwise) and `aria-disabled`. A disabled button and the current page never
// call `onSelect`.

export type PaginationPageProps = {
  n: int;
  current?: boolean;
  disabled?: boolean;
  pageLabel?: string;
  onSelect: () => void;
};

export function PaginationPage({
  n,
  current = false,
  disabled = false,
  pageLabel = "Page",
  onSelect,
}: PaginationPageProps) {
  return (
    <View
      role="button"
      tabIndex={0}
      aria-label={`${pageLabel} ${n}`}
      aria-current={current ? "page" : "false"}
      aria-disabled={disabled}
      className={`tpg-btn ${current ? "tpg-on" : "tpg-off"} ${disabled ? "tpg-disabled" : "tpg-enabled"}`}
      onClick={() => !disabled && !current && onSelect()}
    >
      <Text>{n}</Text>
    </View>
  );
}
