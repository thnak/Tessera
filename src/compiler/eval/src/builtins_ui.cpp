// SPDX-License-Identifier: MIT

// The pure functions that share their code with generated C++ through `tessera::ui`: the colour
// conversions and the QR symbol path (docs/specs/ir-v1-expr.md section 4.2).

#include "operators.hpp"
#include "tessera/ui/qr/qr_code.hpp"
#include "tessera/ui/scene/color_ops.hpp"

#include <algorithm>
#include <cstdint>
#include <string>

namespace tessera::compiler::eval::detail {
namespace {

std::unexpected<EvalError> needs(std::string_view name, std::string_view what) {
    return fail("TESSERA_IR_EVAL_TYPE", "`" + std::string(name) + "` needs " + std::string(what));
}

} // namespace

std::optional<std::expected<Value, EvalError>> call_ui_function(std::string_view name,
                                                                std::span<const Value> args) {
    if (name == "hexToHsv") {
        if (args.size() != 2 || args[0].as_string() == nullptr || !args[1].is_number()) {
            return needs(name, "a string and a channel");
        }
        const auto channel = static_cast<std::int32_t>(std::clamp(args[1].number(), -1.0, 4.0));
        return Value::of_float(tessera::ui::hex_to_hsv(*args[0].as_string(), channel));
    }
    if (name == "hsvToHex") {
        if (args.size() != 4 ||
            !std::ranges::all_of(args, [](const Value& arg) { return arg.is_number(); })) {
            return needs(name, "four numbers");
        }
        return Value::of_string(tessera::ui::hsv_to_hex(args[0].number(), args[1].number(),
                                                        args[2].number(), args[3].number()));
    }
    if (name == "qrPath") {
        if (args.size() != 2) {
            return fail("TESSERA_IR_EVAL_ARITY", "`qrPath` takes 2 argument(s)");
        }
        const std::string* value = args[0].as_string();
        const std::string* level = args[1].as_string();
        if (value == nullptr || level == nullptr) {
            return needs(name, "a string and a correction level");
        }
        return Value::of_string(tessera::ui::qr_path(*value, *level));
    }
    return std::nullopt;
}

} // namespace tessera::compiler::eval::detail
