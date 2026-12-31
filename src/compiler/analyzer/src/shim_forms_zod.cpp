// SPDX-License-Identifier: MIT

// `z.object({...})` read as data (docs/specs/forms-and-validation-v1.md section 10.4). The subset
// mirrors the text importer of ADR-107 (`import_zod_schema`): the same methods, the same globs, the
// same honest losses; the difference is the output, which here is the `validators` encoding of a
// generated Field instead of runtime rule records. A dropped constraint is a Warning with the field
// path and a stable code, never a silent no-op.

#include "shim_forms.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

namespace tessera::compiler::jsx::shim::forms {
namespace {

constexpr std::string_view kCode = "TESSERA_FORMS_SCHEMA";
constexpr std::size_t kMaxDepth = 8;
constexpr std::size_t kMaxRules = 8;

struct Step {
    std::string method;
    const Expr* call = nullptr;
    [[nodiscard]] std::size_t arg_count() const {
        return call->operands.size() - 1;
    }
    [[nodiscard]] const Expr* arg(std::size_t index) const {
        return index + 1 < call->operands.size() ? call->operands[index + 1].get() : nullptr;
    }
};

struct Context {
    std::string_view z;
    DiagnosticSink& sink;
    Schema& out;
};

void warn(Context& context, const Expr& at, const std::string& path, const std::string& message) {
    context.sink.report(kCode, Severity::Warning,
                        "schema field `" + path + "`: " + message + "; the constraint is dropped",
                        at.span, "it is checked on the server only");
}

// `z.string().min(1).email()` as its base (`string`) and the method calls after it, in order.
bool flatten(const Expr& expr, std::string_view z, std::string& base, std::vector<Step>& steps,
             const Expr*& base_call) {
    const Expr* current = &expr;
    std::vector<Step> reversed;
    while (current->kind == ExprKind::Call && !current->operands.empty() && current->operands[0] &&
           current->operands[0]->kind == ExprKind::Member &&
           !current->operands[0]->operands.empty()) {
        const Expr& member = *current->operands[0];
        const Expr& object = *member.operands[0];
        // `z.coerce.number()`: a form's values are strings already, so coercion changes no rule.
        const bool coerced = object.kind == ExprKind::Member && object.text == "coerce" &&
                             !object.operands.empty() && object.operands[0] &&
                             object.operands[0]->kind == ExprKind::Identifier &&
                             object.operands[0]->text == z;
        if (coerced || (object.kind == ExprKind::Identifier && object.text == z)) {
            base = member.text;
            base_call = current;
            std::reverse(reversed.begin(), reversed.end());
            steps = std::move(reversed);
            return true;
        }
        reversed.push_back(Step{member.text, current});
        current = &object;
    }
    return false;
}

std::optional<std::int64_t> integer_of(const Expr* expr) {
    if (expr == nullptr) {
        return std::nullopt;
    }
    double value = 0;
    if (expr->kind == ExprKind::Number) {
        value = expr->number;
    } else if (expr->kind == ExprKind::Unary && expr->text == "-" && expr->operands.size() == 1 &&
               expr->operands[0] && expr->operands[0]->kind == ExprKind::Number) {
        value = -expr->operands[0]->number;
    } else {
        return std::nullopt;
    }
    if (std::floor(value) != value || std::abs(value) > 9.0e15) {
        return std::nullopt;
    }
    return static_cast<std::int64_t>(value);
}

std::optional<double> number_of(const Expr* expr) {
    double sign = 1;
    if (expr != nullptr && expr->kind == ExprKind::Unary && expr->text == "-" &&
        expr->operands.size() == 1) {
        sign = -1;
        expr = expr->operands[0].get();
    }
    if (expr == nullptr || expr->kind != ExprKind::Number || !std::isfinite(expr->number) ||
        std::abs(expr->number) > 9.0e15) {
        return std::nullopt;
    }
    return sign * expr->number;
}

// The message of a rule: a string argument, or `{ message: "..." }`.
std::string message_of(const Expr* arg) {
    if (arg == nullptr) {
        return {};
    }
    if (arg->kind == ExprKind::String) {
        return arg->text;
    }
    if (arg->kind == ExprKind::Object) {
        if (const Expr* value = property(*arg, "message");
            value && value->kind == ExprKind::String) {
            return value->text;
        }
    }
    return {};
}

struct Builder {
    Context& context;
    FieldSpec spec;
    const Expr* at = nullptr;

    void add(std::string rule, const std::string& message = {}) {
        if (spec.validators.size() >= kMaxRules) {
            warn(context, *at, spec.name, "more than 8 rules");
            return;
        }
        if (rule == "required" && spec.has_required) {
            return;
        }
        spec.has_required = spec.has_required || rule == "required";
        spec.validators.push_back(std::move(rule));
        if (!message.empty()) {
            spec.validators.push_back("message:" + message);
        }
    }
};

void string_rule(Builder& b, const Step& step) {
    const std::string& method = step.method;
    const std::string message = message_of(
        step.arg(method == "startsWith" || method == "endsWith" || method == "includes" ||
                         method == "min" || method == "max" || method == "length"
                     ? 1
                     : 0));
    const auto bound = integer_of(step.arg(0));
    if (method == "min" || method == "max" || method == "length") {
        if (!bound || *bound < 0) {
            warn(b.context, *step.call, b.spec.name,
                 "." + method + " needs a non-negative integer");
        } else if (method == "min" && *bound <= 1) {
            if (*bound == 1) {
                b.add("required", message);
            }
        } else if (method == "min") {
            b.add("minLength:" + std::to_string(*bound), message);
        } else if (method == "max") {
            b.add("maxLength:" + std::to_string(*bound), message);
        } else {
            b.add("minLength:" + std::to_string(*bound), message);
            b.add("maxLength:" + std::to_string(*bound), message);
        }
    } else if (method == "nonempty") {
        b.add("required", message_of(step.arg(0)));
    } else if (method == "email") {
        b.add("pattern:?*@?*.?*",
              message_of(step.arg(0)).empty() ? "Invalid email" : message_of(step.arg(0)));
    } else if (method == "url") {
        b.add("pattern:?*://?*",
              message_of(step.arg(0)).empty() ? "Invalid URL" : message_of(step.arg(0)));
    } else if (method == "uuid") {
        b.add("pattern:" + std::string(8, '?') + "-" + std::string(4, '?') + "-" +
                  std::string(4, '?') + "-" + std::string(4, '?') + "-" + std::string(12, '?'),
              message_of(step.arg(0)).empty() ? "Invalid UUID" : message_of(step.arg(0)));
    } else if (method == "startsWith" || method == "endsWith" || method == "includes") {
        const Expr* literal = step.arg(0);
        const bool plain = literal != nullptr && literal->kind == ExprKind::String &&
                           !literal->text.empty() &&
                           literal->text.find_first_of("*?") == std::string::npos;
        if (!plain) {
            warn(b.context, *step.call, b.spec.name,
                 "." + method + " needs a plain string without * or ?");
            return;
        }
        const std::string& text = literal->text;
        b.add("pattern:" + std::string(method == "startsWith" ? "" : "*") + text +
                  std::string(method == "endsWith" ? "" : "*"),
              message);
    } else if (method == "trim" || method == "toLowerCase" || method == "toUpperCase") {
        warn(b.context, *step.call, b.spec.name, "." + method + " transforms the value");
    } else {
        warn(b.context, *step.call, b.spec.name, "." + method + " is not in the supported subset");
    }
}

// One side of a `z.number()` range; `open` is `gt`/`lt` (and `positive`/`negative`).
struct Bound {
    std::optional<double> value;
    bool open = false;
    std::string message;
};

struct NumberChain {
    Bound low;
    Bound high;
    bool is_int = false;
};

void number_rule(Builder& b, const Step& step, NumberChain& chain) {
    const std::string& method = step.method;
    if (method == "int") {
        chain.is_int = true;
    } else if (method == "finite") {
        return; // a form value is finite already
    } else if (method == "min" || method == "max" || method == "gt" || method == "gte" ||
               method == "lt" || method == "lte") {
        const std::optional<double> bound = number_of(step.arg(0));
        if (!bound) {
            warn(b.context, *step.call, b.spec.name, "." + method + " needs a number bound");
            return;
        }
        const bool lower = method == "min" || method == "gt" || method == "gte";
        (lower ? chain.low : chain.high) =
            Bound{bound, method == "gt" || method == "lt", message_of(step.arg(1))};
    } else if (method == "positive" || method == "nonnegative") {
        chain.low = Bound{0.0, method == "positive", message_of(step.arg(0))};
    } else if (method == "negative" || method == "nonpositive") {
        chain.high = Bound{0.0, method == "negative", message_of(step.arg(0))};
    } else {
        warn(b.context, *step.call, b.spec.name, "." + method + " is not in the supported subset");
    }
}

std::string number_spelling(double value) {
    char buffer[32];
    const auto written = std::to_chars(buffer, buffer + sizeof(buffer), value);
    return std::string(buffer, written.ptr);
}

// After `.int()` a range is `numMin`/`numMax` (a fractional bound rounds inward); without it the
// field takes any decimal number.
void number_validators(Builder& b, const NumberChain& chain) {
    const Bound& low = chain.low;
    const Bound& high = chain.high;
    if (chain.is_int) {
        if (!low.value && !high.value) {
            b.add("numMin:-2147483648");
        }
        if (low.value) {
            const double edge = low.open ? std::floor(*low.value) + 1 : std::ceil(*low.value);
            b.add("numMin:" + std::to_string(static_cast<std::int64_t>(edge)), low.message);
        }
        if (high.value) {
            const double edge = high.open ? std::ceil(*high.value) - 1 : std::floor(*high.value);
            b.add("numMax:" + std::to_string(static_cast<std::int64_t>(edge)), high.message);
        }
        return;
    }
    if (!low.value && !high.value) {
        b.add("decimal");
    }
    if (low.value) {
        b.add((low.open ? "decGt:" : "decMin:") + number_spelling(*low.value), low.message);
    }
    if (high.value) {
        b.add((high.open ? "decLt:" : "decMax:") + number_spelling(*high.value), high.message);
    }
}

bool read_field(Context& context, const Expr& expr, const std::string& path, std::size_t depth);

void read_object(Context& context, const Expr& object, const std::string& prefix,
                 std::size_t depth) {
    if (depth > kMaxDepth) {
        context.sink.error(kCode, "schema objects nest deeper than 8 levels", object.span);
        return;
    }
    for (const ObjectProperty& member : object.properties) {
        if (!member.value) {
            continue;
        }
        read_field(context, *member.value, prefix.empty() ? member.key : prefix + "." + member.key,
                   depth);
    }
}

bool read_field(Context& context, const Expr& expr, const std::string& path, std::size_t depth) {
    std::string base;
    std::vector<Step> steps;
    const Expr* base_call = nullptr;
    if (!flatten(expr, context.z, base, steps, base_call)) {
        context.sink.error(kCode, "schema field `" + path + "` is not a `z.<type>()` chain",
                           expr.span, "write z.string(), z.number(), z.enum([...]) or z.boolean()");
        return false;
    }
    Builder b{context, {}, &expr};
    b.spec.name = path;
    if (base == "object") {
        const Expr* shape = base_call->operands.size() > 1 ? base_call->operands[1].get() : nullptr;
        if (shape == nullptr || shape->kind != ExprKind::Object) {
            context.sink.error(kCode, "z.object needs an object literal of fields", expr.span);
            return false;
        }
        read_object(context, *shape, path, depth + 1);
        return true;
    }
    NumberChain number;
    if (base == "number") {
        b.spec.numeric = true;
    } else if (base == "enum" || base == "literal") {
        const Expr* arg = base_call->operands.size() > 1 ? base_call->operands[1].get() : nullptr;
        std::string joined;
        std::size_t count = 0;
        const auto push = [&](const Expr& item) {
            if (const auto text = literal_text(item);
                text && text->find('|') == std::string::npos) {
                joined += (count++ == 0 ? "" : "|") + *text;
            }
        };
        if (base == "literal" && arg != nullptr) {
            push(*arg);
        } else if (arg != nullptr && arg->kind == ExprKind::Array) {
            for (const ExprPtr& item : arg->operands) {
                if (item) {
                    push(*item);
                }
            }
        }
        if (count == 0 || count > 32) {
            warn(context, expr, path, "z." + base + " needs 1 to 32 plain literals");
        } else {
            b.add("oneOf:" + joined);
        }
    } else if (base != "string" && base != "boolean") {
        warn(context, expr, path, "z." + base + " has no rule matrix form");
    }
    for (const Step& step : steps) {
        if (step.method == "optional" || step.method == "nullable" || step.method == "nullish") {
            b.spec.optional = true;
        } else if (step.method == "default") {
            b.spec.initial = step.arg(0) ? literal_text(*step.arg(0)) : std::nullopt;
            b.spec.optional = true;
        } else if (base == "string") {
            string_rule(b, step);
        } else if (base == "number") {
            number_rule(b, step, number);
        } else if (base != "enum" && base != "literal" && base != "boolean") {
            continue;
        } else {
            warn(context, *step.call, path, "." + step.method + " is not in the supported subset");
        }
    }
    if (base == "number") {
        b.spec.decimal = !number.is_int;
        number_validators(b, number);
    } else if (base == "boolean") {
        b.spec.boolean = true;
    }
    if (b.spec.optional) {
        // `optional` skips every rule but `required`, which an optional field never has.
        std::erase(b.spec.validators, std::string("required"));
        b.spec.validators.push_back("optional");
    }
    context.out.fields.push_back(std::move(b.spec));
    return true;
}

// `.refine((d) => d.a === d.b, { path: ["b"] })` on the object: `b` must equal `a`.
void read_refinement(Context& context, const Step& step) {
    const Expr* arrow = step.arg(0);
    const Expr* body = arrow != nullptr && arrow->kind == ExprKind::Arrow &&
                               arrow->params.size() == 1 && arrow->operands.size() == 1
                           ? arrow->operands[0].get()
                           : nullptr;
    const auto member_of = [&](const Expr* side) -> std::string {
        std::string path;
        while (side != nullptr && side->kind == ExprKind::Member && !side->operands.empty()) {
            path = path.empty() ? side->text : side->text + "." + path;
            side = side->operands[0].get();
        }
        return side != nullptr && side->kind == ExprKind::Identifier &&
                       side->text == arrow->params[0]
                   ? path
                   : std::string();
    };
    if (body == nullptr || body->kind != ExprKind::Binary || body->text != "===" ||
        body->operands.size() != 2) {
        context.sink.report(
            kCode, Severity::Warning,
            ".refine is not an `a === b` comparison of two fields; the constraint is "
            "dropped",
            step.call->span, "it is checked on the server only");
        return;
    }
    const std::string left = member_of(body->operands[0].get());
    const std::string right = member_of(body->operands[1].get());
    FieldSpec* a = context.out.find(left);
    FieldSpec* b = context.out.find(right);
    if (a == nullptr || b == nullptr) {
        context.sink.report(kCode, Severity::Warning,
                            ".refine compares a name that is not a field of the schema; the "
                            "constraint is dropped",
                            step.call->span, "it is checked on the server only");
        return;
    }
    // The comparison lands on the later field, or on the one `path` names.
    FieldSpec* target = b;
    FieldSpec* other = a;
    if (const Expr* options = step.arg(1)) {
        if (const Expr* path = property(*options, "path");
            path != nullptr && path->kind == ExprKind::Array && path->operands.size() == 1 &&
            path->operands[0] && path->operands[0]->kind == ExprKind::String &&
            path->operands[0]->text == left) {
            std::swap(target, other);
        }
    }
    target->validators.push_back("equalTo:" + other->name);
    if (const std::string message = message_of(step.arg(1)); !message.empty()) {
        target->validators.push_back("message:" + message);
    }
}

} // namespace

FieldSpec* Schema::find(std::string_view name) {
    for (FieldSpec& field : fields) {
        if (field.name == name) {
            return &field;
        }
    }
    return nullptr;
}

std::optional<std::string> literal_text(const Expr& expr) {
    switch (expr.kind) {
    case ExprKind::String:
        return expr.text;
    case ExprKind::Number:
        return expr.text;
    case ExprKind::Boolean:
        return std::string(expr.boolean ? "true" : "false");
    default:
        return std::nullopt;
    }
}

const Expr* property(const Expr& object, std::string_view key) {
    for (const ObjectProperty& member : object.properties) {
        if (member.key == key) {
            return member.value.get();
        }
    }
    return nullptr;
}

bool read_zod_schema(const Expr& init, std::string_view z_local, DiagnosticSink& sink,
                     Schema& out) {
    std::string base;
    std::vector<Step> steps;
    const Expr* base_call = nullptr;
    if (!flatten(init, z_local, base, steps, base_call) || base != "object") {
        return false;
    }
    Context context{z_local, sink, out};
    const Expr* shape = base_call->operands.size() > 1 ? base_call->operands[1].get() : nullptr;
    if (shape == nullptr || shape->kind != ExprKind::Object) {
        sink.error(kCode, "z.object needs an object literal of fields", init.span);
        return true;
    }
    read_object(context, *shape, {}, 0);
    for (const Step& step : steps) {
        if (step.method == "refine") {
            read_refinement(context, step);
        } else if (step.method != "strict" && step.method != "strip" &&
                   step.method != "passthrough") {
            sink.report(kCode, Severity::Warning,
                        "." + step.method +
                            " on the schema is not in the supported subset; the "
                            "constraint is dropped",
                        step.call->span, "it is checked on the server only");
        }
    }
    return true;
}

} // namespace tessera::compiler::jsx::shim::forms
