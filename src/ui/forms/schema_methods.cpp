// SPDX-License-Identifier: MIT

#include "form_rules.hpp"
#include "schema_internal.hpp"
#include "schema_pending.hpp"

#include <cmath>
#include <limits>

namespace tessera::ui::forms::detail {

using Severity = SchemaDiagnosticSeverity;

static void diag(Diags& out, Severity severity, std::string path, std::string code,
                 std::string message) {
    out.push_back({severity, std::move(path), std::move(code), std::move(message)});
}

static bool apply_string_method(Diags& out, Pending& p, const std::string& method,
                                const std::vector<Arg>& args, const std::string& path);
static void apply_number_method(Diags& out, Pending& p, const std::string& method,
                                const std::vector<Arg>& args, const std::string& path);

void start_primitive(Diags& out, Pending& p, const std::string& name,
                     const std::vector<Arg>& args) {
    p.field.initial = FormValue::from_string({});
    if (name == "string") {
        p.base = Base::String;
    } else if (name == "number") {
        p.base = Base::Number;
        p.field.numeric = true;
    } else if (name == "boolean") {
        p.base = Base::Bool;
        p.field.initial = FormValue::from_bool(false);
    } else if (name == "enum" && !args.empty() && args[0].kind == ArgKind::Strings) {
        p.base = Base::Enum;
        p.enum_values = args[0].list;
        if (p.enum_values.size() > kMaxEnumValues) {
            p.enum_values.resize(kMaxEnumValues);
            diag(out, Severity::Warning, p.field.name, "rule_cap", "enum values capped at 32");
        }
    } else if (name == "literal" && !args.empty() && args[0].kind == ArgKind::Bool) {
        p.base = Base::Bool;
        p.field.initial = FormValue::from_bool(false);
        if (args[0].boolean) {
            SyncRule required;
            required.kind = RuleKind::Required;
            p.recipes.push_back({required, {}, {}, false});
        }
    } else if (name == "literal" && !args.empty() && args[0].kind == ArgKind::String) {
        p.base = Base::Enum;
        p.enum_values = {args[0].text};
    } else {
        p.base = Base::Skipped;
        diag(out, Severity::Warning, p.field.name, "unsupported_base",
             "z." + name + " is not in the supported subset; the field was skipped");
    }
}

static void number_bound(Diags& out, Pending& p, const std::string& method, const std::string& path,
                         const std::vector<Arg>& args) {
    if (args.empty() || args[0].kind != ArgKind::Number) {
        diag(out, Severity::Warning, path, "non_integer_bound", "." + method + " needs a number");
        return;
    }
    const double value = args[0].number;
    if (!std::isfinite(value) || std::fabs(value) > 9.0e15) {
        diag(out, Severity::Warning, path, "non_integer_bound",
             "." + method + " bound is too large for the rule matrix");
        return;
    }
    if (args.size() > 1 && !args[1].text.empty()) {
        p.num_message = args[1].text;
    }
    if (method == "min" || method == "gte" || method == "gt") {
        p.num_min = value;
        p.num_min_open = method == "gt";
    } else {
        p.num_max = value;
        p.num_max_open = method == "lt";
    }
}

static void length_bound(Diags& out, Pending& p, const std::string& method, const std::string& path,
                         const std::vector<Arg>& args) {
    if (args.empty() || args[0].kind != ArgKind::Number || args[0].number < 0 ||
        std::floor(args[0].number) != args[0].number) {
        diag(out, Severity::Warning, path, "non_integer_bound", "." + method + " needs a count");
        return;
    }
    const auto bound = static_cast<std::int64_t>(args[0].number);
    std::string message = args.size() > 1 ? args[1].text : std::string();
    if (p.base == Base::Array) {
        if (method == "min" || method == "nonempty" || method == "length") {
            p.array.min_rows = static_cast<std::size_t>(method == "nonempty" ? 1 : bound);
        }
        if (method == "max" || method == "length") {
            p.array.max_rows = static_cast<std::size_t>(bound);
        }
        return;
    }
    if (method == "min" || method == "length") {
        SyncRule rule;
        if (bound == 1 && method == "min") {
            rule.kind = RuleKind::Required;
            p.recipes.push_back({rule, {}, message, true});
        } else {
            rule.kind = RuleKind::MinLength;
            rule.minimum = bound;
            p.recipes.push_back({rule, {}, message, false});
        }
    }
    if (method == "max" || method == "length") {
        SyncRule rule;
        rule.kind = RuleKind::MaxLength;
        rule.maximum = bound;
        p.recipes.push_back({rule, {}, message, false});
    }
}

static void pattern_rule(Diags& out, Pending& p, const std::string& path, const std::string& glob,
                         std::string code, std::string message) {
    if (glob.size() > FormConfig{}.max_pattern_bytes) {
        diag(out, Severity::Warning, path, "pattern_too_long", "pattern exceeds the rule cap");
        return;
    }
    SyncRule rule;
    rule.kind = RuleKind::Pattern;
    rule.pattern = glob;
    p.recipes.push_back({rule, std::move(code), std::move(message), false});
}

void apply_method(Diags& out, Pending& p, const std::string& method, const std::vector<Arg>& args,
                  const std::string& path) {
    if (method == "optional" || method == "nullish" || method == "nullable") {
        p.field.optional = true;
        return;
    }
    if (method == "default") {
        if (!args.empty() && p.base == Base::String && args[0].kind == ArgKind::String) {
            p.field.initial = FormValue::from_string(args[0].text);
        } else if (!args.empty() && p.base == Base::Number && args[0].kind == ArgKind::Number) {
            p.field.initial =
                FormValue::from_string(std::to_string(static_cast<std::int64_t>(args[0].number)));
        } else if (!args.empty() && p.base == Base::Bool && args[0].kind == ArgKind::Bool) {
            p.field.initial = FormValue::from_bool(args[0].boolean);
        } else if (!args.empty() && p.base == Base::Enum && args[0].kind == ArgKind::String) {
            p.field.initial = FormValue::from_string(args[0].text);
        }
        return;
    }
    if (method == "describe" || method == "trim" || method == "toLowerCase" ||
        method == "toUpperCase" || method == "finite" || method == "safe" || method == "strict" ||
        method == "passthrough" || method == "strip" || method == "brand" || method == "readonly") {
        return;
    }
    if (p.base == Base::Skipped) {
        return; // the base already reported; do not repeat per method
    }
    if (p.base == Base::Number) {
        apply_number_method(out, p, method, args, path);
        return;
    }
    if (p.base == Base::String || p.base == Base::Array) {
        if (apply_string_method(out, p, method, args, path)) {
            return;
        }
    }
    diag(out, Severity::Warning, path, "unsupported_method",
         "." + method + " is not in the supported subset; the constraint is dropped");
}

static bool apply_string_method(Diags& out, Pending& p, const std::string& method,
                                const std::vector<Arg>& args, const std::string& path) {
    if (method == "min" || method == "max" || method == "length") {
        length_bound(out, p, method, path, args);
        return true;
    }
    if (method == "nonempty") {
        if (p.base == Base::Array) {
            p.array.min_rows = 1;
        } else {
            SyncRule rule;
            rule.kind = RuleKind::Required;
            p.recipes.push_back({rule, {}, args.empty() ? std::string() : args[0].text, true});
        }
        return true;
    }
    if (p.base != Base::String) {
        return false;
    }
    const std::string message = args.size() > 1 ? args[1].text : std::string();
    const std::string first_message =
        !args.empty() && args[0].kind == ArgKind::Object
            ? args[0].text
            : (!args.empty() && args[0].kind == ArgKind::String ? args[0].text : std::string());
    if (method == "email") {
        pattern_rule(out, p, path, "?*@?*.?*", "email",
                     first_message.empty() ? "Invalid email" : first_message);
    } else if (method == "url") {
        pattern_rule(out, p, path, "?*://?*", "url",
                     first_message.empty() ? "Invalid URL" : first_message);
    } else if (method == "uuid") {
        pattern_rule(out, p, path,
                     "????????"
                     "-????"
                     "-????"
                     "-????"
                     "-????????????",
                     "uuid", first_message.empty() ? "Invalid UUID" : first_message);
    } else if (method == "regex") {
        if (args.empty() || args[0].kind != ArgKind::Regex) {
            return false;
        }
        auto glob = detail::regex_to_glob(args[0].text, args[0].flags);
        if (!glob.has_value()) {
            diag(out, Severity::Warning, path, "unsupported_regex",
                 "/" + args[0].text + "/ needs more than the glob subset; the rule is dropped");
        } else {
            pattern_rule(out, p, path, *glob, {}, message);
        }
    } else if (method == "startsWith" || method == "endsWith" || method == "includes") {
        if (args.empty() || args[0].kind != ArgKind::String ||
            detail::has_glob_meta(args[0].text) || args[0].text.empty()) {
            diag(out, Severity::Warning, path, "unsupported_method",
                 "." + method + " needs a plain string without * or ?");
        } else {
            const std::string& lit = args[0].text;
            pattern_rule(out, p, path,
                         method == "startsWith" ? lit + "*"
                         : method == "endsWith" ? "*" + lit
                                                : "*" + lit + "*",
                         {}, message);
        }
    } else {
        return false;
    }
    return true;
}

static void apply_number_method(Diags& out, Pending& p, const std::string& method,
                                const std::vector<Arg>& args, const std::string& path) {
    if (method == "int") {
        p.numeric_int = true;
    } else if (method == "min" || method == "max" || method == "gt" || method == "gte" ||
               method == "lt" || method == "lte") {
        number_bound(out, p, method, path, args);
    } else if (method == "positive") {
        p.num_min = 0;
        p.num_min_open = true;
    } else if (method == "nonnegative") {
        p.num_min = 0;
        p.num_min_open = false;
    } else if (method == "negative") {
        p.num_max = 0;
        p.num_max_open = true;
    } else if (method == "nonpositive") {
        p.num_max = 0;
        p.num_max_open = false;
    } else {
        diag(out, Severity::Warning, path, "unsupported_method",
             "." + method + " is not in the supported subset; the constraint is dropped");
    }
}

// The rule of a `z.number()` chain: an integer range after `.int()` (a fractional bound rounds
// inward), else a decimal one.
static SyncRule number_range(const Pending& p) {
    SyncRule rule;
    if (p.numeric_int) {
        rule.kind = RuleKind::NumericRange;
        rule.minimum = std::numeric_limits<std::int64_t>::min();
        rule.maximum = std::numeric_limits<std::int64_t>::max();
        if (p.num_min) {
            rule.minimum = static_cast<std::int64_t>(p.num_min_open ? std::floor(*p.num_min) + 1.0
                                                                    : std::ceil(*p.num_min));
        }
        if (p.num_max) {
            rule.maximum = static_cast<std::int64_t>(p.num_max_open ? std::ceil(*p.num_max) - 1.0
                                                                    : std::floor(*p.num_max));
        }
        return rule;
    }
    rule.kind = RuleKind::DecimalRange;
    rule.low = p.num_min.value_or(rule.low);
    rule.high = p.num_max.value_or(rule.high);
    rule.low_open = p.num_min && p.num_min_open;
    rule.high_open = p.num_max && p.num_max_open;
    return rule;
}

void finalize(Diags& out, Pending& p, const std::string& path, std::vector<SchemaField>* fields,
              std::vector<SchemaArray>* arrays) {
    if (p.base == Base::Object || p.base == Base::Skipped) {
        return;
    }
    if (p.base == Base::Array) {
        p.array.name = path.empty() ? "value" : path;
        arrays->push_back(std::move(p.array));
        return;
    }
    SchemaField field = std::move(p.field);
    const bool optional = field.optional;
    if (p.base == Base::Number) {
        SyncRule rule = number_range(p);
        p.recipes.push_back({rule, {}, p.num_message, false});
    } else if (p.base == Base::Enum) {
        p.recipes.push_back(
            {detail::one_of_rule(std::move(p.enum_values), optional, {}), {}, {}, false});
    }
    for (RuleRecipe& recipe : p.recipes) {
        if (optional && recipe.skip_if_optional_only) {
            continue;
        }
        const bool skip = optional && recipe.rule.kind != RuleKind::Custom;
        if (field.rules.size() >= FormConfig{}.max_rules_per_field) {
            diag(out, Severity::Warning, path, "rule_cap",
                 "more than 8 rules; extra rules dropped");
            break;
        }
        field.rules.push_back(detail::wrap_rule(std::move(recipe.rule), skip,
                                                std::move(recipe.code), std::move(recipe.message)));
    }
    fields->push_back(std::move(field));
}

} // namespace tessera::ui::forms::detail
