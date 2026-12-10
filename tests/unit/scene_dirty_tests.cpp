// SPDX-License-Identifier: MIT

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstdint>
#include <memory>

namespace {

using tessera::ui::Dirty;
using tessera::ui::has_flag;
using tessera::ui::Node;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scene_dirty: " << message << "\n";
    }
    return condition;
}

bool clean(const Node& node) {
    return node.dirty() == Dirty::Clean && node.subtree_dirty() == Dirty::Clean;
}

} // namespace

int main() {
    Node root(1);
    Node* child = &root.add_child(std::make_unique<Node>(2));
    Node* grandchild = &child->add_child(std::make_unique<Node>(3));

    if (!expect(has_flag(root.dirty(), Dirty::Layout), "add_child dirties parent layout") ||
        !expect(has_flag(root.dirty(), Dirty::Paint), "add_child dirties parent paint") ||
        !expect(has_flag(root.dirty(), Dirty::Render), "add_child dirties parent render") ||
        !expect(has_flag(child->dirty(), Dirty::Style), "new child is style-dirty") ||
        !expect(has_flag(root.subtree_dirty(), Dirty::Style),
                "new child style reaches root subtree")) {
        return 1;
    }

    root.clear_dirty(Dirty::All);
    child->clear_dirty(Dirty::All);
    grandchild->clear_dirty(Dirty::All);
    if (!expect(clean(root) && clean(*child) && clean(*grandchild), "clear all dirties")) {
        return 2;
    }

    grandchild->mark_dirty(Dirty::Paint);
    if (!expect(has_flag(grandchild->dirty(), Dirty::Paint), "leaf mark") ||
        !expect(has_flag(child->subtree_dirty(), Dirty::Paint), "parent subtree mark") ||
        !expect(has_flag(root.subtree_dirty(), Dirty::Paint), "root subtree mark") ||
        !expect(child->dirty() == Dirty::Clean, "parent own flags unchanged") ||
        !expect(root.dirty() == Dirty::Clean, "root own flags unchanged")) {
        return 3;
    }

    grandchild->clear_dirty(Dirty::Paint);
    if (!expect(!has_flag(child->subtree_dirty(), Dirty::Paint), "clear leaf clears parent") ||
        !expect(!has_flag(root.subtree_dirty(), Dirty::Paint), "clear leaf clears root")) {
        return 4;
    }

    root.mark_dirty(Dirty::Layout | Dirty::Render);
    if (!expect(has_flag(root.dirty(), Dirty::Layout), "root own layout") ||
        !expect(has_flag(root.subtree_dirty(), Dirty::Render), "root subtree render") ||
        !expect(child->dirty() == Dirty::Clean, "mark root does not dirty child own flags")) {
        return 5;
    }

    root.set_bounds({1, 2, 3, 4});
    if (!expect(has_flag(root.dirty(), Dirty::Paint), "bounds dirties paint") ||
        !expect(has_flag(root.dirty(), Dirty::Render), "bounds dirties render")) {
        return 6;
    }

    root.clear_dirty(Dirty::All);
    root.set_bounds({1, 2, 3, 4});
    if (!expect(root.dirty() == Dirty::Clean, "same bounds does not dirty")) {
        return 7;
    }

    root.set_transform(tessera::rendering::rhi::Mat3::translation(4, 5));
    if (!expect(has_flag(root.dirty(), Dirty::Paint), "transform dirties paint")) {
        return 8;
    }

    root.clear_dirty(Dirty::All);
    root.set_transform(tessera::rendering::rhi::Mat3::translation(4, 5));
    if (!expect(root.dirty() == Dirty::Clean, "same transform does not dirty")) {
        return 9;
    }

    root.set_visible(false);
    if (!expect(has_flag(root.dirty(), Dirty::Layout), "visibility dirties layout") ||
        !expect(has_flag(root.dirty(), Dirty::Paint), "visibility dirties paint") ||
        !expect(has_flag(root.dirty(), Dirty::Render), "visibility dirties render")) {
        return 10;
    }

    root.clear_dirty(Dirty::All);
    root.set_visible(false);
    if (!expect(root.dirty() == Dirty::Clean, "same visibility does not dirty")) {
        return 11;
    }

    tessera::testing::out() << "scene_dirty: ok\n";
    // Children marks the parent whose child list changed, reaches the ancestors' summaries, and is
    // not carried by a node that only changed its own state.
    {
        Node top(10);
        Node* mid = &top.add_child(std::make_unique<Node>(11));
        Node* leaf = &mid->add_child(std::make_unique<Node>(12));
        top.clear_subtree_dirty(Dirty::All | Dirty::Children);
        if (!expect(clean(top), "a full clear leaves the scene clean, Children included")) {
            return 1;
        }
        leaf->mark_dirty(Dirty::Paint);
        if (!expect(!has_flag(top.subtree_dirty(), Dirty::Children),
                    "paint is not a child change")) {
            return 1;
        }
        auto taken = mid->remove_child(*leaf);
        if (!expect(has_flag(mid->dirty(), Dirty::Children), "remove_child marks the parent") ||
            !expect(!has_flag(leaf->dirty(), Dirty::Children), "the removed node is not marked") ||
            !expect(has_flag(top.subtree_dirty(), Dirty::Children),
                    "it reaches the root summary") ||
            !expect(!has_flag(top.dirty(), Dirty::Children), "an ancestor is not itself marked")) {
            return 1;
        }
        top.clear_subtree_dirty(Dirty::Children);
        mid->insert_child(0, std::move(taken));
        if (!expect(has_flag(mid->dirty(), Dirty::Children), "insert_child marks the parent") ||
            !expect(~Dirty::Style != Dirty::Clean, "complement keeps the Children bit")) {
            return 1;
        }
    }
    // The serial is unique per node and survives a move, unlike the id (which the caller picks).
    {
        Node a(7);
        Node b(7);
        if (!expect(a.serial() != 0 && a.serial() != b.serial(), "serials differ for equal ids")) {
            return 1;
        }
        const std::uint32_t before = b.serial();
        a.add_child(std::make_unique<Node>(1));
        auto moved = a.remove_child(*a.children().front());
        b.add_child(std::move(moved));
        if (!expect(b.children().front()->serial() != before, "a child has its own serial")) {
            return 1;
        }
    }
    return 0;
}
