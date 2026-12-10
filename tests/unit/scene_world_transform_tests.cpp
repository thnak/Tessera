// SPDX-License-Identifier: MIT

// `Node::world_transform` sums offsets up to the nearest transformed ancestor instead of
// multiplying a matrix per level. It must still equal the product it replaced: parent world *
// translation(-parent scroll) * translation(bounds) * own transform, for chains that mix plain
// nodes, transforms, scrolled ancestors and the root.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <memory>
#include <vector>

namespace {

using tessera::rendering::rhi::Mat3;
using tessera::rendering::rhi::Rect;
using tessera::ui::Node;

Mat3 reference(const Node& node) {
    const Mat3 local = Mat3::translation(node.bounds().x, node.bounds().y) * node.transform();
    const Node* parent = node.parent();
    if (parent == nullptr) {
        return local;
    }
    return reference(*parent) * Mat3::translation(-parent->scroll_x(), -parent->scroll_y()) * local;
}

bool close(const Mat3& a, const Mat3& b) {
    for (int i = 0; i < 9; ++i) {
        if (std::fabs(a.m[i] - b.m[i]) > 1e-3f * (1.0f + std::fabs(b.m[i]))) {
            return false;
        }
    }
    return true;
}

} // namespace

int main() {
    bool ok = true;
    for (int pattern = 0; pattern < 64; ++pattern) {
        auto root = std::make_unique<Node>(1);
        root->set_bounds(Rect{3, 4, 500, 500});
        Node* at = root.get();
        std::vector<Node*> chain{at};
        for (int depth = 0; depth < 9; ++depth) {
            auto child = std::make_unique<Node>(static_cast<std::uint64_t>(depth + 2));
            child->set_bounds(
                Rect{static_cast<float>(depth * 7 + 1), static_cast<float>(depth * 3 - 5), 50, 40});
            Node& attached = at->add_child(std::move(child));
            const int bit = (pattern >> (depth % 6)) & 1;
            if (bit != 0 && depth % 3 == 0) {
                attached.set_transform(Mat3::rotation(0.3f + 0.1f * static_cast<float>(depth)));
            } else if (bit != 0 && depth % 3 == 1) {
                attached.set_transform(Mat3::scale(1.5f, 0.75f));
            }
            if (((pattern >> 3) & 1) != 0 && depth % 2 == 0) {
                attached.set_scrollable_y(true);
                attached.set_scroll_offset(0.0f, 11.0f + static_cast<float>(depth));
            }
            at = &attached;
            chain.push_back(at);
        }
        for (const Node* node : chain) {
            if (!close(node->world_transform(), reference(*node))) {
                tessera::testing::err()
                    << "scene_world_transform: mismatch at pattern " << pattern << "\n";
                ok = false;
            }
        }
    }
    if (ok) {
        tessera::testing::out() << "scene_world_transform: ok\n";
    }
    return ok ? 0 : 1;
}
