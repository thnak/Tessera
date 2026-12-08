// SPDX-License-Identifier: MIT

// `Descriptions`, a read-only list of term/detail pairs of the Instrument library (ADR-064 Data
// display), the closest honest form of an HTML `dl`. The engine has no `term`/`definition` roles, so
// the container is a `list` named by `label` and each `DescriptionItem` a `listitem`; the term text
// then the detail are read in order inside it. `layout` is `inline` (term left of detail, default) or
// `stacked` (term above detail); `bordered` draws a frame and row dividers. A slot child cannot read
// its parent (no context), so layout is a class on the container that `descriptions.css` applies to
// items by descendant selector. Parts: `tdesc`, `tdesc-inline`, `tdesc-stacked`, `tdesc-bordered`,
// from `descriptions.css`. Rows are `DescriptionItem` children.
//
// Accessibility: `list` named by `label`; not focusable (read-only data, not a control).

import { Children } from "tessera";

export type DescriptionsProps = {
  label: string;
  layout?: string;
  bordered?: boolean;
  children: Children;
};

export function Descriptions({
  label,
  layout = "inline",
  bordered = false,
  children,
}: DescriptionsProps) {
  return (
    <View
      role="list"
      aria-label={label}
      className={`tdesc tdesc-${layout} ${bordered ? "tdesc-bordered" : "tdesc-plain"}`}
    >
      {children}
    </View>
  );
}
