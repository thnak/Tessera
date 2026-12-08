// SPDX-License-Identifier: MIT

// `FieldSet`, the labelled group of related form controls of the Instrument library (ADR-064 tier 4,
// docs/specs/components/FieldSet.md; the HTML `fieldset`/`legend`). The legend is `label`, an optional
// `description` sits under it, and the controls arrive in the Children slot. Parts: `tfs`,
// `tfs-legend`, `tfs-description` and `tfs-body`, from `fieldset.css`, theme tokens only.
//
// Accessibility: a `group` named by `label` that reports `aria-disabled`. `disabled` dims the group and
// marks it disabled for assistive technology; it is a visual and semantic state, because a component
// cannot push a prop into the controls of its Children slot (no context, ir-v1.md section 3.4), so the
// caller still passes `disabled` to each control. The group takes no focus and no keyboard of its own.

import { Children } from "tessera";

export type FieldSetProps = {
  label: string;
  description?: string;
  disabled?: boolean;
  children: Children;
};

export function FieldSet({ label, description = "", disabled = false, children }: FieldSetProps) {
  return (
    <View
      role="group"
      aria-label={label}
      aria-disabled={disabled}
      className={`tfs ${disabled ? "tfs-disabled" : "tfs-enabled"}`}
    >
      <Text className="tfs-legend">{label}</Text>
      {description !== "" && <Text className="tfs-description">{description}</Text>}
      <View className="tfs-body">{children}</View>
    </View>
  );
}
