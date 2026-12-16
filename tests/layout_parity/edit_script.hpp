// SPDX-License-Identifier: MIT
//
// Engine-neutral randomized edit scripts (ADR-143 slice 1). They are the randomized sequences of
// yoga_clean_children_fuzz and yoga_clean_children_row_fuzz expressed as data: a model of a body
// holding items (some inside display: contents hosts, as components are), a list of edit steps
// over it, and a translation of the model to a `LayoutInput`. The generator uses std::mt19937 with
// `% bound` only, which the standard defines exactly, so a seed gives the same script everywhere.
// A driver plays a script by applying each step to the model and laying the model's input out; a
// Yoga-direct oracle plays the same steps against Yoga nodes.

#pragma once

#include "tessera/ui/layout/layout_engine.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tessera::layout_parity {

// Column: a column body of row-direction items (yoga_clean_children_fuzz). Row: a row body of
// column-direction items (yoga_clean_children_row_fuzz).
enum class Family : std::uint8_t { Column, Row };

struct LeafSpec {
    float width = 10.0f;
    float height = 10.0f;
    bool absolute = false;
    int kids = 0; // > 0: a column of that many fixed-height children (a nested container)
};

// mode, Column family: 0 fixed height with a stretched width; 1 fixed width and height; 2 auto
// height; 3 fixed height with flex-grow. Row family: 0 fixed size; 1 auto width; 2 fixed size with
// flex-grow; 3 baseline-aligned; 4 centred.
struct ItemSpec {
    std::uint64_t key = 0; // identity: ids derive from it, so an item keeps its ids when it moves
    int mode = 0;
    float width = 80.0f;
    float height = 52.0f;
    float margin = 0.0f;
    bool wrapped = false; // inside a display: contents host
    std::vector<LeafSpec> leaves;
};

struct Model {
    Family family = Family::Column;
    float root_width = 300.0f;
    float body_size = -1.0f; // Column: body height; Row: body height too. < 0 is auto
    bool body_wrap = false;
    int body_align_items = 0; // 0 flex-start, 1 baseline, 2 stretch, 3 center (Row family)
    float body_padding_percent = 0.0f;
    std::vector<ItemSpec> items;
    std::uint64_t next_key = 0;
};

enum class OpKind : std::uint8_t {
    Noop,           // a pass with nothing changed (the host re-submits the same input)
    AddLeaf,        // append a leaf (leaf)
    RemoveLeaf,     // drop the last leaf
    SetLeafSize,    // leaf's height (Column) or width (Row) = a
    SetItemSize,    // item's height (Column) or width (Row) = a
    InsertItem,     // insert `inserted` before position item
    RemoveItem,     // erase the item
    SetRootWidth,   // root width = a
    ToggleAbsolute, // flip a leaf between in-flow and absolute
};

struct Op {
    OpKind kind = OpKind::Noop;
    std::size_t item = 0;
    std::size_t leaf_index = 0;
    float a = 0.0f;
    LeafSpec leaf;
    ItemSpec inserted;
};

struct EditScript {
    unsigned seed = 0;
    Model initial;
    std::vector<std::vector<Op>> steps;
};

// Deterministic: the same (seed, family, step count) is the same script on every platform.
[[nodiscard]] EditScript generate_script(unsigned seed, Family family, std::size_t steps);

void apply(Model& model, const Op& op);

// The model as a layout input tree. Ids: root 1, body 2, then 1000000 * (key + 1) for an item with
// +1 for its host, +10 + 10 * leaf for a leaf and +1 + kid for a leaf's kids.
[[nodiscard]] ui::layout::LayoutInput build_input(const Model& model);

[[nodiscard]] ui::layout::LayoutViewport viewport_for(Family family);

// A text form of the whole script (initial model and every op), for digests and for a failure dump.
[[nodiscard]] std::string describe(const EditScript& script);

} // namespace tessera::layout_parity
