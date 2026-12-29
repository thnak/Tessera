// SPDX-License-Identifier: MIT

// `PropertyRow`, one property of a `PropertyGrid` (docs/specs/components/PropertyGrid.md): the name
// (and an optional description) beside the editor in the Children slot. Give the editor its name
// (`TextInput aria-label`, a `Switch` or `SegmentedControl` `label`) as `name`: the row is a group, but
// a control is announced by its own name. With `modified` the row is marked and shows a reset button
// that calls `onReset`. Parts: `tpgr-row`, `tpgr-name`, `tpgr-label`, `tpgr-desc`, `tpgr-editor`,
// `tpgr-tail`, `tpgr-reset`.

import { Children } from "tessera";

export type PropertyRowProps = {
  name: string;
  description?: string;
  modified?: boolean;
  resetLabel?: string;
  onReset?: () => void;
  children: Children;
};

export function PropertyRow({
  name,
  description = "",
  modified = false,
  resetLabel = "Reset",
  onReset,
  children,
}: PropertyRowProps) {
  return (
    <View
      role="group"
      aria-label={name}
      className={`tpgr-row ${modified ? "tpgr-modified" : "tpgr-default"}`}
    >
      <View className="tpgr-name">
        <Text className="tpgr-label">{name}</Text>
        {description !== "" && <Text className="tpgr-desc">{description}</Text>}
      </View>
      <View className="tpgr-editor">{children}</View>
      <View className="tpgr-tail">
        {modified && (
          <View
            role="button"
            tabIndex={0}
            aria-label={`${resetLabel} ${name}`}
            className="tpgr-reset"
            onClick={() => onReset()}
          >
            <Text aria-hidden={true}>{resetLabel}</Text>
          </View>
        )}
      </View>
    </View>
  );
}
