// SPDX-License-Identifier: MIT

#include "gltf_validate_nodes.hpp"

#include <cgltf.h>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace tessera::ui::viewer3d {
namespace {

[[nodiscard]] LoadError fail(LoadErrorCode code, const char* detail) {
    return LoadError{code, detail};
}

void add_diagnostic(std::vector<Diagnostic>& diagnostics, DiagnosticCode code,
                    const std::string& detail) {
    for (const Diagnostic& existing : diagnostics) {
        if (existing.code == code && existing.detail == detail) {
            return;
        }
    }
    diagnostics.push_back(Diagnostic{code, detail});
}

[[nodiscard]] bool finite(float value) noexcept {
    return std::isfinite(value);
}

// Depth-first cycle/depth check over children links, iterative with an explicit stack so a deep
// hostile graph cannot overflow the call stack. Depth is the node depth (root = 1).
[[nodiscard]] std::expected<void, LoadError> check_node_graph(const cgltf_data* data,
                                                              const LoadLimits& limits) {
    std::vector<std::uint8_t> state(data->nodes_count, 0); // 0 unseen, 1 on stack, 2 done
    struct Frame {
        const cgltf_node* node;
        std::size_t child_index;
        std::size_t depth;
    };
    std::vector<Frame> stack;
    auto visit_root = [&](const cgltf_node* root) -> std::expected<void, LoadError> {
        const std::size_t root_index = static_cast<std::size_t>(root - data->nodes);
        if (state[root_index] == 2) {
            return {};
        }
        stack.clear();
        stack.push_back(Frame{root, 0, 1});
        if (limits.max_node_depth < 1) {
            return std::unexpected(fail(LoadErrorCode::LimitExceeded, "node-depth"));
        }
        state[root_index] = 1;
        while (!stack.empty()) {
            Frame& frame = stack.back();
            if (frame.child_index < frame.node->children_count) {
                const cgltf_node* child = frame.node->children[frame.child_index++];
                const std::size_t child_index = static_cast<std::size_t>(child - data->nodes);
                const std::size_t child_depth = frame.depth + 1;
                if (child_depth > limits.max_node_depth) {
                    return std::unexpected(fail(LoadErrorCode::LimitExceeded, "node-depth"));
                }
                if (state[child_index] == 1) {
                    return std::unexpected(fail(LoadErrorCode::InvalidGltf, "node-cycle"));
                }
                if (state[child_index] == 2) {
                    continue;
                }
                state[child_index] = 1;
                stack.push_back(Frame{child, 0, child_depth});
                continue;
            }
            state[static_cast<std::size_t>(frame.node - data->nodes)] = 2;
            stack.pop_back();
        }
        return {};
    };

    if (data->scene != nullptr) {
        for (cgltf_size i = 0; i < data->scene->nodes_count; ++i) {
            if (auto result = visit_root(data->scene->nodes[i]); !result) {
                return result;
            }
        }
    }
    for (cgltf_size i = 0; i < data->nodes_count; ++i) {
        if (auto result = visit_root(&data->nodes[i]); !result) {
            return result;
        }
    }
    return {};
}

} // namespace

std::expected<void, LoadError> gltf_validate_nodes(const cgltf_data* data, const LoadLimits& limits,
                                                   std::vector<Diagnostic>& diagnostics) {
    for (cgltf_size i = 0; i < data->nodes_count; ++i) {
        const cgltf_node& node = data->nodes[i];
        if (node.mesh != nullptr) {
            const std::size_t mesh_index = static_cast<std::size_t>(node.mesh - data->meshes);
            if (mesh_index >= static_cast<std::size_t>(data->meshes_count)) {
                return std::unexpected(fail(LoadErrorCode::Corrupt, "node-mesh"));
            }
        }
        if (node.skin != nullptr) {
            add_diagnostic(diagnostics, DiagnosticCode::AnimationsIgnored, "skinning");
        }
        if (node.camera != nullptr) {
            add_diagnostic(diagnostics, DiagnosticCode::CamerasIgnored, "camera");
        }
        if (node.light != nullptr) {
            add_diagnostic(diagnostics, DiagnosticCode::PunctualLightsIgnored, "lights");
        }
        if (node.has_matrix) {
            for (int k = 0; k < 16; ++k) {
                if (!finite(node.matrix[k])) {
                    return std::unexpected(fail(LoadErrorCode::Corrupt, "node-matrix"));
                }
            }
        } else {
            for (int k = 0; k < 3; ++k) {
                if (!finite(node.translation[k]) || !finite(node.scale[k])) {
                    return std::unexpected(fail(LoadErrorCode::Corrupt, "node-trs"));
                }
            }
            for (int k = 0; k < 4; ++k) {
                if (!finite(node.rotation[k])) {
                    return std::unexpected(fail(LoadErrorCode::Corrupt, "node-trs"));
                }
            }
        }
        for (cgltf_size c = 0; c < node.children_count; ++c) {
            const std::size_t child_index =
                static_cast<std::size_t>(node.children[c] - data->nodes);
            if (child_index >= static_cast<std::size_t>(data->nodes_count)) {
                return std::unexpected(fail(LoadErrorCode::Corrupt, "node-child"));
            }
        }
    }

    if (data->scenes_count > 0 && data->scene == nullptr) {
        return std::unexpected(fail(LoadErrorCode::InvalidGltf, "scene-missing"));
    }
    if (data->scenes_count > 1) {
        add_diagnostic(diagnostics, DiagnosticCode::MultipleScenesIgnored, "multiple-scenes");
    }
    if (data->scene != nullptr) {
        for (cgltf_size i = 0; i < data->scene->nodes_count; ++i) {
            const std::size_t node_index =
                static_cast<std::size_t>(data->scene->nodes[i] - data->nodes);
            if (node_index >= static_cast<std::size_t>(data->nodes_count)) {
                return std::unexpected(fail(LoadErrorCode::Corrupt, "scene-node"));
            }
        }
    }
    if (data->animations_count > 0) {
        add_diagnostic(diagnostics, DiagnosticCode::AnimationsIgnored, "animations");
    }
    if (data->cameras_count > 0) {
        add_diagnostic(diagnostics, DiagnosticCode::CamerasIgnored, "cameras");
    }
    if (data->lights_count > 0) {
        add_diagnostic(diagnostics, DiagnosticCode::PunctualLightsIgnored, "lights");
    }

    if (auto checked = check_node_graph(data, limits); !checked) {
        return checked;
    }
    return {};
}

} // namespace tessera::ui::viewer3d
