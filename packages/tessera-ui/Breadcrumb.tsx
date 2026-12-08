// SPDX-License-Identifier: MIT

// `Breadcrumb`, the location trail of the Instrument library (ADR-064 item 3, family Navigation,
// docs/specs/components/Breadcrumb.md): a labelled landmark around an ordered list of
// `BreadcrumbItem`s (BreadcrumbItem.tsx) in the Children slot. Parts: `tbc` and `tbc-list`, from
// `breadcrumb.css`, theme tokens only. It owns no state; the caller renders one item per ancestor
// and marks the last one `current`.
//
// Accessibility: a `group` named by `label` (the schema has no `navigation` role token yet, so the
// landmark is the nearest named container) around a `list` whose items are `listitem`s, so a
// screen reader announces the position and the count. The separators are `aria-hidden`.

import { Children } from "tessera";

export type BreadcrumbProps = { label: string; children: Children };

export function Breadcrumb({ label, children }: BreadcrumbProps) {
  return (
    <View role="group" aria-label={label} className="tbc">
      <View role="list" className="tbc-list">
        {children}
      </View>
    </View>
  );
}
