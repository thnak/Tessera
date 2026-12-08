// SPDX-License-Identifier: MIT

// `BreadcrumbItem`, one step of a `Breadcrumb` (ADR-064 item 3). `label` is both the visible text and
// the accessible name, so there is no Children slot (a slot cannot be forwarded and two copies of
// `{children}` are not allowed). A step is a link that calls `onFollow`; the `current` step is plain
// text marked `aria-current="page"`, is not focusable and draws no separator. `separator` is the
// glyph after a link ("/" by default). Parts: `tbc-item`, `tbc-link`, `tbc-current` and `tbc-sep`,
// from `breadcrumb.css`.
//
// Accessibility: a `listitem` holding either a focusable `link` named by `label` (a click and Enter
// follow it, as for `Link`) or a `generic` node with `aria-current="page"`. The separator is
// `aria-hidden`, so a screen reader never reads it.

export type BreadcrumbItemProps = {
  label: string;
  current?: boolean;
  onFollow?: () => void;
  separator?: string;
};

export function BreadcrumbItem({
  label,
  current = false,
  onFollow,
  separator = "/",
}: BreadcrumbItemProps) {
  return (
    <View role="listitem" className={`tbc-item ${current ? "tbc-item-current" : "tbc-item-link"}`}>
      {!current && (
        <View
          role="link"
          tabIndex={0}
          aria-label={label}
          className="tbc-link"
          onClick={() => onFollow()}
        >
          <Text>{label}</Text>
        </View>
      )}
      {current && (
        <View aria-current="page" className="tbc-current">
          <Text>{label}</Text>
        </View>
      )}
      {!current && (
        <Text aria-hidden={true} className="tbc-sep">
          {separator}
        </Text>
      )}
    </View>
  );
}
