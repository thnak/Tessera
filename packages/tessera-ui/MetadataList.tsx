// SPDX-License-Identifier: MIT

// `MetadataList`, a titled list of label/value pairs that can collapse (ADR-064 Table and List, the
// catalogue's `MetadataList`, docs/specs/components/MetadataList.md). It is the compact sibling of
// `Descriptions`: rows are `MetadataItem` children. With `collapsible` the title becomes a button with
// a disclosure glyph that hides the rows; `defaultOpen` sets the first state. A closed body is
// `display: none`, so it leaves layout, events and the accessibility tree. Parts: `tml`,
// `tml-header`, `tml-title`, `tml-disclosure` and `tml-body`, from `metadata-list.css`.
//
// Accessibility: a `group` named by `title`; the rows are a `list`. When collapsible, a focusable
// `button` named by `title` reports `aria-expanded`; Enter, Space and a click toggle it.

import { Children, useState } from "tessera";

export type MetadataListProps = {
  title: string;
  collapsible?: boolean;
  defaultOpen?: boolean;
  children: Children;
};

export function MetadataList({
  title,
  collapsible = false,
  defaultOpen = true,
  children,
}: MetadataListProps) {
  const [own, setOwn] = useState<boolean>(defaultOpen);
  const open = collapsible ? own : true;
  return (
    <View role="group" aria-label={title} className={`tml ${open ? "tml-open" : "tml-closed"}`}>
      <View className="tml-header">
        {collapsible && (
          <View
            role="button"
            tabIndex={0}
            aria-label={title}
            aria-expanded={open ? "true" : "false"}
            className="tml-trigger tml-trigger-active"
            onClick={() => setOwn(!own)}
          >
            <Text className="tml-title">{title}</Text>
            <Text className="tml-disclosure">{open ? "−" : "+"}</Text>
          </View>
        )}
        {!collapsible && (
          <View role="presentation" className="tml-trigger tml-trigger-static">
            <Text className="tml-title">{title}</Text>
            <Text className="tml-disclosure" style={{ display: "none" }}>{"+"}</Text>
          </View>
        )}
      </View>
      <View
        role="list"
        aria-label={title}
        className="tml-body"
        style={{ display: open ? "flex" : "none" }}
      >
        {children}
      </View>
    </View>
  );
}
