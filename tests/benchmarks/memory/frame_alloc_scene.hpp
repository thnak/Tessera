// SPDX-License-Identifier: MIT
//
// The scene and the scripted actions frame_alloc_probe measures: a flat list of cards with two text
// labels each, and one action applied per frame (a paint dirty, a text change, a class toggle,
// ...). Split out of frame_alloc_probe.cpp, which is at its size limit. Nothing here counts
// allocations; the replaced global operator new stays in the probe.

#pragma once

#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace frame_alloc {

using tessera::ui::Dirty;
using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;

inline PaintData text_payload(std::string text) {
    PaintData data;
    data.kind = PaintKind::Text;
    data.text = std::move(text);
    return data;
}

struct Scene {
    std::unique_ptr<Node> root = std::make_unique<Node>(1);
    std::vector<Node*> cards;
    std::vector<Node*> labels;
    // The nodes the structural-toggle action inserted and has not yet removed, and the next free
    // id.
    std::vector<Node*> inserted;
    std::uint64_t next_id = 2;

    explicit Scene(int card_count) {
        std::uint64_t id = next_id;
        for (int i = 0; i < card_count; ++i) {
            Node& card = root->add_child(std::make_unique<Node>(id++));
            card.set_element_kind("View");
            card.set_class_name("card");
            cards.push_back(&card);
            for (int j = 0; j < 2; ++j) {
                Node& label = card.add_child(std::make_unique<Node>(id++));
                label.set_element_kind("Text");
                label.set_paint_data(
                    text_payload("Item " + std::to_string(i) + "." + std::to_string(j)));
                labels.push_back(&label);
            }
        }
        next_id = id;
    }
};

inline constexpr const char* kSheet = R"(
.card { width: 120px; height: 40px; padding: 4px; margin: 2px; background-color: #1e293b; }
.card.hot { background-color: #334155; }
Text { font-size: 14px; color: #e2e8f0; }
)";

enum class Action : std::uint8_t {
    Idle,
    PaintDirty,
    TextChange,
    ClassToggle,
    LayoutDirty,
    SizeChange,
    StructuralToggle
};

inline const char* name_of(Action action) {
    switch (action) {
    case Action::Idle:
        return "idle";
    case Action::PaintDirty:
        return "paint-dirty";
    case Action::TextChange:
        return "text-change";
    case Action::ClassToggle:
        return "class-toggle";
    case Action::LayoutDirty:
        return "layout-dirty";
    case Action::SizeChange:
        return "size-change";
    case Action::StructuralToggle:
        return "structural-toggle";
    }
    return "?";
}

// The inverse of `name_of`, for `--sites --only <scenario>`.
inline Action action_from_name(const char* name) {
    for (Action action : {Action::Idle, Action::PaintDirty, Action::TextChange, Action::ClassToggle,
                          Action::LayoutDirty, Action::SizeChange, Action::StructuralToggle}) {
        if (std::strcmp(name_of(action), name) == 0) {
            return action;
        }
    }
    std::fprintf(stderr, "unknown scenario %s\n", name);
    std::exit(2);
}

inline void apply(Action action, Scene& scene, int frame) {
    Node& card = *scene.cards[static_cast<std::size_t>(frame) % scene.cards.size()];
    Node& label = *scene.labels[static_cast<std::size_t>(frame) % scene.labels.size()];
    switch (action) {
    case Action::Idle:
        break;
    case Action::PaintDirty:
        label.mark_dirty(Dirty::Paint);
        break;
    case Action::TextChange:
        label.set_paint_data(text_payload("Tick " + std::to_string(frame)));
        break;
    case Action::ClassToggle:
        card.set_class_name((frame % 2) == 0 ? "card hot" : "card");
        break;
    case Action::LayoutDirty:
        card.mark_dirty(Dirty::Layout);
        break;
    case Action::SizeChange:
        // A real box change on EVERY frame: the layout signature differs, so the engine runs.
        // Both values must differ from the sheet's `120px`, or the "restore" frame resolves the
        // same computed style as the sheet and the layout-unchanged gate correctly accepts it -
        // which made half of this row a no-op and halved the reported per-frame cost (issue #735).
        // The typed inline setter is the production dynamic path (ADR-085 slice 6/7b); no CSS text
        // is parsed on the steady frame.
        card.set_inline_style(
            tessera::ui::style::PropertyId::Width,
            tessera::ui::style::ComputedValue::px((frame % 2) == 0 ? 121.0f : 123.0f));
        break;
    case Action::StructuralToggle:
        // ADR-089 slice 0: insert three nodes on one frame and remove the same three on the next,
        // so every frame changes the scene's shape by a few nodes. Today any such change bumps the
        // process-wide structure epoch, and the row shows what that costs in a big scene.
        if (scene.inserted.empty()) {
            for (int i = 0; i < 3; ++i) {
                Node& added = card.add_child(std::make_unique<Node>(scene.next_id++));
                added.set_element_kind("Text");
                added.set_paint_data(text_payload("Added " + std::to_string(i)));
                scene.inserted.push_back(&added);
            }
        } else {
            for (Node* added : scene.inserted) {
                Node* parent = added->parent();
                (void)parent->remove_child(*added);
            }
            scene.inserted.clear();
        }
        break;
    }
}

} // namespace frame_alloc
