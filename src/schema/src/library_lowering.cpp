// SPDX-License-Identifier: MIT

// Tags that lower onto library components (docs/specs/jsx-intrinsics-v1/html-aliases.md section
// 3.8, issue #1041): `input type="checkbox"|"radio"|"range"`, `progress`, `meter`,
// `details` and `form` (#1134). The alias table keeps the intrinsic carrier of each tag for the
// typings; this table is what the lowering reads to resolve the element to the imported component
// and to rewrite its attributes (`checked` -> `selected`, `onChange` -> `onToggle`, `aria-label` ->
// `label`).

#include "tables.hpp"

#include <span>
#include <string_view>

namespace tessera::schema::internal {
namespace {

template<typename Row, std::size_t N> constexpr std::span<const Row> rows(const Row (&list)[N]) {
    return std::span<const Row>(list, N);
}

constexpr std::string_view kFormRule = "form and validation belong to library `Form`/`Field`";

// Attributes every `input` control rejects the same way.
#define TESSERA_INPUT_FORM_REJECTS                                                                 \
    {"name", "", "", kFormRule}, {"required", "", "", kFormRule}, {"form", "", "", kFormRule},     \
        {"autoFocus", "", "", "use `autoFocus` on a focusable `View`"}
#define TESSERA_INPUT_COMMON_REJECTS                                                               \
    TESSERA_INPUT_FORM_REJECTS,                                                                    \
        {"value", "", "", "the checked state is `checked`; a submitted value is a form rule"}

constexpr LibraryAttr kCheckboxAttrs[] = {
    {"checked", "checked", "boolean", ""},
    {"disabled", "disabled", "boolean", ""},
    {"onChange", "onToggle", "() => void", ""},
    {"aria-label", "label", "string", ""},
    TESSERA_INPUT_COMMON_REJECTS,
    // A written `checked` also sets `controlled` (controlled_when below); without it the Checkbox
    // is uncontrolled and starts at `defaultChecked` (#1048).
    {"defaultChecked", "defaultChecked", "boolean", ""},
};

constexpr LibraryAttr kRadioAttrs[] = {
    {"checked", "selected", "boolean", ""},
    {"disabled", "disabled", "boolean", ""},
    {"onChange", "onSelect", "() => void", ""},
    {"aria-label", "label", "string", ""},
    TESSERA_INPUT_COMMON_REJECTS,
    {"defaultChecked", "", "",
     "the library `Radio` is controlled: keep the selection in state, or use `RadioOptions` for a "
     "group that owns it"},
};

constexpr LibraryAttr kRangeAttrs[] = {
    {"defaultValue", "defaultValue", "number", ""},
    {"min", "min", "number", ""},
    {"max", "max", "number", ""},
    {"step", "step", "number", ""},
    {"aria-label", "label", "string", ""},
    TESSERA_INPUT_FORM_REJECTS,
    {"disabled", "disabled", "boolean", ""},
    // A written `value` also sets `controlled` (controlled_when below); the arrow parameter of
    // `onChange` is the `int` value, so `(v) => setV(v)` needs no annotation (#1072).
    {"value", "value", "number", ""},
    {"onChange", "onChange", "(value: number) => void", "", "int"},
};

constexpr LibraryAttr kProgressAttrs[] = {
    {"value", "value", "number", ""},
    {"max", "max", "number", ""},
    {"aria-label", "label", "string", ""},
};

constexpr LibraryAttr kMeterAttrs[] = {
    {"value", "value", "number", ""},      {"min", "min", "number", ""},
    {"max", "max", "number", ""},          {"low", "low", "number", ""},
    {"high", "high", "number", ""},        {"optimum", "optimum", "number", ""},
    {"aria-label", "label", "string", ""},
};

constexpr LibraryAttr kDetailsAttrs[] = {
    {"open", "defaultOpen", "boolean", ""},
    {"name", "", "", "an exclusive group of disclosures is not in V1"},
    {"onToggle", "", "", "the open state is internal to the library `Details`"},
};

// `<form>` (#1134): the controller lives in the component that owns the instance, so only the
// payload-free `onSubmit` maps; the HTML submission attributes have no V1 meaning.
constexpr LibraryAttr kFormAttrs[] = {
    {"onSubmit", "onSubmit", "() => void", ""},
    {"action", "", "", "a submit runs `onSubmit`; there is no request target"},
    {"method", "", "", "a submit runs `onSubmit`; there is no request method"},
    {"noValidate", "", "", "the controller always validates on submit"},
    {"name", "", "", "a form has no name in V1"},
};

// `<dialog>` (#1052, ADR-059 group E, ADR-081): the library `Dialog` is a modal surface over the
// declarative `<Overlay>`; `open` controls it (absent means closed, as in a browser) and `onClose`
// is the Escape/Back/close report. The library title is the accessible name and the visible
// heading, so `aria-label` maps to it; the modal layer never dismisses on an outside press.
constexpr LibraryAttr kDialogAttrs[] = {
    {"open", "open", "boolean", ""},
    {"onClose", "onClose", "() => void", ""},
    {"aria-label", "title", "string", ""},
    {"onCancel", "", "", "Escape and Back dismiss the modal layer and call `onClose`"},
    {"aria-labelledby", "", "",
     "use `aria-label`; the library `Dialog` names its region with `title`"},
};

#undef TESSERA_INPUT_COMMON_REJECTS
#undef TESSERA_INPUT_FORM_REJECTS

constexpr LibraryLowering kLowerings[] = {
    {"input", "checkbox", "Checkbox", "tessera-ui/Checkbox", rows(kCheckboxAttrs), "checked",
     "controlled"},
    {"input", "radio", "Radio", "tessera-ui/Radio", rows(kRadioAttrs)},
    {"input", "range", "Range", "tessera-ui/Range", rows(kRangeAttrs), "value", "controlled"},
    {"progress", "", "ProgressBar", "tessera-ui/ProgressBar", rows(kProgressAttrs)},
    {"meter", "", "Meter", "tessera-ui/Meter", rows(kMeterAttrs)},
    {"details", "", "Details", "tessera-ui/Details", rows(kDetailsAttrs)},
    {"form", "", "Form", "tessera-ui/Form", rows(kFormAttrs)},
    {"dialog", "", "Dialog", "tessera-ui/Dialog", rows(kDialogAttrs)},
};

} // namespace

std::span<const LibraryLowering> library_lowering_table() {
    return kLowerings;
}

} // namespace tessera::schema::internal
