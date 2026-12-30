// SPDX-License-Identifier: MIT

#pragma once

#include "mock/value.hpp"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Shared by the built-in methods of the mock runner.
namespace tessera::dev::mock {

inline constexpr std::string_view kSpace = " \t\r\n\v\f";

[[nodiscard]] inline Value arg(std::span<const Value> args, std::size_t index) {
    return index < args.size() ? args[index] : Value();
}

// Code points, so `length` and `slice` never split a character.
[[nodiscard]] std::vector<std::string> characters(const std::string& text);
// A relative index of `slice`, `at` and `splice`: negative counts from the end.
[[nodiscard]] std::size_t position(double index, std::size_t size);

} // namespace tessera::dev::mock
