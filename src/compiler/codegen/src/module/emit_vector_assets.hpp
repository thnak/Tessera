// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "media/emit_vector.hpp"

#include <span>
#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {

[[nodiscard]] std::string emit_vector_assets_header(std::string_view module_name,
                                                    std::span<const VectorAsset> assets);

} // namespace tessera::compiler::codegen::internal
