// SPDX-License-Identifier: MIT

// The `validators` and `required` props of a form-bound Field as rule data (form_binding.hpp,
// docs/specs/forms-and-validation-v1.md section 5.2). The library evaluates the rules; codegen only
// parses the strings into `FormRule` records and rejects what the forms model could not hold.

#include "form_binding.hpp"

#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

// The forms model caps rules per field (FormConfig::max_rules_per_field); the binding must not emit
// a configuration the model would silently truncate.
constexpr std::size_t kMaxGeneratedRules = 8;

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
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

std::optional<std::int64_t> signed_int(std::string_view text) {
    std::int64_t value = 0;
    const char* begin = text.data();
    const auto parsed = std::from_chars(begin, begin + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != begin + text.size()) {
        return std::nullopt;
    }
    return value;
}

std::optional<std::int64_t> non_negative_int(std::string_view text) {
    std::int64_t value = 0;
    const char* begin = text.data();
    const auto parsed = std::from_chars(begin, begin + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != begin + text.size() || value < 0) {
        return std::nullopt;
    }
    return value;
}

// A finite decimal bound: sign, digits, one point, an exponent (the shortest spelling of a large
// zod bound may use one). from_chars for double is missing from some of the libc++ targets.
std::optional<double> decimal(std::string_view text) {
    const std::string owned(text);
    if (owned.empty() || owned.find_first_not_of("+-.0123456789eE") != std::string::npos) {
        return std::nullopt;
    }
    char* end = nullptr;
    const double value = std::strtod(owned.c_str(), &end);
    if (end != owned.c_str() + owned.size() || !std::isfinite(value)) {
        return std::nullopt;
    }
    return value;
}

bool add_rule(FormFieldBinding& field, FormRule rule) {
    if (rule.kind == FormRule::Kind::Required) {
        for (const FormRule& existing : field.rules) {
            if (existing.kind == FormRule::Kind::Required) {
                return true;
            }
        }
    }
    field.rules.push_back(std::move(rule));
    return field.rules.size() <= kMaxGeneratedRules;
}

// One `validators` entry as data: `required`, `minLength:N`, `maxLength:N` or `pattern:GLOB`. The
// library evaluates the rule; codegen only encodes it.
bool parse_validator(std::string_view text, FormRule& rule, std::string& why) {
    if (text == "required") {
        rule.kind = FormRule::Kind::Required;
        return true;
    }
    // -1: prefix does not apply; 0: malformed bound; 1: applied. A malformed bound keeps its own
    // diagnostic instead of falling through to the generic "unknown rule" message.
    const auto with_number = [&](std::string_view prefix, FormRule::Kind kind) {
        if (text.rfind(prefix, 0) != 0) {
            return -1;
        }
        const std::optional<std::int64_t> bound = non_negative_int(text.substr(prefix.size()));
        if (!bound) {
            why = "`" + std::string(text) + "` needs a non-negative integer bound";
            return 0;
        }
        rule.kind = kind;
        rule.number = *bound;
        return 1;
    };
    const int minimum = with_number("minLength:", FormRule::Kind::MinLength);
    if (minimum >= 0) {
        return minimum == 1;
    }
    const int maximum = with_number("maxLength:", FormRule::Kind::MaxLength);
    if (maximum >= 0) {
        return maximum == 1;
    }
    const auto with_signed = [&](std::string_view prefix, FormRule::Kind kind) {
        if (text.rfind(prefix, 0) != 0) {
            return -1;
        }
        const std::optional<std::int64_t> bound = signed_int(text.substr(prefix.size()));
        if (!bound) {
            why = "`" + std::string(text) + "` needs an integer bound";
            return 0;
        }
        rule.kind = kind;
        rule.number = *bound;
        return 1;
    };
    for (const auto& [prefix, kind] :
         {std::pair<std::string_view, FormRule::Kind>{"numMin:", FormRule::Kind::NumMin},
          {"numMax:", FormRule::Kind::NumMax}}) {
        const int applied = with_signed(prefix, kind);
        if (applied >= 0) {
            return applied == 1;
        }
    }
    if (text == "decimal") {
        rule.kind = FormRule::Kind::Decimal;
        return true;
    }
    for (const std::string_view prefix : {"decMin:", "decMax:", "decGt:", "decLt:"}) {
        if (text.rfind(prefix, 0) != 0) {
            continue;
        }
        const std::optional<double> bound = decimal(text.substr(prefix.size()));
        if (!bound) {
            why = "`" + std::string(text) + "` needs a decimal bound";
            return false;
        }
        rule.kind = FormRule::Kind::Decimal;
        rule.open = prefix[3] != 'M';
        (prefix[3] == 'G' || prefix.substr(3, 2) == "Mi" ? rule.low : rule.high) = bound;
        return true;
    }
    if (text.rfind("oneOf:", 0) == 0) {
        std::string_view rest = text.substr(6);
        while (!rest.empty()) {
            const std::size_t bar = rest.find('|');
            rule.options.emplace_back(rest.substr(0, bar));
            rest = bar == std::string_view::npos ? std::string_view() : rest.substr(bar + 1);
        }
        if (rule.options.empty() || rule.options.size() > 32) {
            why = "`oneOf:` needs 1 to 32 values separated by `|`";
            return false;
        }
        rule.kind = FormRule::Kind::OneOf;
        return true;
    }
    if (text.rfind("equalTo:", 0) == 0) {
        if (text.size() == 8) {
            why = "`equalTo:` needs a field name";
            return false;
        }
        rule.kind = FormRule::Kind::EqualTo;
        rule.pattern = std::string(text.substr(8));
        return true;
    }
    if (text.rfind("pattern:", 0) == 0) {
        if (text.size() == 8) {
            why = "`pattern:` needs a glob after the colon";
            return false;
        }
        rule.kind = FormRule::Kind::Pattern;
        rule.pattern = std::string(text.substr(8));
        return true;
    }
    why =
        "`" + std::string(text) +
        "` is not a supported rule (required, minLength:N, maxLength:N, pattern:GLOB, numMin:N, "
        "numMax:N, oneOf:A|B, equalTo:FIELD, plus the modifiers optional, code:TEXT, message:TEXT)";
    return false;
}

} // namespace

bool parse_field_rules(const ir::Node& node, FormFieldBinding& field, std::string& error) {
    if (const ir::Expr* required = find_prop(node, "required")) {
        if (required->kind != ir::ExprKind::Literal) {
            return fail(error, "`required` of the form-bound Field `" + field.name +
                                   "` must be a literal bool (a dynamic rule is deferred)");
        }
        const auto* flag = std::get_if<bool>(&required->literal);
        if (flag == nullptr) {
            return fail(error, "`required` of the form-bound Field `" + field.name +
                                   "` must be a literal bool");
        }
        if (*flag && !add_rule(field, FormRule{FormRule::Kind::Required, 0, {}})) {
            return fail(error, "the form-bound Field `" + field.name + "` has more than " +
                                   std::to_string(kMaxGeneratedRules) + " rules");
        }
    }
    const ir::Expr* validators = find_prop(node, "validators");
    if (validators == nullptr) {
        return true;
    }
    if (validators->kind != ir::ExprKind::Array) {
        return fail(error, "`validators` of the form-bound Field `" + field.name +
                               "` must be a literal string array (a dynamic rule is deferred)");
    }
    bool optional_field = false;
    for (const ir::ExprPtr& item : validators->operands) {
        const std::optional<std::string_view> text = string_literal(item.get());
        if (!text) {
            return fail(error, "`validators` of the form-bound Field `" + field.name +
                                   "` must contain string literals only");
        }
        // Modifiers apply to the rule before them (`code:`, `message:`) or to the whole field
        // (`optional`: an empty value skips every rule except `required`).
        if (*text == "optional") {
            for (FormRule& existing : field.rules) {
                existing.skip_empty = existing.kind != FormRule::Kind::Required;
            }
            optional_field = true;
            continue;
        }
        if (text->rfind("message:", 0) == 0 || text->rfind("code:", 0) == 0) {
            const bool is_message = text->front() == 'm';
            if (field.rules.empty()) {
                return fail(error, "the form-bound Field `" + field.name + "`: `" +
                                       std::string(*text) + "` has no rule before it to modify");
            }
            (is_message ? field.rules.back().message : field.rules.back().code) =
                std::string(text->substr(is_message ? 8 : 5));
            continue;
        }
        FormRule rule;
        std::string why;
        if (!parse_validator(*text, rule, why)) {
            return fail(error, "the form-bound Field `" + field.name + "`: " + why);
        }
        rule.skip_empty = optional_field && rule.kind != FormRule::Kind::Required;
        if (!add_rule(field, std::move(rule))) {
            return fail(error, "the form-bound Field `" + field.name + "` has more than " +
                                   std::to_string(kMaxGeneratedRules) + " rules");
        }
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
