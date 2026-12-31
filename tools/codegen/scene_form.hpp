// SPDX-License-Identifier: MIT

#pragma once

// The preview session's slice of the generated form-state binding (issue #1140 item 4;
// docs/specs/forms-and-validation-v1.md sections 5.2-5.3). `<form>` lowers onto the library
// `Form`, and a `type="submit"|"reset"` button carries the IR click action `form::submit`/
// `form::reset` instead of a handler id. Codegen resolves that id to the enclosing Form's
// generated `submit_form_N()`/`reset_form_N()`; the preview runs the same binding over a real
// `tessera::ui::forms::Form` controller, so a scripted click produces the submit/reset the
// native build would: `initial` seeds, the Field `required`/`validators` rules, the
// first-invalid report and focus, the `onSubmit`/`validate` callbacks, and the controller-owned
// Field `value`/`error`/`errors` refresh (the Field callee's `prop::value`/`prop::error`/
// `prop::errors` cells, which its status lines paint).
//
// The collection mirrors codegen's `collect_form_plan` (form_binding.cpp) over the IR the walk
// builds: the nearest enclosing library `Form` instance owns each `Field`/`form::` button in
// its slot content, seeded from the literal `initial` seeds and the literal rules. A form the
// collection cannot model (a seed or rule that is not the literal data codegen requires) builds
// no controller: its buttons stay unrun with a named reason instead of running a guessed
// binding. The controller lives in the session (`scene_session.hpp`), keyed by the Form
// instance's node id, so it survives a rebuild; a rebuild re-seeds only a fresh form and
// otherwise re-syncs the typed values from the widgets.

#include "tessera/compiler/ir/module.hpp"
#include "tessera/ui/forms/form_model.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::cli {

// One Field declaration of a `\`Form\`` binding, in declaration order. `frame` is the component
// frame whose scope holds the Field callee's `prop::value`/`prop::error` cells (the frame the
// Field instance was built in), so a refresh writes the callee scope its status lines read;
// `widget` is the automation id of the slot widget's scene node, or 0 when the slice does not
// model the edit wiring (no widget, a wrapper, or a widget without an id).
struct SceneFormField {
    std::string name;
    std::vector<std::string> validators; // the literal `validators` strings, in order
    bool required = false;               // the literal `required` flag
    std::size_t frame = 0;
    std::uint64_t widget = 0;
    std::string on_validate;  // the `onValidate` handler id, empty when the Field binds none
    std::string node_id;      // the Field instance node id, which names its callee frame
    bool form_value = false;  // the Field has `formValue`
    bool trigger_key = false; // the Field has `triggerKey`
};

// One `FieldArray` instance of a build (ADR-165): the literal data codegen builds its model from.
struct SceneFormArray {
    std::string name;
    std::string owner;     // the enclosing Form's session key
    std::size_t frame = 0; // the frame whose scope holds the row-key state
    std::vector<std::string> columns;
    std::vector<std::vector<std::string>> seed; // one value per column and row
    std::string rows_state;                     // without the `state::` prefix
    std::string data_state;                     // empty when no handler reads the values
};

// One library `Form` instance of a build: its controller seed data and the callbacks a
// submit runs. `on_submit`/`validate` are handler ids in `frame` (the owning component), empty
// when the instance binds none. A `form::` button records the index of its owning form here so
// the session resolves the action without re-walking the tree.
struct SceneFormBinding {
    std::string node_id; // the Form instance node id (`node::N`)
    // The session's key: the node id under the path of the component instance that owns the Form,
    // so two instances of one component keep a controller each.
    std::string key;
    std::size_t frame = 0;
    // Set for a field-array row (`FieldArrayRow`), which has its own controller: the array's name,
    // the owning Form's key and the row's key.
    std::string row_array;
    std::string row_owner;
    std::int32_t row_key = 0;
    // The literal `initial` seeds as `(name, value)` pairs, in declaration order.
    std::vector<std::pair<std::string, std::string>> seeds;
    std::vector<SceneFormField> fields;
    std::string on_submit;
    std::string validate;
    // The state callbacks the instance binds (`onDirty`, ...), prop name -> handler id.
    std::map<std::string, std::string> state_events;
};

// One `form::submit`/`form::reset` button of a build: the IR action id and the index (into
// `SceneBuildResult::forms`) of the Form that owns it.
struct SceneFormButton {
    std::uint64_t automation_id = 0;
    std::string action; // `form::submit` or `form::reset`
    std::size_t form = 0;
    std::size_t frame = 0;
};

} // namespace tessera::compiler::codegen::cli
