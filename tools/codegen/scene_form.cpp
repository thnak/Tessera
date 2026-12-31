// SPDX-License-Identifier: MIT

// The library-Form collection of the scene walk (issue #1140 item 4; `scene_form.hpp` states
// the binding). This is codegen's `collect_form_plan` (form_binding.cpp) mirrored over the IR
// the walk builds: the nearest enclosing library `Form` instance owns the `Field`s and the
// `form::submit`/`form::reset` buttons in its slot content, seeded from the literal `initial`
// list and the literal `required`/`validators` rules. What the collection cannot model -- a
// non-literal seed or rule, a duplicate field name, a nested Form, a button outside a Form --
// is the same `TESSERA_CODEGEN_UNSUPPORTED` codegen reports, so the preview predicts the native
// build instead of guessing a binding codegen would refuse.

#include "scene_build_internal.hpp"

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace eval = tessera::compiler::eval;
namespace ir = tessera::compiler::ir;

constexpr std::string_view kFieldFile = "tessera-ui/Field.tsx";
constexpr std::string_view kFormFile = "tessera-ui/Form.tsx";

bool is_package_file(std::string_view file, std::string_view tail) {
    if (file == tail) {
        return true;
    }
    return file.size() > tail.size() && file.ends_with(tail) &&
           file[file.size() - tail.size() - 1] == '/';
}

const ir::Expr* find_prop(const ir::Node& node, std::string_view name) {
    const auto found = node.props.find(std::string(name));
    return found == node.props.end() ? nullptr : found->second.get();
}

std::optional<std::string_view> string_literal(const ir::Expr* expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    if (const auto* text = std::get_if<std::string>(&expr->literal)) {
        return std::string_view(*text);
    }
    return std::nullopt;
}

// The automation id of one IR node as the walk assigns it: the explicit `automation_id`, else
// the `ui_id`, salted inside an instance exactly as `build_node` salts the scene node's id. A
// node with neither carries no addressable scene node, so a widget recorded with id 0 simply
// has no focus target -- the same node a generated binding could not focus either.
std::uint64_t node_automation_id(const ir::Node& node, std::uint64_t salt) {
    std::uint64_t id = 0;
    const auto parse = [](std::string_view text, std::uint64_t& out) {
        if (text.empty()) {
            return false;
        }
        std::uint64_t value = 0;
        for (const char c : text) {
            if (c < '0' || c > '9') {
                return false;
            }
            value = value * 10ULL + static_cast<std::uint64_t>(c - '0');
        }
        out = value;
        return true;
    };
    if (!parse(node.automation_id, id) && !parse(node.ui_id, id)) {
        return 0;
    }
    if (salt != 0) {
        id = (id ^ (salt * 0x9E3779B97F4A7C15ULL)) | 1ULL;
    }
    return id;
}

} // namespace

bool Builder::is_library_form(const ir::Node& node) const {
    if (node.kind != ir::NodeKind::Component || module_ == nullptr) {
        return false;
    }
    const ir::Component* callee = find_callee(node);
    return callee != nullptr && callee->name == "Form" &&
           is_package_file(callee->source.file, kFormFile);
}

bool Builder::is_library_field(const ir::Node& node) const {
    if (node.kind != ir::NodeKind::Component || module_ == nullptr) {
        return false;
    }
    const ir::Component* callee = find_callee(node);
    return callee != nullptr && callee->name == "Field" &&
           is_package_file(callee->source.file, kFieldFile);
}

bool Builder::is_library_array(const ir::Node& node, std::string_view name) const {
    if (node.kind != ir::NodeKind::Component || module_ == nullptr) {
        return false;
    }
    const ir::Component* callee = find_callee(node);
    return callee != nullptr && callee->name == name &&
           is_package_file(callee->source.file, "tessera-ui/" + std::string(name) + ".tsx");
}

// A `FieldArray` records its data; a `FieldArrayRow` is a Form of its own (ADR-165).
bool Builder::note_array_node(const ir::Node& node) {
    const std::optional<std::string_view> name = string_literal(find_prop(node, "name"));
    if (!name) {
        result_.error = "TESSERA_CODEGEN_UNSUPPORTED: `" + node.id + "` needs a literal `name`";
        return false;
    }
    if (is_library_array(node, "FieldArrayRow")) {
        SceneFormBinding row;
        row.node_id = node.id;
        row.frame = frame_index_;
        row.row_array = std::string(*name);
        if (const auto found = scope_->find("prop::rowKey"); found != scope_->end()) {
            if (const std::int32_t* key = found->second.as_int()) {
                row.row_key = *key;
            }
        }
        // The innermost Form around the rows is the one that owns the array.
        row.row_owner = form_stack_.empty() ? std::string() : result_.forms[form_stack_.back()].key;
        row.key = row.row_owner + "/" + row.row_array + "#" + std::to_string(row.row_key);
        form_stack_.push_back(result_.forms.size());
        result_.forms.push_back(std::move(row));
        return true;
    }
    if (form_stack_.empty()) {
        result_.error = "TESSERA_CODEGEN_UNSUPPORTED: a FieldArray belongs inside a Form";
        return false;
    }
    SceneFormArray array;
    array.name = std::string(*name);
    array.owner = result_.forms[form_stack_.back()].key;
    array.frame = frame_index_;
    const auto strings = [&node](std::string_view prop) {
        std::vector<std::string> out;
        if (const ir::Expr* list = find_prop(node, prop);
            list != nullptr && list->kind == ir::ExprKind::Array) {
            for (const ir::ExprPtr& item : list->operands) {
                if (const std::optional<std::string_view> text = string_literal(item.get())) {
                    out.emplace_back(*text);
                }
            }
        }
        return out;
    };
    array.columns = strings("columns");
    // `row.column=value`, rows in order, as codegen reads them.
    for (const std::string& seed : strings("seed")) {
        const std::size_t dot = seed.find('.');
        const std::size_t equals = seed.find('=');
        if (dot == std::string::npos || equals == std::string::npos || equals < dot) {
            continue;
        }
        const std::string column = seed.substr(dot + 1, equals - dot - 1);
        std::size_t row = 0;
        (void)std::from_chars(seed.data(), seed.data() + dot, row);
        if (row >= array.seed.size()) {
            array.seed.resize(row + 1, std::vector<std::string>(array.columns.size()));
        }
        for (std::size_t i = 0; i < array.columns.size(); ++i) {
            if (array.columns[i] == column) {
                array.seed[row][i] = seed.substr(equals + 1);
            }
        }
    }
    if (const ir::Expr* rows = find_prop(node, "rows");
        rows != nullptr && rows->kind == ir::ExprKind::Ref && rows->id.starts_with("state::")) {
        array.rows_state = rows->id.substr(7);
    }
    if (const std::optional<std::string_view> data = string_literal(find_prop(node, "data"))) {
        array.data_state = std::string(*data);
    }
    result_.form_arrays.push_back(std::move(array));
    return true;
}

bool Builder::note_form_node(const ir::Node& node, std::uint64_t automation_id, bool) {
    const auto fail = [this](std::string message) {
        result_.error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
        return false;
    };
    if (is_library_array(node, "FieldArray") || is_library_array(node, "FieldArrayRow")) {
        return note_array_node(node);
    }
    if (is_library_form(node)) {
        if (!form_stack_.empty()) {
            return fail("a Form (`" + node.id +
                        "`) inside another Form is deferred; use one Form per field set");
        }
        // The literal `initial` seeds (`name=value` strings), as codegen requires.
        std::vector<std::pair<std::string, std::string>> seeds;
        if (const ir::Expr* initial = find_prop(node, "initial")) {
            if (initial->kind != ir::ExprKind::Array) {
                return fail("`initial` of the Form instance `" + node.id +
                            "` must be a literal `name=value` string array");
            }
            for (const ir::ExprPtr& item : initial->operands) {
                const std::optional<std::string_view> seed = string_literal(item.get());
                if (!seed) {
                    return fail("`initial` of the Form instance `" + node.id +
                                "` must contain string literals only");
                }
                const std::size_t split = seed->find('=');
                if (split == std::string_view::npos || split == 0) {
                    return fail("the Form seed `" + std::string(*seed) +
                                "` is not `name=value`; an empty or missing name has no field");
                }
                seeds.emplace_back(std::string(seed->substr(0, split)),
                                   std::string(seed->substr(split + 1)));
            }
        }
        SceneFormBinding binding;
        binding.node_id = node.id;
        binding.key = instance_key_ + "/" + node.id + loop_path_;
        binding.frame = frame_index_;
        binding.seeds = std::move(seeds);
        if (const auto submitted = node.events.find("onSubmit"); submitted != node.events.end()) {
            binding.on_submit = submitted->second;
        }
        if (const auto validated = node.events.find("validate"); validated != node.events.end()) {
            binding.validate = validated->second;
        }
        for (const char* event :
             {"onDirty", "onSubmitting", "onSubmitted", "onValid", "onSubmitCount"}) {
            if (const auto found = node.events.find(event); found != node.events.end()) {
                binding.state_events.emplace(event, found->second);
            }
        }
        form_stack_.push_back(result_.forms.size());
        result_.forms.push_back(std::move(binding));
        return true;
    }

    if (!form_stack_.empty() && is_library_field(node)) {
        SceneFormBinding& binding = result_.forms[form_stack_.back()];
        const std::optional<std::string_view> name = string_literal(find_prop(node, "name"));
        if (!name || name->empty()) {
            return fail("a Field inside a Form needs a string-literal `name`; the controller "
                        "resolves the field by that path");
        }
        for (const SceneFormField& existing : binding.fields) {
            if (existing.name == *name) {
                return fail("two Fields inside the Form instance name `" + std::string(*name) +
                            "`; field names are stable paths and must be unique");
            }
        }
        for (const std::string_view owned : {"value", "defaultValue", "error", "errors"}) {
            if (find_prop(node, owned) != nullptr) {
                return fail("the form-bound Field `" + std::string(*name) + "` passes `" +
                            std::string(owned) +
                            "`; the Form controller resolves that prop by `name`, so the "
                            "explicit prop is rejected");
            }
        }
        SceneFormField field;
        field.name = std::string(*name);
        field.frame = frame_index_;
        field.node_id = node.id;
        field.form_value = find_prop(node, "formValue") != nullptr;
        field.trigger_key = find_prop(node, "triggerKey") != nullptr;
        if (const ir::Expr* required = find_prop(node, "required")) {
            const auto* flag = required->kind == ir::ExprKind::Literal
                                   ? std::get_if<bool>(&required->literal)
                                   : nullptr;
            if (flag == nullptr) {
                return fail("`required` of the form-bound Field `" + field.name +
                            "` must be a literal bool (a dynamic rule is deferred)");
            }
            field.required = *flag;
        }
        if (const ir::Expr* validators = find_prop(node, "validators")) {
            if (validators->kind != ir::ExprKind::Array) {
                return fail("`validators` of the form-bound Field `" + field.name +
                            "` must be a literal string array (a dynamic rule is deferred)");
            }
            for (const ir::ExprPtr& item : validators->operands) {
                const std::optional<std::string_view> text = string_literal(item.get());
                if (!text) {
                    return fail("`validators` of the form-bound Field `" + field.name +
                                "` must contain string literals only");
                }
                field.validators.emplace_back(*text);
            }
        }
        if (const auto on_validate = node.events.find("onValidate");
            on_validate != node.events.end()) {
            field.on_validate = on_validate->second;
        }
        // The widget is the Field's first slot child, when it is a text widget (the case the
        // generated edit adapter wires); a wrapper or a non-text widget records no widget, so
        // its edits do not reach the controller -- the same deferral codegen states.
        if (!node.children.empty()) {
            const ir::Node& widget = node.children.front();
            if (widget.kind == ir::NodeKind::TextInput || widget.kind == ir::NodeKind::TextArea) {
                field.widget = node_automation_id(widget, salt_);
            }
        }
        binding.fields.push_back(std::move(field));
        return true;
    }

    if (node.kind == ir::NodeKind::Button) {
        const auto click = node.events.find("onClick");
        if (click != node.events.end() &&
            (click->second == "form::submit" || click->second == "form::reset")) {
            if (form_stack_.empty()) {
                return fail("the `" + click->second.substr(6) + "` button `" + node.id +
                            "` is outside a `<form>`; it has no controller to run");
            }
            // The walk records the button when it records the node's events (before this
            // note); bind it to the enclosing form now that the stack is known.
            for (SceneFormButton& button : result_.form_buttons) {
                if (button.automation_id == automation_id && button.frame == frame_index_ &&
                    button.action == click->second && button.form == 0) {
                    button.form = form_stack_.back();
                }
            }
        }
    }
    return true;
}

} // namespace tessera::compiler::codegen::cli::internal
