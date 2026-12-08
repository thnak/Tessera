// SPDX-License-Identifier: MIT

// `AccordionItem`, one collapsible item of an `Accordion` (Accordion.tsx), the styled sibling of
// `Details` (Details.tsx) with a heading, a chevron, a disabled state and a controlled form. Parts:
// `tacc-item`, `tacc-header`, `tacc-trigger`, `tacc-title`, `tacc-chevron` and `tacc-panel`, from
// `accordion.css`.
//
// State: uncontrolled by default, it starts at `defaultOpen` and flips itself. With `controlled` the
// caller owns it: the item shows `open` and only reports the request through `onToggle` (which also
// fires when uncontrolled). A closed panel is `display: none`, so it leaves layout, events and the
// accessibility tree. A disabled item never flips and never calls `onToggle`.
//
// Accessibility: a `heading` (`level`, 3 by default) holds a focusable `button` named by `title` that
// reports `aria-expanded` and `aria-disabled`; Enter, Space and a click toggle it (the runtime's
// keyboard click for a `button`). The panel is a `region` named by `title`.

import { Children, useState } from "tessera";

export type AccordionItemProps = {
  title: string;
  defaultOpen?: boolean;
  open?: boolean;
  controlled?: boolean;
  disabled?: boolean;
  level?: int;
  onToggle?: () => void;
  children: Children;
};

export function AccordionItem({
  title,
  defaultOpen = false,
  open = false,
  controlled = false,
  disabled = false,
  level = 3,
  onToggle,
  children,
}: AccordionItemProps) {
  const [own, setOwn] = useState<boolean>(defaultOpen);
  const current = controlled ? open : own;
  return (
    <View
      className={`tacc-item ${current ? "tacc-item-open" : "tacc-item-closed"} ${disabled ? "tacc-item-disabled" : "tacc-item-enabled"}`}
    >
      <View role="heading" aria-level={level} className="tacc-header">
        <View
          role="button"
          tabIndex={0}
          aria-label={title}
          aria-expanded={current ? "true" : "false"}
          aria-disabled={disabled}
          className="tacc-trigger"
          onClick={() => {
            !disabled && onToggle && onToggle();
            setOwn(disabled ? own : !own);
          }}
        >
          <Text className="tacc-title">{title}</Text>
          <Text className="tacc-chevron">{current ? "−" : "+"}</Text>
        </View>
      </View>
      <View
        role="region"
        aria-label={title}
        className="tacc-panel"
        style={{ display: current ? "flex" : "none" }}
      >
        {children}
      </View>
    </View>
  );
}
