// SPDX-License-Identifier: MIT

#include "gltf_flatten.hpp"
#include "gltf_validate.hpp"
#include "tessera/ui/viewer3d/gltf_loader.hpp"

#include <algorithm>
#include <cgltf.h>
#include <cstdlib>
#include <cstring>

namespace tessera::ui::viewer3d {
namespace {

LoadLimits default_limits() noexcept {
    return LoadLimits{};
}

[[nodiscard]] std::size_t clamp_up(std::size_t value, std::size_t fallback,
                                   std::size_t hard_cap) noexcept {
    if (value == 0) {
        value = fallback;
    }
    return std::min(value, hard_cap);
}

[[nodiscard]] std::uint32_t clamp_up_u32(std::uint32_t value, std::uint32_t fallback,
                                         std::uint32_t hard_cap) noexcept {
    if (value == 0) {
        value = fallback;
    }
    return std::min(value, hard_cap);
}

// Bounded counting allocator for cgltf. cgltf's calloc path is alloc + memset, so a single
// alloc hook with an outstanding-bytes figure is enough to enforce the parse cap: when the next
// allocation would exceed the cap it fails (cgltf then reports out-of-memory, which the loader
// maps without dereferencing any partial parse). Each block carries its size in a header word so
// free can decrement. Alignment: cgltf allocates structs, strings and token arrays; the header
// keeps 16-byte alignment for the payload.
struct ParseBudget {
    std::size_t limit = 0;
    std::size_t outstanding = 0;
    bool exceeded = false;
};

inline constexpr std::size_t kHeaderSize = 16;

[[nodiscard]] void* budget_alloc(void* user, cgltf_size size) {
    auto* budget = static_cast<ParseBudget*>(user);
    if (budget == nullptr) {
        return nullptr;
    }
    const std::size_t wanted = static_cast<std::size_t>(size);
    if (wanted > budget->limit || budget->outstanding > budget->limit - wanted) {
        budget->exceeded = true;
        return nullptr;
    }
    if (wanted > static_cast<std::size_t>(-1) - kHeaderSize) {
        budget->exceeded = true;
        return nullptr;
    }
    void* raw = std::malloc(wanted + kHeaderSize);
    if (raw == nullptr) {
        return nullptr;
    }
    std::memcpy(raw, &wanted, sizeof(wanted));
    budget->outstanding += wanted;
    return static_cast<char*>(raw) + kHeaderSize;
}

void budget_free(void* user, void* ptr) {
    if (ptr == nullptr) {
        return;
    }
    auto* budget = static_cast<ParseBudget*>(user);
    void* raw = static_cast<char*>(ptr) - kHeaderSize;
    std::size_t wanted = 0;
    std::memcpy(&wanted, raw, sizeof(wanted));
    if (budget != nullptr) {
        budget->outstanding = wanted <= budget->outstanding ? budget->outstanding - wanted : 0;
    }
    std::free(raw);
}

// cgltf file callbacks must never touch the filesystem from this loader: external buffers are
// rejected by validate as MissingBuffer, and parse/load_buffers with a null base path leaves
// file buffers unloaded for validate to name. These hooks fail closed if ever reached.
cgltf_result deny_file_read(const cgltf_memory_options*, const cgltf_file_options*, const char*,
                            cgltf_size*, void**) {
    return cgltf_result_file_not_found;
}

void deny_file_release(const cgltf_memory_options*, const cgltf_file_options*, void*) {}

[[nodiscard]] LoadError map_parse_result(cgltf_result result, const ParseBudget& budget) {
    if (budget.exceeded || result == cgltf_result_out_of_memory) {
        return LoadError{LoadErrorCode::OutOfMemory, "parse-memory-cap"};
    }
    switch (result) {
    case cgltf_result_data_too_short:
        return LoadError{LoadErrorCode::ParseFailed, "truncated"};
    case cgltf_result_unknown_format:
        return LoadError{LoadErrorCode::ParseFailed, "unknown-format"};
    case cgltf_result_invalid_json:
        return LoadError{LoadErrorCode::ParseFailed, "invalid-json"};
    case cgltf_result_legacy_gltf:
        return LoadError{LoadErrorCode::ParseFailed, "legacy-gltf"};
    case cgltf_result_invalid_gltf:
        return LoadError{LoadErrorCode::InvalidGltf, "invalid-gltf"};
    case cgltf_result_invalid_options:
        return LoadError{LoadErrorCode::ParseFailed, "invalid-options"};
    case cgltf_result_file_not_found:
        return LoadError{LoadErrorCode::MissingBuffer, "external-buffer"};
    case cgltf_result_io_error:
        return LoadError{LoadErrorCode::ParseFailed, "io-error"};
    case cgltf_result_out_of_memory:
        return LoadError{LoadErrorCode::OutOfMemory, "parse-memory-cap"};
    case cgltf_result_success:
    case cgltf_result_max_enum:
        break;
    }
    return LoadError{LoadErrorCode::ParseFailed, "unknown"};
}

} // namespace

LoadLimits clamp_load_limits(LoadLimits limits) noexcept {
    const LoadLimits defaults = default_limits();
    limits.max_file_bytes =
        clamp_up(limits.max_file_bytes, defaults.max_file_bytes, 256U * 1024U * 1024U);
    limits.max_nodes = clamp_up(limits.max_nodes, defaults.max_nodes, 100000);
    limits.max_meshes = clamp_up(limits.max_meshes, defaults.max_meshes, 100000);
    limits.max_primitives = clamp_up(limits.max_primitives, defaults.max_primitives, 100000);
    limits.max_triangles = clamp_up(limits.max_triangles, defaults.max_triangles, 4000000);
    limits.max_textures = clamp_up(limits.max_textures, defaults.max_textures, 64);
    limits.max_texture_side =
        clamp_up_u32(limits.max_texture_side, defaults.max_texture_side, 4096);
    limits.max_decoded_image_bytes = clamp_up(
        limits.max_decoded_image_bytes, defaults.max_decoded_image_bytes, 512U * 1024U * 1024U);
    limits.max_node_depth = clamp_up(limits.max_node_depth, defaults.max_node_depth, 256);
    limits.max_parse_bytes =
        clamp_up(limits.max_parse_bytes, defaults.max_parse_bytes, 512U * 1024U * 1024U);
    // No coherence floor: a caller may tighten the parse budget below the file cap on purpose
    // (the default parse budget already exceeds the default file cap with room for tokens).
    return limits;
}

std::expected<LoadOutcome, LoadError> load_model_from_bytes(std::span<const std::uint8_t> bytes,
                                                            LoadLimits limits_in) {
    const LoadLimits limits = clamp_load_limits(limits_in);
    LoadOutcome outcome;

    if (bytes.empty()) {
        return std::unexpected(LoadError{LoadErrorCode::ParseFailed, "empty-input"});
    }
    if (bytes.size() > limits.max_file_bytes) {
        return std::unexpected(LoadError{LoadErrorCode::LimitExceeded, "file-size"});
    }

    ParseBudget budget;
    budget.limit = limits.max_parse_bytes;

    cgltf_options options{};
    options.type = cgltf_file_type_invalid; // auto-detect glTF JSON vs GLB
    options.json_token_count = 0;           // auto, sized by cgltf under the budget allocator
    options.memory.alloc_func = &budget_alloc;
    options.memory.free_func = &budget_free;
    options.memory.user_data = &budget;
    options.file.read = &deny_file_read;
    options.file.release = &deny_file_release;
    options.file.user_data = nullptr;

    cgltf_data* data = nullptr;
    const cgltf_result parse_result = cgltf_parse(&options, bytes.data(), bytes.size(), &data);
    if (parse_result != cgltf_result_success) {
        // cgltf rolls back its own partial allocations on failure; `data` stays null here.
        return std::unexpected(map_parse_result(parse_result, budget));
    }

    struct DataGuard {
        cgltf_data* value = nullptr;
        ~DataGuard() {
            if (value != nullptr) {
                cgltf_free(value);
            }
        }
    };
    DataGuard guard{data};

    // Embedded base64 buffers and the GLB bin chunk resolve in memory. External URIs stay
    // unloaded (null base path + deny hooks) so validate names them as MissingBuffer.
    const cgltf_result load_result = cgltf_load_buffers(&options, data, nullptr);
    if (load_result != cgltf_result_success) {
        // A non-data URI buffer reaches here as unknown-format (no base path to resolve it
        // against); from bytes that is a missing buffer, which validate would otherwise name.
        if (load_result == cgltf_result_unknown_format && !budget.exceeded) {
            return std::unexpected(LoadError{LoadErrorCode::MissingBuffer, "external-buffer"});
        }
        return std::unexpected(map_parse_result(load_result, budget));
    }

    if (auto checked = gltf_validate(data, limits, outcome.diagnostics); !checked) {
        return std::unexpected(checked.error());
    }

    auto flattened = gltf_flatten(data, limits, outcome.diagnostics);
    if (!flattened) {
        return std::unexpected(flattened.error());
    }
    outcome.model = std::move(*flattened);
    return outcome;
}

} // namespace tessera::ui::viewer3d
