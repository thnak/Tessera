// SPDX-License-Identifier: MIT

// Generated field arrays (ADR-165). The component that owns a Form owns one
// `forms::FieldArray` per `FieldArray` inside it and mirrors the row keys into the state the row
// list reads. Each row is a generated component that borrows its row's `forms::Form`, looked up by
// key on every use: a removed row's Form is destroyed, so nothing keeps a pointer to it.

#include "core/emit_common.hpp"
#include "emit_forms.hpp"
#include "hooks/emit_field_array_action.hpp"

#include <string>

namespace tessera::compiler::codegen::internal {
namespace {

std::string array_member(const FieldArrayBinding& array) {
    return "array_" + std::to_string(array.ordinal) + "_";
}

std::string seed_method(const FieldArrayBinding& array) {
    return "seed_array_" + std::to_string(array.ordinal);
}

std::string changed_method(const FieldArrayBinding& array) {
    return "array_" + std::to_string(array.ordinal) + "_changed";
}

const FormBinding* borrowed_form(const FormPlan& plan) {
    for (const FormBinding& form : plan.forms) {
        if (form.borrowed) {
            return &form;
        }
    }
    return nullptr;
}

// Every live row instance of one array, as `tsr_row`.
void open_rows(CppWriter& writer, const FieldArrayBinding& array) {
    const std::string row = std::to_string(array.row_ordinal);
    writer.open("for (auto& tsr_slot : this->list_" + row + "_items_)");
    writer.open("if (auto* tsr_row = tsr_slot.child_" + row + ".get())");
}

void close_rows(CppWriter& writer) {
    writer.close("");
    writer.close("");
}

} // namespace

void emit_field_array_declarations(CppWriter& writer, const FormPlan& plan) {
    if (const FormBinding* row = borrowed_form(plan)) {
        writer.line("// Lent by the component that owns the field array (ADR-165).");
        writer.line("tessera::ui::forms::FieldArray* " + field_array_member(row->array_symbol) +
                    " = nullptr;");
        writer.line("// Enter in a row input submits the owner's form.");
        writer.line("void (*tsr_submit_)(void*) = nullptr;");
        writer.line("void* tsr_submit_context_ = nullptr;");
        writer.line("// Binds a row whose array entry was removed, until the row leaves.");
        writer.line("std::optional<tessera::ui::forms::Form> tsr_spare_;");
        writer.line("void tsr_lend(tessera::ui::forms::FieldArray* array, void (*submit)(void*),");
        writer.line("              void* context);");
        writer.line("void tsr_resolve_row();");
        writer.line("void tsr_reveal_errors();");
        writer.line("bool tsr_focus_invalid(tessera::ui::FocusManager* manager);");
    }
    for (const FieldArrayBinding& array : plan.arrays) {
        writer.line("std::optional<tessera::ui::forms::FieldArray> " + array_member(array) + ";");
        writer.line("tessera::ui::forms::FieldArray* " + field_array_member(array.name) +
                    " = nullptr;");
        writer.line("void " + seed_method(array) + "();");
        writer.line("void " + changed_method(array) + "();");
    }
}

void emit_field_array_adapters(CppWriter& writer, const ir::Component& component,
                               const FormPlan& plan) {
    for (const FieldArrayBinding& array : plan.arrays) {
        writer.open("void " + changed_method(array) + "_adapter(void* context)");
        writer.line("static_cast<" + component.name + "*>(context)->" + changed_method(array) +
                    "();");
        writer.close("");
    }
    for (const FieldArrayBinding& array : plan.arrays) {
        writer.open("void " + field_array_row_submit(array.name) + "(void* context)");
        writer.line("(void)static_cast<" + component.name + "*>(context)->submit_form_" +
                    std::to_string(array.form_ordinal) + "();");
        writer.close("");
    }
}

void emit_field_array_source(CppWriter& writer, const ir::Component& component,
                             const FormPlan& plan) {
    for (const FieldArrayBinding& array : plan.arrays) {
        const std::string member = "this->" + array_member(array);
        const std::string columns = std::to_string(array.columns.size());
        writer.open("void " + component.name + "::" + seed_method(array) + "()");
        writer.open("if (" + member + ".has_value())");
        writer.line("return;");
        writer.close("");
        writer.line("tessera::ui::forms::FieldArrayConfig config;");
        writer.line("config.name = " + escape_string(array.name) + ";");
        writer.line("config.max_rows = " + std::to_string(array.max_rows) + ";");
        writer.line("std::vector<tessera::ui::forms::SchemaField> columns(" + columns + ");");
        for (std::size_t i = 0; i < array.columns.size(); ++i) {
            writer.line("columns[" + std::to_string(i) +
                        "].name = " + escape_string(array.columns[i]) + ";");
        }
        writer.line(member + ".emplace(config, std::move(columns));");
        writer.line("std::vector<std::vector<tessera::ui::forms::FormValue>> rows(" +
                    std::to_string(array.seed.size()) + ",");
        writer.line("    std::vector<tessera::ui::forms::FormValue>(" + columns + "));");
        for (std::size_t row = 0; row < array.seed.size(); ++row) {
            for (std::size_t column = 0; column < array.seed[row].size(); ++column) {
                if (array.seed[row][column].empty()) {
                    continue;
                }
                writer.line("rows[" + std::to_string(row) + "][" + std::to_string(column) +
                            "].text = " + escape_string(array.seed[row][column]) + ";");
            }
        }
        writer.line("(void)" + member + "->reset_to(rows);");
        writer.line(member + "->set_change_hook(&" + changed_method(array) + "_adapter, this);");
        writer.line("this->" + field_array_member(array.name) + " = &*" + member + ";");
        writer.close("");
        writer.line("");

        writer.open("void " + component.name + "::" + changed_method(array) + "()");
        writer.line("std::vector<int> keys;");
        writer.line("keys.reserve(" + member + "->size());");
        writer.open("for (std::size_t i = 0; i < " + member + "->size(); ++i)");
        writer.line("keys.push_back(static_cast<int>(" + member + "->key_at(i)));");
        writer.close("");
        writer.line("this->set_" + array.rows_state + "(std::move(keys));");
        writer.close("");
        writer.line("");
    }
    const FormBinding* row = borrowed_form(plan);
    if (row == nullptr) {
        return;
    }
    const std::string apply = "apply_form_fields_" + std::to_string(row->ordinal) + "();";
    const auto repaint = [&] {
        writer.line(apply);
        for (const FormFieldBinding& field : row->fields) {
            writer.line("this->" + instance_member(field.ordinal) + ".apply_state();");
        }
    };
    writer.open("void " + component.name +
                "::tsr_lend(tessera::ui::forms::FieldArray* array, void (*submit)(void*), "
                "void* context)");
    writer.line("this->" + field_array_member(row->array_symbol) + " = array;");
    writer.line("this->tsr_submit_ = submit;");
    writer.line("this->tsr_submit_context_ = context;");
    writer.close("");
    writer.line("");
    writer.open("void " + component.name + "::tsr_resolve_row()");
    writer.line("tessera::ui::forms::Form* row = nullptr;");
    writer.open("if (this->" + field_array_member(row->array_symbol) + " != nullptr)");
    writer.line("row = this->" + field_array_member(row->array_symbol) + "->row_by_key(");
    writer.line("    static_cast<tessera::ui::forms::RowKey>(this->prop_rowKey_));");
    writer.close("");
    writer.open("if (row == nullptr)");
    writer.open("if (!this->tsr_spare_)");
    writer.line("this->tsr_spare_.emplace();");
    writer.close("");
    writer.line("row = &*this->tsr_spare_;");
    writer.close("");
    writer.line("this->" + row->symbol + "controller_ = row;");
    writer.close("");
    writer.line("");
    writer.open("void " + component.name + "::tsr_reveal_errors()");
    writer.line("this->" + row->symbol + "errors_visible_ = true;");
    repaint();
    writer.close("");
    writer.line("");
    writer.open("bool " + component.name +
                "::tsr_focus_invalid(tessera::ui::FocusManager* manager)");
    for (const FormFieldBinding& field : row->fields) {
        const std::string id = form_field_member(row->ordinal, field.symbol, "id");
        writer.open("if (const tessera::ui::forms::FieldState* state = form_" +
                    std::to_string(row->ordinal) + "().field(this->" + id +
                    "); state != nullptr && state->blocking())");
        writer.line("focus_generated_field(manager, this->" +
                    form_field_member(row->ordinal, field.symbol, "widget") + ");");
        writer.line("return true;");
        writer.close("");
    }
    if (row->fields.empty()) {
        writer.line("(void)manager;");
    }
    writer.line("return false;");
    writer.close("");
    writer.line("");
}

void emit_borrowed_form_accessor(CppWriter& writer, const ir::Component& component,
                                 const FormBinding& form) {
    const std::string ordinal = std::to_string(form.ordinal);
    writer.open("tessera::ui::forms::Form& " + component.name + "::form_" + ordinal + "()");
    writer.line("seed_form_" + ordinal + "();");
    writer.line("tsr_resolve_row();");
    writer.line("return *this->" + form.symbol + "controller_;");
    writer.close("");
    writer.line("");
}

void emit_borrowed_form_seed(CppWriter& writer, const FormBinding& form) {
    writer.line("this->tsr_resolve_row();");
    for (const FormFieldBinding& field : form.fields) {
        const std::string member = form_field_member(form.ordinal, field.symbol, "id");
        const std::string controller = "this->" + form.symbol + "controller_";
        writer.line(member + " = " + controller + "->find_field(" + escape_string(field.name) +
                    ")");
        writer.line("    .value_or(tessera::ui::forms::kInvalidFieldId);");
        writer.open("if (" + member + " == tessera::ui::forms::kInvalidFieldId)");
        writer.line(member + " = " + controller + "->add_field(" + escape_string(field.name) + ")");
        writer.line("    .value_or(tessera::ui::forms::kInvalidFieldId);");
        writer.close("");
        if (field.rules.empty()) {
            continue;
        }
        writer.open("if (" + controller + "->rule_count(" + member + ") == 0)");
        emit_form_rules(writer, form, field);
        writer.close("");
    }
}

void emit_field_array_submit_gate(CppWriter& writer, const FormPlan& plan,
                                  const FormBinding& form) {
    for (const FieldArrayBinding& array : plan.arrays) {
        if (array.form_ordinal != form.ordinal) {
            continue;
        }
        const std::string member = "this->" + array_member(array);
        writer.open("if (!" + member + "->validate_all())");
        writer.open("if (result.status == tessera::ui::forms::SubmitStatus::Ok)");
        writer.line("result.status = tessera::ui::forms::SubmitStatus::Invalid;");
        writer.close("");
        writer.close("");
        open_rows(writer, array);
        writer.line("tsr_row->tsr_reveal_errors();");
        close_rows(writer);
    }
}

void emit_field_array_data(CppWriter& writer, const FormPlan& plan, const FormBinding& form,
                           bool clear) {
    for (const FieldArrayBinding& array : plan.arrays) {
        if (array.form_ordinal != form.ordinal || array.data_state.empty()) {
            continue;
        }
        const std::string setter = "this->set_" + array.data_state + "(";
        if (clear) {
            // The values (secrets included) stay in state only for the call.
            writer.line(setter + "{});");
            continue;
        }
        const std::string member = "this->" + array_member(array);
        writer.open("");
        writer.line("std::remove_cvref_t<decltype(this->" + array.data_state + "())> values;");
        writer.open("for (std::size_t i = 0; i < " + member + "->size(); ++i)");
        writer.line("const auto& cells = " + member + "->row(i)->fields();");
        std::string value;
        for (std::size_t column = 0; column < array.columns.size(); ++column) {
            value += (column == 0 ? "" : ", ") + std::string("cells[") + std::to_string(column) +
                     "].value.text";
        }
        const bool plain = array.columns.size() == 1 && array.columns.front() == "value";
        writer.line("values.push_back(" + (plain ? value : "{" + value + "}") + ");");
        writer.close("");
        writer.line(setter + "std::move(values));");
        writer.close("");
    }
}

void emit_field_array_validate(CppWriter& writer, const FormPlan& plan, const FormBinding& form) {
    for (const FieldArrayBinding& array : plan.arrays) {
        if (array.form_ordinal != form.ordinal) {
            continue;
        }
        writer.line("valid = this->" + array_member(array) + "->validate_all() && valid;");
        open_rows(writer, array);
        writer.line("tsr_row->tsr_reveal_errors();");
        close_rows(writer);
    }
}

void emit_field_array_focus(CppWriter& writer, const FormPlan& plan, const FormBinding& form) {
    bool declared = false;
    for (const FieldArrayBinding& array : plan.arrays) {
        if (array.form_ordinal != form.ordinal) {
            continue;
        }
        if (!declared) {
            writer.line("bool tsr_focused = !this->" + form.symbol + "report_.empty();");
            declared = true;
        }
        open_rows(writer, array);
        const std::string focus = "this->" + form.symbol + "focus_";
        writer.open("if (!tsr_focused && tsr_row->tsr_focus_invalid(" + focus + " != nullptr ? " +
                    focus + " : this->focus_manager_))");
        writer.line("tsr_focused = true;");
        writer.line("this->" + form.symbol + "report_ = " + escape_string(array.name) + ";");
        writer.close("");
        close_rows(writer);
    }
}

void emit_field_array_reset(CppWriter& writer, const FormPlan& plan, const FormBinding& form) {
    for (const FieldArrayBinding& array : plan.arrays) {
        if (array.form_ordinal == form.ordinal) {
            writer.line("this->" + array_member(array) + "->reset();");
        }
    }
}

} // namespace tessera::compiler::codegen::internal
