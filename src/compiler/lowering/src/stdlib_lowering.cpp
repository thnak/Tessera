// SPDX-License-Identifier: MIT

// ADR-140 section 3.3 (#1798): lowering of the interpreter standard-library surface. The
// compiled/common forms (filter, slice, sort, string methods, Object.keys/values, Math.max/min,
// Array.isArray) keep their existing lowering; this file adds the dynamic namespaces and methods
// of the interpreted tier and the canonical call shapes evaluated by stdlib_*.cpp.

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

constexpr std::string_view kStdlibNames[] = {"arrayJoin",
                                             "valueAt",
                                             "valueIndexOf",
                                             "valueLastIndexOf",
                                             "valueConcat",
                                             "arrayFlat",
                                             "arrayReversed",
                                             "arrayToSpliced",
                                             "arrayWith",
                                             "arrayPush",
                                             "indexGet",
                                             "arrayMap",
                                             "arrayFilter",
                                             "arrayFind",
                                             "arrayFindIndex",
                                             "arrayFindLast",
                                             "arrayFindLastIndex",
                                             "arraySome",
                                             "arrayEvery",
                                             "arrayForEach",
                                             "arrayReduce",
                                             "arrayReduceRight",
                                             "arrayFlatMap",
                                             "arraySort",
                                             "arraySlice",
                                             "arrayFrom",
                                             "stringCharAt",
                                             "stringCharCodeAt",
                                             "stringFromCharCode",
                                             "stringPadStart",
                                             "stringPadEnd",
                                             "stringRepeat",
                                             "stringSubstring",
                                             "stringTrimStart",
                                             "stringTrimEnd",
                                             "stringSplit",
                                             "stringReplace",
                                             "stringReplaceAll",
                                             "stringFrom",
                                             "numberFrom",
                                             "numberParseInt",
                                             "numberParseFloat",
                                             "numberToString",
                                             "mathMax",
                                             "mathMin",
                                             "mathPow",
                                             "mathSqrt",
                                             "mathCbrt",
                                             "mathExp",
                                             "mathLog",
                                             "mathLog2",
                                             "mathLog10",
                                             "mathSin",
                                             "mathCos",
                                             "mathTan",
                                             "mathAsin",
                                             "mathAcos",
                                             "mathAtan",
                                             "mathAtan2",
                                             "mathHypot",
                                             "mathTrunc",
                                             "mathSign",
                                             "mathPi",
                                             "mathE",
                                             "mathLn2",
                                             "mathLn10",
                                             "mathLog2e",
                                             "mathLog10e",
                                             "mathSqrt1_2",
                                             "mathSqrt2",
                                             "mathRandom",
                                             "numberIsFinite",
                                             "numberIsNaN",
                                             "numberIsInteger",
                                             "numberIsSafeInteger",
                                             "numberMaxSafeInteger",
                                             "numberMinSafeInteger",
                                             "numberEpsilon",
                                             "numberMaxValue",
                                             "numberMinValue",
                                             "numberPositiveInfinity",
                                             "numberNegativeInfinity",
                                             "numberNaN",
                                             "objectOf",
                                             "objectMerge",
                                             "objectEntries",
                                             "objectFromEntries",
                                             "jsonParse",
                                             "jsonStringify",
                                             "dateNow",
                                             "dateFromMillis",
                                             "dateFromString",
                                             "dateFromFields",
                                             "dateUtc",
                                             "dateParse",
                                             "dateGetTime",
                                             "dateGetUTCFullYear",
                                             "dateGetUTCMonth",
                                             "dateGetUTCDate",
                                             "dateGetUTCDay",
                                             "dateGetUTCHours",
                                             "dateGetUTCMinutes",
                                             "dateGetUTCSeconds",
                                             "dateGetUTCMilliseconds",
                                             "dateToISOString",
                                             "dateToJSON",
                                             "dateGetTimezoneOffset",
                                             "intlFormatNumber",
                                             "intlFormatDate"};

constexpr std::pair<std::string_view, std::string_view> kMathMethods[] = {
    {"max", "mathMax"},     {"min", "mathMin"},      {"abs", "abs"},
    {"floor", "floor"},     {"ceil", "ceil"},        {"round", "round"},
    {"pow", "mathPow"},     {"sqrt", "mathSqrt"},    {"cbrt", "mathCbrt"},
    {"exp", "mathExp"},     {"log", "mathLog"},      {"log2", "mathLog2"},
    {"log10", "mathLog10"}, {"sin", "mathSin"},      {"cos", "mathCos"},
    {"tan", "mathTan"},     {"asin", "mathAsin"},    {"acos", "mathAcos"},
    {"acosh", "mathAcosh"}, {"asinh", "mathAsinh"},  {"atanh", "mathAtanh"},
    {"cosh", "mathCosh"},   {"sinh", "mathSinh"},    {"tanh", "mathTanh"},
    {"expm1", "mathExpm1"}, {"log1p", "mathLog1p"},  {"fround", "mathFround"},
    {"clz32", "mathClz32"}, {"imul", "mathImul"},    {"atan", "mathAtan"},
    {"atan2", "mathAtan2"}, {"hypot", "mathHypot"},  {"trunc", "mathTrunc"},
    {"sign", "mathSign"},   {"random", "mathRandom"}};

constexpr std::pair<std::string_view, std::string_view> kNumberStatics[] = {
    {"isFinite", "numberIsFinite"},   {"isNaN", "numberIsNaN"},
    {"isInteger", "numberIsInteger"}, {"isSafeInteger", "numberIsSafeInteger"},
    {"parseInt", "numberParseInt"},   {"parseFloat", "numberParseFloat"}};

constexpr std::pair<std::string_view, std::string_view> kArrayMethods[] = {
    {"map", "arrayMap"},
    {"filter", "arrayFilter"},
    {"reduce", "arrayReduce"},
    {"findIndex", "arrayFindIndex"},
    {"sort", "arraySort"},
    {"toSorted", "arraySort"},
    {"slice", "arraySlice"},
    {"find", "arrayFind"},
    {"some", "arraySome"},
    {"every", "arrayEvery"},
    {"flatMap", "arrayFlatMap"},
    {"join", "arrayJoin"},
    {"push", "arrayPush"},
    {"at", "valueAt"},
    {"indexOf", "valueIndexOf"},
    {"lastIndexOf", "valueLastIndexOf"},
    {"concat", "valueConcat"},
    {"flat", "arrayFlat"},
    {"toReversed", "arrayReversed"},
    {"toSpliced", "arrayToSpliced"},
    {"with", "arrayWith"},
    {"charAt", "stringCharAt"},
    {"charCodeAt", "stringCharCodeAt"},
    {"padStart", "stringPadStart"},
    {"padEnd", "stringPadEnd"},
    {"repeat", "stringRepeat"},
    {"substring", "stringSubstring"},
    {"trimStart", "stringTrimStart"},
    {"trimEnd", "stringTrimEnd"},
    {"split", "stringSplit"},
    {"replace", "stringReplace"},
    {"replaceAll", "stringReplaceAll"},
    {"localeCompare", "compare"},
    {"codePointAt", "stringCharCodeAt"},
    {"forEach", "arrayForEach"},
    {"findLast", "arrayFindLast"},
    {"findLastIndex", "arrayFindLastIndex"},
    {"reduceRight", "arrayReduceRight"}};

constexpr std::pair<std::string_view, std::string_view> kDateMethods[] = {
    {"getTime", "dateGetTime"},
    {"getUTCFullYear", "dateGetUTCFullYear"},
    {"getUTCMonth", "dateGetUTCMonth"},
    {"getUTCDate", "dateGetUTCDate"},
    {"getUTCDay", "dateGetUTCDay"},
    {"getUTCHours", "dateGetUTCHours"},
    {"getUTCMinutes", "dateGetUTCMinutes"},
    {"getUTCSeconds", "dateGetUTCSeconds"},
    {"getUTCMilliseconds", "dateGetUTCMilliseconds"},
    {"toISOString", "dateToISOString"},
    {"toJSON", "dateToJSON"},
    {"getTimezoneOffset", "dateGetTimezoneOffset"}};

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

bool is_namespace(const jsx::Expr& receiver, std::string_view name) {
    return receiver.kind == jsx::ExprKind::Identifier && receiver.text == name;
}

std::optional<ir::ExprPtr> lower_namespace_static(LoweringState& state, const jsx::Expr& call,
                                                  const std::string& ns,
                                                  const std::string& method) {
    if (ns == "Math") {
        auto target = lookup(kMathMethods, method);
        if (!target) {
            if (method == "max" || method == "min" || method == "abs" || method == "floor" ||
                method == "ceil" || method == "round") {
                // Common names: the existing lowering handles these (Math.max/min extrema).
            }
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

// `new Intl.NumberFormat(locale?, options?).format(value)` and the DateTimeFormat form.
std::optional<ir::ExprPtr> lower_intl_format(LoweringState& state, const jsx::Expr& call,
                                             const jsx::Expr& receiver) {
    if (receiver.kind != jsx::ExprKind::Call || receiver.operands.empty() ||
        !receiver.operands[0] || receiver.operands[0]->kind != jsx::ExprKind::Member ||
        receiver.operands[0]->operands.size() != 1 || !receiver.operands[0]->operands[0] ||
        !is_namespace(*receiver.operands[0]->operands[0], "Intl")) {
        return std::nullopt;
    }
    const std::string& kind = receiver.operands[0]->text;
    if (kind != "NumberFormat" && kind != "DateTimeFormat") {
        return std::nullopt;
    }
    if (call.operands.size() != 2 || !call.operands[1]) {
        fail(state, kMalformed, "`.format` takes one value", call.span);
        return ir::ExprPtr{};
    }
    ir::ExprPtr value = lower_expr(state, *call.operands[1]);
    if (!value) {
        return ir::ExprPtr{};
    }
    std::vector<ir::ExprPtr> args;
    args.push_back(std::move(value));
    const std::size_t ctor_args = receiver.operands.size() - 1;
    if (ctor_args > 2) {
        fail(state, kMalformed, "`Intl." + kind + "` takes at most a locale and options",
             receiver.span);
        return ir::ExprPtr{};
    }
    if (ctor_args == 1) {
        const jsx::Expr& first = *receiver.operands[1];
        if (first.kind == jsx::ExprKind::Object) {
            args.push_back(ir::make_literal(ir::Null{}));
            args.push_back(lower_expr(state, first));
        } else {
            args.push_back(lower_expr(state, first));
        }
    } else if (ctor_args == 2) {
        for (std::size_t i = 1; i < receiver.operands.size(); ++i) {
            if (!receiver.operands[i]) {
                fail(state, kMalformed, "an `Intl` option argument is missing", receiver.span);
                return ir::ExprPtr{};
            }
            ir::ExprPtr arg = lower_expr(state, *receiver.operands[i]);
            if (!arg) {
                return ir::ExprPtr{};
            }
            args.push_back(std::move(arg));
        }
    }
    for (const ir::ExprPtr& arg : args) {
        if (!arg) {
            return ir::ExprPtr{};
        }
    }
    return make_ir_call(kind == "NumberFormat" ? "intlFormatNumber" : "intlFormatDate",
                        std::move(args));
}

std::optional<ir::ExprPtr> lower_new_expression(LoweringState& state, const jsx::Expr& call,
                                                const jsx::Expr& callee) {
    if (callee.kind == jsx::ExprKind::Identifier) {
        if (callee.text == "Set" || callee.text == "Map") {
            return std::nullopt; // handled before by the map/Set builder
        }
        if (callee.text == "Date") {
            if (call.operands.size() == 1) {
                return make_ir_call("dateFromMillis", {});
            }
            if (call.operands.size() == 2) {
                if (!call.operands[1]) {
                    fail(state, kMalformed, "a `new Date` argument is missing", call.span);
                    return ir::ExprPtr{};
                }
                ir::ExprPtr arg = lower_expr(state, *call.operands[1]);
                if (!arg) {
                    return ir::ExprPtr{};
                }
                std::vector<ir::ExprPtr> args;
                args.push_back(std::move(arg));
                return make_ir_call("dateFromMillis", std::move(args));
            }
            if (call.operands.size() <= 8) {
                auto args = lower_arguments(state, call);
                if (!args) {
                    return ir::ExprPtr{};
                }
                return make_ir_call("dateFromFields", std::move(*args));
            }
            fail(state, kMalformed, "`new Date` takes at most seven components", call.span);
            return ir::ExprPtr{};
        }
        fail(state, kUnsupported, "`new " + callee.text + "` is not supported", call.span);
        return ir::ExprPtr{};
    }
    if (callee.kind == jsx::ExprKind::Member && callee.operands.size() == 1 && callee.operands[0] &&
        is_namespace(*callee.operands[0], "Intl")) {
        fail(state, kUnsupported,
             "an `Intl` formatter is written as `new Intl." + callee.text +
                 "(...).format(value)` in one call",
             call.span, "write `new Intl." + callee.text + "(\"en-US\").format(value)`");
        return ir::ExprPtr{};
    }
    return std::nullopt;
}

} // namespace

bool is_stdlib_call_name(std::string_view name) noexcept {
    for (const std::string_view candidate : kStdlibNames) {
        if (candidate == name) {
            return true;
        }
    }
    return false;
}

std::optional<ir::ExprPtr> lower_stdlib_call(LoweringState& state, const jsx::Expr& expr,
                                             const jsx::Expr& callee) {
    if (state.context.tier != jsx::Tier::Interpreted) {
        return std::nullopt;
    }
    if (expr.boolean) {
        return lower_new_expression(state, expr, callee);
    }
    if (callee.kind == jsx::ExprKind::Identifier) {
        std::string target;
        if (callee.text == "Number") {
            target = "numberFrom";
        } else if (callee.text == "String") {
            target = "stringFrom";
        } else if (callee.text == "parseInt") {
            target = "numberParseInt";
        } else if (callee.text == "parseFloat") {
            target = "numberParseFloat";
        } else if (callee.text == "isNaN") {
            target = "numberIsNaN";
        } else if (callee.text == "isFinite") {
            target = "numberIsFinite";
        }
        if (target.empty()) {
            return std::nullopt;
        }
        if (has_spread_argument(expr)) {
            return std::nullopt;
        }
        auto args = lower_arguments(state, expr);
        if (!args) {
            return ir::ExprPtr{};
        }
        return make_ir_call(std::move(target), std::move(*args));
    }
    if (callee.kind != jsx::ExprKind::Member || callee.operands.size() != 1 ||
        !callee.operands[0]) {
        return std::nullopt;
    }
    const jsx::Expr& receiver = *callee.operands[0];
    if (callee.text == "format") {
        if (auto intl = lower_intl_format(state, expr, receiver)) {
            return intl;
        }
    }
    if (receiver.kind == jsx::ExprKind::Identifier &&
        (receiver.text == "Math" || receiver.text == "Number" || receiver.text == "String" ||
         receiver.text == "Array" || receiver.text == "Object" || receiver.text == "JSON" ||
         receiver.text == "Date" || receiver.text == "Intl")) {
        return lower_namespace_static(state, expr, receiver.text, callee.text);
    }
    if (has_spread_argument(expr)) {
        return std::nullopt;
    }
    // Instance methods. Existing common methods keep their lowering: only the new names here.
    std::string target;
    if (const auto found = lookup(kArrayMethods, callee.text)) {
        target = *found;
    } else if (const auto found = lookup(kDateMethods, callee.text)) {
        target = *found;
    } else if (callee.text == "toString") {
        target = expr.operands.size() == 1 ? "stringFrom" : "numberToString";
    } else {
        return std::nullopt;
    }
    auto args = lower_arguments(state, expr);
    if (!args) {
        return ir::ExprPtr{};
    }
    ir::ExprPtr base = lower_expr(state, receiver);
    if (!base) {
        return ir::ExprPtr{};
    }
    std::vector<ir::ExprPtr> all;
    all.reserve(args->size() + 1);
    all.push_back(std::move(base));
    for (ir::ExprPtr& arg : *args) {
        all.push_back(std::move(arg));
    }
    return make_ir_call(std::move(target), std::move(all));
}

ir::ExprPtr lower_stdlib_object(LoweringState& state, const jsx::Expr& object) {
    std::vector<ir::ExprPtr> pairs;
    std::vector<ir::ExprPtr> parts;
    for (std::size_t i = 0; i < object.properties.size(); ++i) {
        const jsx::ObjectProperty& property = object.properties[i];
        const jsx::Expr* key_expr =
            i < object.computed_keys.size() ? object.computed_keys[i].get() : nullptr;
        ir::ExprPtr key =
            key_expr != nullptr ? lower_expr(state, *key_expr) : ir::make_literal(property.key);
        if (!key) {
            return nullptr;
        }
        if (!property.value) {
            fail(state, kMalformed, "an object entry has no value", object.span);
            return nullptr;
        }
        ir::ExprPtr value = lower_expr(state, *property.value);
        if (!value) {
            return nullptr;
        }
        pairs.push_back(std::move(key));
        pairs.push_back(std::move(value));
    }
    ir::ExprPtr literal = make_ir_call("objectOf", std::move(pairs));
    if (object.spread_base) {
        ir::ExprPtr base = lower_expr(state, *object.spread_base);
        if (!base) {
            return nullptr;
        }
        parts.push_back(std::move(base));
        parts.push_back(std::move(literal));
        return make_ir_call("objectMerge", std::move(parts));
    }
    return literal;
}

} // namespace tessera::compiler::lowering::internal
