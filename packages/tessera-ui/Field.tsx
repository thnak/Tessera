// SPDX-License-Identifier: MIT

// `Field`, the first-party library component (docs/design/component-library.md; docs/specs/
// forms-and-validation-v1.md section 5.1). This file is the source of truth for the IR declaration
// that `make_library_component()` in src/compiler/lowering/src/library_components.cpp used to build
// by hand with magic ids and synthetic spans (issue #70). tests/unit/library_tsx_parity_tests.cpp
// compiles this file through the ordinary parser + analyzer + lowering path and pins its IR against
// that declaration.
//
// Field renders the programmatic label, the current value and the visible error above the caller's
// widget, which arrives in the static Children slot. It owns no validation and no state:
// `required`, `validators` and the error records are data the surrounding Form owns, never logic
// evaluated here.

import { Children, TextChangeEvent } from "tessera";
import { FieldLabel } from "./FieldLabel";
import { FieldStatus } from "./FieldStatus";

// `formValue` and `triggerKey` carry react-hook-form's `setValue` and `trigger("x")` (forms
// bridge section 10.4): a changed `formValue` is written into the form controller, and every change
// of `triggerKey` touches the field so its errors show. Neither is drawn.
//
// The documented field prop records (forms section 5.1). A default is authored as a destructuring
// default below: the IR records it as the prop's `default_value`, and codegen initializes the
// generated field with it. `?` marks exactly the records that may be omitted. `validators` and
// `errors` default to the empty list.
//
// `onValidate` is a callback prop. The IR records its payload record `TextChangeEvent` as the prop
// type and binds it through the node's events, never as a value (codegen emits
// `std::function<void(const TextChangeEvent&)>`).
export type FieldProps = {
  name?: string;
  label?: string;
  value?: string;
  defaultValue?: string;
  required?: boolean;
  validators?: string[];
  onValidate: TextChangeEvent;
  error?: string;
  errors?: string[];
  formValue?: string;
  triggerKey?: int;
  children: Children;
};

// The tree is the `field` container, then the label, the status (the current value and the error
// text) and the caller's widget at the Slot. The defaults are on every record that may be omitted,
// including the ones this tree does not read: they are the component's prop contract, not local
// values.
//
// ADR-064 tier 4 names `FieldLabel` and `FieldStatus` as parts of their own, and they are library
// components (issue #1386). Both are multi-root (ADR-133): their `Text` lines land directly in the
// `field` container, so the scene tree is the one this component always built: the label
// (`::part(field-label)`), the value and the error (both `::part(field-status)`), then the
// widget. `part` is a space-separated literal list and is API (stylesheet-v1 section 6.3).
export function Field({
  name = "",
  label = "",
  value = "",
  defaultValue = "",
  required = false,
  validators = [],
  onValidate,
  error = "",
  errors = [],
  formValue = "",
  triggerKey = 0,
  children,
}: FieldProps) {
  return (
    <View className="field tfield">
      <FieldLabel label={label} />
      <FieldStatus help={value} error={error} />
      {children}
    </View>
  );
}
