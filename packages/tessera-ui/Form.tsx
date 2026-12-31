// SPDX-License-Identifier: MIT

// `Form`, the second first-party library component (docs/design/component-library.md; docs/specs/
// forms-and-validation-v1.md section 5.2). This file is the source of truth for the IR declaration
// that `make_library_component()` in src/compiler/lowering/src/library_components.cpp used to build
// by hand with magic ids and synthetic spans (issue #70). tests/unit/library_tsx_parity_tests.cpp
// compiles this file through the ordinary parser + analyzer + lowering path and pins its IR against
// that declaration.
//
// Form is presentational: one `form` container plus the static Children slot that carries the
// caller's Fields and submit controls. It owns no validation and no state; the generated
// FormController binding in the component that owns the instance does (docs/design/compiler.md
// section 11).

import { Children, TextChangeEvent } from "tessera";

// The documented form prop records (forms section 5.2). `initial` is the field seed list as
// `name=value` pairs in declaration order; IR v1 has no record type, so the documented object
// literal `{{ email: "" }}` is not lowered and the `list<string>` form is the canonical encoding.
// Its default is the empty list, authored as the destructuring default below; the IR records a
// default on `initial` only (`?` marks it alone).
//
// `validate` and `onSubmit` are payload-free callback props: the IR records the type `callback`
// (codegen emits `std::function<void()>`). The generated binding invokes `validate` after the
// controller validates and `onSubmit` only after a successful submit.
//
// The state props (forms section 10.4, ADR-107 follow-up) carry the react-hook-form `formState` flags
// and `reset()` through the lowering of `useForm`: `resetKey` resets the controller whenever it
// changes, and the five callbacks (payload `TextChangeEvent`, `value` "1"/"0" or a decimal) run
// when `isDirty`, `isSubmitting`, `isSubmitted`, `isValid` or `submitCount` changes.
// `resetValues` (`name=value` pairs, the last `reset(values)`) become the new defaults at the next
// reset, and every change of `validateKey` validates the whole form (`trigger()`).
// `validateOnSubmit` makes submit validate untouched fields too (react-hook-form semantics).
export type FormProps = {
  initial?: string[];
  validate: () => void;
  onSubmit: () => void;
  resetKey?: int;
  validateOnSubmit?: boolean;
  resetValues?: string[];
  validateKey?: int;
  onDirty: TextChangeEvent;
  onSubmitting: TextChangeEvent;
  onSubmitted: TextChangeEvent;
  onValid: TextChangeEvent;
  onSubmitCount: TextChangeEvent;
  children: Children;
};

// The tree is the hand-written one: the `form` container and its Slot.
export function Form({
  initial = [],
  validate,
  onSubmit,
  resetKey = 0,
  validateOnSubmit = false,
  resetValues = [],
  validateKey = 0,
  onDirty,
  onSubmitting,
  onSubmitted,
  onValid,
  onSubmitCount,
  children,
}: FormProps) {
  return <View className="form">{children}</View>;
}
