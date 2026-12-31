// SPDX-License-Identifier: MIT

// The controller rules of the generated form binding as data (forms v1 section 5.2): each
// `required`/`validators` entry becomes one `SyncRule` record handed to `add_rule()`; the forms
// library evaluates it, no rule code is generated.

#include "emit_forms.hpp"

#include <cstdint>
#include <string>

namespace tessera::compiler::codegen::internal {

void emit_form_rules(CppWriter& writer, const FormBinding& form, const FormFieldBinding& field) {
    const std::string id = form_field_member(form.ordinal, field.symbol, "id");
    for (const FormRule& rule : field.rules) {
        writer.line("if (" + id + " != tessera::ui::forms::kInvalidFieldId) {");
        ++writer.indent;
        writer.line("tessera::ui::forms::SyncRule rule;");
        switch (rule.kind) {
        case FormRule::Kind::Required:
            writer.line("rule.kind = tessera::ui::forms::RuleKind::Required;");
            break;
        case FormRule::Kind::MinLength:
            writer.line("rule.kind = tessera::ui::forms::RuleKind::MinLength;");
            writer.line("rule.minimum = " + std::to_string(rule.number) + ";");
            break;
        case FormRule::Kind::MaxLength:
            writer.line("rule.kind = tessera::ui::forms::RuleKind::MaxLength;");
            writer.line("rule.maximum = " + std::to_string(rule.number) + ";");
            break;
        case FormRule::Kind::Pattern:
            writer.line("rule.kind = tessera::ui::forms::RuleKind::Pattern;");
            writer.line("rule.pattern = " +
                        literal_text(ir::LiteralValue{std::string(rule.pattern)}) + ";");
            break;
        case FormRule::Kind::NumMin:
        case FormRule::Kind::NumMax: {
            const bool low = rule.kind == FormRule::Kind::NumMin;
            writer.line("rule.kind = tessera::ui::forms::RuleKind::NumericRange;");
            writer.line(std::string("rule.minimum = ") +
                        (low ? std::to_string(rule.number) + "LL" : "INT64_MIN") + ";");
            writer.line(std::string("rule.maximum = ") +
                        (low ? "INT64_MAX" : std::to_string(rule.number) + "LL") + ";");
            break;
        }
        case FormRule::Kind::Decimal:
            writer.line("rule.kind = tessera::ui::forms::RuleKind::DecimalRange;");
            if (rule.low) {
                writer.line("rule.low = " + literal_text(ir::LiteralValue{*rule.low}) + ";");
                if (rule.open) {
                    writer.line("rule.low_open = true;");
                }
            }
            if (rule.high) {
                writer.line("rule.high = " + literal_text(ir::LiteralValue{*rule.high}) + ";");
                if (rule.open) {
                    writer.line("rule.high_open = true;");
                }
            }
            break;
        case FormRule::Kind::OneOf:
            writer.line("rule.kind = tessera::ui::forms::RuleKind::OneOf;");
            for (const std::string& option : rule.options) {
                writer.line("rule.options.push_back(" + escape_string(option) + ");");
            }
            break;
        case FormRule::Kind::EqualTo: {
            writer.line("rule.kind = tessera::ui::forms::RuleKind::EqualTo;");
            for (const FormFieldBinding& other : form.fields) {
                if (other.name == rule.pattern) {
                    writer.line("rule.equal_to = " +
                                form_field_member(form.ordinal, other.symbol, "id") + ";");
                }
            }
            break;
        }
        }
        if (!rule.code.empty()) {
            writer.line("rule.code = " + escape_string(rule.code) + ";");
        }
        if (!rule.message.empty()) {
            writer.line("rule.message = " + escape_string(rule.message) + ";");
        }
        if (rule.skip_empty) {
            writer.line("rule.skip_empty = true;");
        }
        writer.line("this->" + form.symbol + "controller_->add_rule(" + id + ", rule);");
        --writer.indent;
        writer.line("}");
    }
}

} // namespace tessera::compiler::codegen::internal
