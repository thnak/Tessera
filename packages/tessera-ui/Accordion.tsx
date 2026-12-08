// SPDX-License-Identifier: MIT

// `Accordion`, the labelled group of collapsible items of the Instrument library (ADR-064
// tier 3, docs/specs/components/Accordion.md): `AccordionItem`s (AccordionItem.tsx) in the Children
// slot, drawn as one bordered stack with dividers between items. The group is a `group` named by
// `label` and adds no tab stop; each item is its own focusable `button`.
//
// Single or multiple open: a slot child cannot read its group (component-model-v1.md section 1: no
// context) and a component cannot forward its `{children}` into another component's slot, so the
// group cannot enforce exclusivity itself. Multiple open is the default and costs nothing: every item
// is uncontrolled with its own `defaultOpen`. Single open is the caller's: it keeps the open index in
// one `useState<int>` and passes each item `controlled`, `open={index === n}` and
// `onToggle={() => setIndex(index === n ? 0 : n)}` (the Accordion.md recipe). `variant` is `bordered`
// (default) or `flush` (no outer frame). Parts: `tacc`, `tacc-<variant>`, from `accordion.css`.

import { Children } from "tessera";

export type AccordionProps = { label: string; variant?: string; children: Children };

export function Accordion({ label, variant = "bordered", children }: AccordionProps) {
  return (
    <View role="group" aria-label={label} className={`tacc tacc-${variant}`}>
      {children}
    </View>
  );
}
