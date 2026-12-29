// SPDX-License-Identifier: MIT
//
// The `Lottie` element (#1323, docs/specs/components/Lottie.md): `label` is its accessible name,
// without one it is decorative, and `autoPlay` is another name of `defaultPlaying`.

#include "node_lottie.hpp"

#include <string>
#include <utility>

namespace tessera::compiler::lowering::internal {
namespace {

bool has_prop(const ir::Node& node, std::string_view name) {
    return node.props.find(std::string(name)) != node.props.end();
}

} // namespace

bool apply_lottie_node(NodeState& state, const jsx::JsxNode& element, const ElementInfo& info,
                       ir::Node& node) {
    if (info.kind != ir::NodeKind::Lottie) {
        return true;
    }
    constexpr std::pair<std::string_view, std::string_view> kConflicts[] = {
        {"playing", "defaultPlaying"}, {"playing", "autoPlay"}, {"autoPlay", "defaultPlaying"}};
    for (const auto& [first, second] : kConflicts) {
        if (has_prop(node, first) && has_prop(node, second)) {
            fail_node(state, "TESSERA_JSX_PROP_CONFLICT",
                      "`" + std::string(first) + "` and `" + std::string(second) +
                          "` conflict on `<Lottie>`",
                      element.tag_span, "keep one of them");
            return false;
        }
    }
    if (const auto autoplay = node.props.find("autoPlay"); autoplay != node.props.end()) {
        node.props["defaultPlaying"] = std::move(autoplay->second);
        node.props.erase("autoPlay");
    }
    if (const auto label = node.props.find("label"); label != node.props.end()) {
        if (label->second && !has_prop(node, "aria-label")) {
            node.props["aria-label"] = std::move(label->second);
        }
        node.props.erase("label");
    }
    return true;
}

} // namespace tessera::compiler::lowering::internal
