// SPDX-License-Identifier: MIT

#pragma once

#include <string_view>

namespace tessera::runtime::internal {

// True when `key` is one of the documented `runtime` object fields
// (docs/specs/runtime-config-v1.md section 3). Kept out of config.cpp so the validation unit stays
// inside the source-size limit; the table is the strict-schema membership test of section 4
// rule 11.
[[nodiscard]] bool is_known_runtime_config_key(std::string_view key) noexcept;

} // namespace tessera::runtime::internal
