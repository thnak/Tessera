// SPDX-License-Identifier: MIT

#include "media_sites.hpp"

namespace tessera::compiler::codegen::internal {
namespace {

void walk(const ir::Node& node, unsigned& ordinal, std::vector<MediaSite>& out) {
    const unsigned self = ++ordinal;
    if (is_media_node(node) || is_lottie_node(node)) {
        out.push_back(MediaSite{self, &node});
    }
    for (const ir::Node& child : node.children) {
        walk(child, ordinal, out);
    }
    if (node.item_template) {
        walk(*node.item_template, ordinal, out);
    }
    if (node.fallback) {
        walk(*node.fallback, ordinal, out);
    }
}

} // namespace

bool is_media_node(const ir::Node& node) {
    return node.kind == ir::NodeKind::Video || node.kind == ir::NodeKind::AudioPlayer;
}

bool is_lottie_node(const ir::Node& node) {
    return node.kind == ir::NodeKind::Lottie;
}

std::vector<MediaSite> collect_media_sites(const ir::Node& root) {
    std::vector<MediaSite> sites;
    unsigned ordinal = 0;
    walk(root, ordinal, sites);
    return sites;
}

std::string media_member(unsigned ordinal) {
    return "media_" + std::to_string(ordinal) + "_";
}

} // namespace tessera::compiler::codegen::internal
