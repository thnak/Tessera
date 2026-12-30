// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/eval/value.hpp"

#include <optional>
#include <string>
#include <string_view>

// The stored form of a `useStorage` / `useStorageJson` cell for the interpreter, the same text the
// generated component reads and writes (tessera/appfw/state_codec.hpp, ADR-110).
namespace tessera::compiler::codegen::cli {

namespace eval = tessera::compiler::eval;

// The cell value `text` holds for a cell of IR type `type`, or nullopt when it does not decode (the
// cell then keeps its default, as the runtime does).
[[nodiscard]] std::optional<eval::Value> decode_persisted(std::string_view type, bool json,
                                                          std::string_view text);
// The text a cell value is stored as, or nullopt for a value with no stored form.
[[nodiscard]] std::optional<std::string> encode_persisted(const eval::Value& value, bool json);

} // namespace tessera::compiler::codegen::cli
