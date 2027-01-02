// SPDX-License-Identifier: MIT

// ADR-140 section 3.3 (#1798): lowering of the standard-library namespace static calls
// (`Math.*`, `Number.*`, `String.*`, `Array.*`, `Object.*`, `JSON.*`, `Date.*`, `Intl.*`), split
// from stdlib_lowering.cpp at the source-size limit.

#include "stdlib_lowering.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kUnsupported = "TESSERA_IR_UNSUPPORTED";
constexpr std::string_view kMalformed = "TESSERA_IR_MALFORMED";

constexpr std::pair<std::string_view, std::string_view> kMathMethods[] = {
    {"max", "mathMax"},      {"min", "mathMin"},       {"pow", "mathPow"},
    {"sqrt", "mathSqrt"},    {"cbrt", "mathCbrt"},     {"exp", "mathExp"},
    {"log", "mathLog"},      {"log2", "mathLog2"},     {"log10", "mathLog10"},
    {"sin", "mathSin"},      {"cos", "mathCos"},       {"tan", "mathTan"},
    {"asin", "mathAsin"},    {"acos", "mathAcos"},     {"acosh", "mathAcosh"},
    {"asinh", "mathAsinh"},  {"atanh", "mathAtanh"},   {"cosh", "mathCosh"},
    {"sinh", "mathSinh"},    {"tanh", "mathTanh"},     {"expm1", "mathExpm1"},
    {"log1p", "mathLog1p"},  {"fround", "mathFround"}, {"clz32", "mathClz32"},
    {"imul", "mathImul"},    {"atan", "mathAtan"},     {"atan2", "mathAtan2"},
    {"hypot", "mathHypot"},  {"trunc", "mathTrunc"},   {"sign", "mathSign"},
    {"random", "mathRandom"}};

constexpr std::pair<std::string_view, std::string_view> kNumberStatics[] = {
    {"isFinite", "numberIsFinite"},   {"isNaN", "numberIsNaN"},
    {"isInteger", "numberIsInteger"}, {"isSafeInteger", "numberIsSafeInteger"},
    {"parseInt", "numberParseInt"},   {"parseFloat", "numberParseFloat"}};

template<std::size_t N>
std::optional<std::string> lookup(const std::pair<std::string_view, std::string_view> (&table)[N],
                                  std::string_view key) {
    for (const auto& [name, target] : table) {
        if (name == key) {
            return std::string(target);
        }
    }
    return std::nullopt;
}

bool has_spread_argument(const jsx::Expr& call) {
    for (std::size_t i = 1; i < call.operands.size(); ++i) {
        if (call.operands[i] && call.operands[i]->kind == jsx::ExprKind::Spread) {
            return true;
        }
    }
    return false;
}

std::optional<std::vector<ir::ExprPtr>> lower_arguments(LoweringState& state, const jsx::Expr& call,
                                                        std::size_t first = 1) {
    // The call's operands are [callee, arg...]; `first` skips the callee.
    std::vector<ir::ExprPtr> args;
    for (std::size_t i = first; i < call.operands.size(); ++i) {
        if (!call.operands[i]) {
            fail(state, kMalformed, "a call argument is missing", call.span);
            return std::nullopt;
        }
        ir::ExprPtr arg = lower_expr(state, *call.operands[i]);
        if (!arg) {
            return std::nullopt;
        }
        args.push_back(std::move(arg));
    }
    return args;
}

ir::ExprPtr make_ir_call(std::string name, std::vector<ir::ExprPtr> args) {
    return ir::make_call(std::move(name), std::move(args));
}

} // namespace

std::optional<ir::ExprPtr> lower_math_rounding(LoweringState& state, const jsx::Expr& call,
                                               const std::string& method) {
    if (method != "abs" && method != "floor" && method != "ceil" && method != "round") {
        return std::nullopt;
    }
    if (call.operands.size() != 2 || has_spread_argument(call)) {
        fail(state, kUnsupported, "`Math." + method + "` takes exactly one argument", call.span);
        return ir::ExprPtr{};
    }
    auto args = lower_arguments(state, call);
    if (!args) {
        return ir::ExprPtr{};
    }
    // JS rounds a half toward +infinity (`Math.round(-2.5)` is -2); `round` rounds it away from
    // zero, so `Math.round(x)` is `floor(x + 0.5)`.
    if (method == "abs") {
        return make_ir_call(method, std::move(*args));
    }
    if (method == "round") {
        args->front() = ir::make_binary("+", std::move(args->front()), ir::make_literal(0.5));
    }
    // A whole number in source is an `int` (a state, a list index), while `std::floor` returns a
    // floating value: convert here, so generated code never narrows implicitly (MSVC C4244).
    std::vector<ir::ExprPtr> whole;
    whole.push_back(make_ir_call(method == "ceil" ? "ceil" : "floor", std::move(*args)));
    return make_ir_call("toInt", std::move(whole));
}

std::optional<ir::ExprPtr> lower_namespace_static(LoweringState& state, const jsx::Expr& call,
                                                  const std::string& ns,
                                                  const std::string& method) {
    if (ns == "Math") {
        if (std::optional<ir::ExprPtr> rounded = lower_math_rounding(state, call, method)) {
            return rounded;
        }
        auto target = lookup(kMathMethods, method);
        if (!target) {
            fail(state, kUnsupported, "`Math." + method + "` is not a supported Math function",
                 call.span);
            return ir::ExprPtr{};
        }
        if (has_spread_argument(call)) {
            return std::nullopt; // the existing extremum lowering owns Math.max(...list)
        }
        auto args = lower_arguments(state, call);
        if (!args) {
            return ir::ExprPtr{};
        }
        return make_ir_call(*target, std::move(*args));
    }
    if (ns == "Number") {
        auto target = lookup(kNumberStatics, method);
        if (!target) {
            fail(state, kUnsupported, "`Number." + method + "` is not a supported Number function",
                 call.span);
            return ir::ExprPtr{};
        }
        auto args = lower_arguments(state, call);
        if (!args) {
            return ir::ExprPtr{};
        }
        return make_ir_call(*target, std::move(*args));
    }
    if (ns == "String") {
        if (method == "fromCharCode") {
            auto args = lower_arguments(state, call);
            if (!args) {
                return ir::ExprPtr{};
            }
            return make_ir_call("stringFromCharCode", std::move(*args));
        }
        fail(state, kUnsupported, "`String." + method + "` is not a supported String function",
             call.span);
        return ir::ExprPtr{};
    }
    if (ns == "Array") {
        if (method == "isArray") {
            return std::nullopt;
        }
        if (method == "from") {
            auto args = lower_arguments(state, call);
            if (!args) {
                return ir::ExprPtr{};
            }
            return make_ir_call("arrayFrom", std::move(*args));
        }
        if (method == "of") {
            auto args = lower_arguments(state, call);
            if (!args) {
                return ir::ExprPtr{};
            }
            return ir::make_array(std::move(*args));
        }
        fail(state, kUnsupported, "`Array." + method + "` is not a supported Array function",
             call.span);
        return ir::ExprPtr{};
    }
    if (ns == "Object") {
        if (method == "keys" || method == "values") {
            return std::nullopt; // mapKeys/mapValues (map_lowering.cpp) cover records/objects too
        }
        const std::string target = method == "entries"       ? "objectEntries"
                                   : method == "fromEntries" ? "objectFromEntries"
                                                             : "";
        if (target.empty()) {
            fail(state, kUnsupported, "`Object." + method + "` is not a supported Object function",
                 call.span);
            return ir::ExprPtr{};
        }
        auto args = lower_arguments(state, call);
        if (!args) {
            return ir::ExprPtr{};
        }
        return make_ir_call(target, std::move(*args));
    }
    if (ns == "JSON") {
        const std::string target = method == "parse"       ? "jsonParse"
                                   : method == "stringify" ? "jsonStringify"
                                                           : "";
        if (target.empty()) {
            fail(state, kUnsupported, "`JSON." + method + "` is not a supported JSON function",
                 call.span);
            return ir::ExprPtr{};
        }
        auto args = lower_arguments(state, call);
        if (!args) {
            return ir::ExprPtr{};
        }
        return make_ir_call(target, std::move(*args));
    }
    if (ns == "Date") {
        const std::string target = method == "now"     ? "dateNow"
                                   : method == "parse" ? "dateParse"
                                   : method == "UTC"   ? "dateUtc"
                                                       : "";
        if (target.empty()) {
            fail(state, kUnsupported, "`Date." + method + "` is not a supported Date function",
                 call.span);
            return ir::ExprPtr{};
        }
        auto args = lower_arguments(state, call);
        if (!args) {
            return ir::ExprPtr{};
        }
        return make_ir_call(target, std::move(*args));
    }
    if (ns == "Intl") {
        if (method == "NumberFormat" || method == "DateTimeFormat") {
            fail(state, kUnsupported,
                 "an `Intl` formatter is written as `new Intl." + method +
                     "(...).format(value)` in one call",
                 call.span, "write `new Intl." + method + "(\"en-US\").format(value)`");
            return ir::ExprPtr{};
        }
        fail(state, kUnsupported, "`Intl." + method + "` is not a supported Intl function",
             call.span);
        return ir::ExprPtr{};
    }
    return std::nullopt;
}

// An interpreted-tier object literal: each spread merges at its source position, and each run of
// written properties between spreads is one `objectOf`, so later keys win while keeping their
// first position.
ir::ExprPtr lower_stdlib_object(LoweringState& state, const jsx::Expr& object) {
    const bool has_spread = object.spread_base != nullptr || !object.spread_parts.empty();
    std::vector<ir::ExprPtr> pairs;
    std::vector<ir::ExprPtr> parts;

    auto stage_property = [&](std::size_t index) -> bool {
        const jsx::ObjectProperty& property = object.properties[index];
        const jsx::Expr* key_expr =
            index < object.computed_keys.size() ? object.computed_keys[index].get() : nullptr;
        ir::ExprPtr key =
            key_expr != nullptr ? lower_expr(state, *key_expr) : ir::make_literal(property.key);
        if (!key) {
            return false;
        }
        if (!property.value) {
            fail(state, kMalformed, "an object entry has no value", object.span);
            return false;
        }
        ir::ExprPtr value = lower_expr(state, *property.value);
        if (!value) {
            return false;
        }
        pairs.push_back(std::move(key));
        pairs.push_back(std::move(value));
        return true;
    };
    auto flush = [&] {
        if (!pairs.empty()) {
            parts.push_back(make_ir_call("objectOf", std::move(pairs)));
            pairs.clear();
        }
    };
    auto stage_spread = [&](const jsx::Expr& source) -> bool {
        ir::ExprPtr lowered = lower_expr(state, source);
        if (!lowered) {
            return false;
        }
        flush();
        parts.push_back(std::move(lowered));
        return true;
    };

    if (!has_spread) {
        for (std::size_t i = 0; i < object.properties.size(); ++i) {
            if (!stage_property(i)) {
                return nullptr;
            }
        }
        return make_ir_call("objectOf", std::move(pairs));
    }

    bool base_staged = false;
    std::size_t next_part = 0;
    for (std::size_t i = 0; i <= object.properties.size(); ++i) {
        // `spread_base` is always the first spread, so it precedes any part at the same position.
        if (!base_staged && object.spread_base && object.spread_base_position == i) {
            base_staged = true;
            if (!stage_spread(*object.spread_base)) {
                return nullptr;
            }
        }
        while (next_part < object.spread_parts.size() &&
               next_part < object.spread_positions.size() &&
               object.spread_positions[next_part] == i) {
            const jsx::ExprPtr& part = object.spread_parts[next_part];
            ++next_part;
            if (!part) {
                fail(state, kMalformed, "an object spread has no source", object.span);
                return nullptr;
            }
            if (!stage_spread(*part)) {
                return nullptr;
            }
        }
        if (i == object.properties.size()) {
            break;
        }
        if (!stage_property(i)) {
            return nullptr;
        }
    }
    flush();
    return make_ir_call("objectMerge", std::move(parts));
}

} // namespace tessera::compiler::lowering::internal
