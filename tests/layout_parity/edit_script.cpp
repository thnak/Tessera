// SPDX-License-Identifier: MIT

#include "edit_script.hpp"
#include "parity_builders.hpp"
#include "parity_format.hpp"

#include <random>
#include <utility>

namespace tessera::layout_parity {

namespace {

using ui::layout::LayoutInput;

LeafSpec random_leaf(std::mt19937& rng, Family family) {
    const auto pick = [&](std::size_t bound) { return static_cast<std::size_t>(rng() % bound); };
    LeafSpec leaf;
    leaf.width = 5.0f + static_cast<float>(pick(30));
    leaf.height = 5.0f + static_cast<float>(pick(30));
    leaf.absolute = pick(family == Family::Column ? 10 : 12) == 0;
    leaf.kids = family == Family::Column ? static_cast<int>(pick(3) == 0 ? pick(6) : 0) : 0;
    return leaf;
}

ItemSpec random_item(std::mt19937& rng, Family family, std::uint64_t key, bool initial) {
    const auto pick = [&](std::size_t bound) { return static_cast<std::size_t>(rng() % bound); };
    ItemSpec item;
    item.key = key;
    const std::size_t leaves = pick(initial ? 4 : 3);
    for (std::size_t i = 0; i < leaves; ++i) {
        item.leaves.push_back(LeafSpec{20.0f + static_cast<float>(i) * 5.0f, 12.0f, false, 0});
    }
    if (initial) {
        if (family == Family::Column) {
            const std::size_t kind = pick(10);
            item.mode = kind == 0 ? 2 : (kind == 1 ? 1 : (kind == 2 ? 3 : 0));
            item.height = 20.0f + static_cast<float>(pick(40));
            item.margin = pick(4) == 0 ? 1.0f + static_cast<float>(pick(4)) : 0.0f;
        } else {
            const std::size_t kind = pick(20);
            item.mode = kind == 0 ? 1 : (kind == 1 ? 2 : (kind == 2 ? 3 : (kind == 3 ? 4 : 0)));
            item.width = 30.0f + static_cast<float>(pick(60));
            item.height = 20.0f + static_cast<float>(pick(40));
            item.margin = pick(4) == 0 ? 1.0f + static_cast<float>(pick(4)) : 0.0f;
        }
        item.wrapped = pick(2) == 0;
    } else {
        item.mode =
            pick(family == Family::Column ? 4 : 6) == 0 ? (family == Family::Column ? 2 : 1) : 0;
        item.width = 30.0f + static_cast<float>(pick(60));
        item.height = 20.0f + static_cast<float>(pick(40));
        item.wrapped = pick(2) == 0;
    }
    return item;
}

LayoutInput leaf_input(const LeafSpec& leaf, std::uint64_t id) {
    const std::string width = std::to_string(static_cast<int>(leaf.width)) + "px";
    const std::string height = std::to_string(static_cast<int>(leaf.height)) + "px";
    LayoutInput node = box({{"width", width.c_str()}, {"height", height.c_str()}}, {}, id);
    if (leaf.absolute) {
        node.style.set("position", "absolute");
        node.style.set("left", "3px");
        node.style.set("top", "4px");
    }
    if (leaf.kids > 0) {
        node.style.set("display", "flex");
        node.style.set("flex-direction", "column");
    }
    for (int k = 0; k < leaf.kids; ++k) {
        const std::string kid_height = std::to_string(4 + k % 3) + "px";
        node.children.push_back(
            box({{"height", kid_height.c_str()}}, {}, id + 1 + static_cast<std::uint64_t>(k)));
    }
    return node;
}

std::string px(float value) {
    return std::to_string(static_cast<int>(value)) + "px";
}

LayoutInput item_input(const Model& model, const ItemSpec& item) {
    const std::uint64_t id = 1000000ULL * (item.key + 1);
    const bool column = model.family == Family::Column;
    LayoutInput node =
        box({{"display", "flex"}, {"flex-shrink", "0"}, {"position", "relative"}}, {}, id);
    node.style.set("flex-direction", column ? "row" : "column");
    const std::string margin = px(item.margin);
    node.style.set(column ? "margin-bottom" : "margin-right", margin);
    if (column) {
        switch (item.mode) {
        case 0:
            node.style.set("height", px(item.height));
            break;
        case 1:
            node.style.set("height", px(item.height));
            node.style.set("width", px(item.width));
            break;
        case 3:
            node.style.set("height", px(item.height));
            node.style.set("flex-grow", "1");
            break;
        default:
            break;
        }
    } else {
        switch (item.mode) {
        case 1:
            node.style.set("height", px(item.height));
            break;
        case 2:
            node.style.set("width", px(item.width));
            node.style.set("height", px(item.height));
            node.style.set("flex-grow", "1");
            break;
        case 3:
            node.style.set("width", px(item.width));
            node.style.set("height", px(item.height));
            node.style.set("align-self", "baseline");
            break;
        case 4:
            node.style.set("width", px(item.width));
            node.style.set("height", px(item.height));
            node.style.set("align-self", "center");
            break;
        default:
            node.style.set("width", px(item.width));
            node.style.set("height", px(item.height));
            break;
        }
    }
    for (std::size_t i = 0; i < item.leaves.size(); ++i) {
        node.children.push_back(leaf_input(item.leaves[i], id + 10 + 10 * i));
    }
    if (!item.wrapped) {
        return node;
    }
    return box({{"display", "contents"}}, {std::move(node)}, id + 1);
}

const char* align_name(int value) {
    switch (value) {
    case 1:
        return "baseline";
    case 2:
        return "stretch";
    case 3:
        return "center";
    default:
        return "flex-start";
    }
}

} // namespace

EditScript generate_script(unsigned seed, Family family, std::size_t steps) {
    std::mt19937 rng(seed);
    const auto pick = [&](std::size_t bound) { return static_cast<std::size_t>(rng() % bound); };
    EditScript script;
    script.seed = seed;
    Model& model = script.initial;
    model.family = family;
    const std::size_t initial = 20 + pick(120);
    for (std::size_t i = 0; i < initial; ++i) {
        model.items.push_back(random_item(rng, family, model.next_key++, true));
    }
    if (family == Family::Column) {
        if (pick(3) == 0) {
            model.body_size = 200.0f + static_cast<float>(pick(400));
        }
    } else {
        model.root_width = 4000.0f;
        model.body_size = 300.0f;
        if (pick(4) == 0) {
            model.body_align_items = 1;
        }
        if (pick(5) == 0) {
            model.body_wrap = true;
            model.body_size = 1000.0f;
        }
    }

    Model running = model;
    const std::size_t kinds = family == Family::Column ? 14 : 16;
    for (std::size_t step = 0; step < steps; ++step) {
        std::vector<Op> ops;
        const std::size_t edits = 1 + pick(3);
        for (std::size_t e = 0; e < edits; ++e) {
            if (running.items.empty()) {
                break;
            }
            Op op;
            op.item = pick(running.items.size());
            const ItemSpec& item = running.items[op.item];
            switch (pick(kinds)) {
            case 0:
            case 1:
            case 2:
                op.kind = OpKind::Noop;
                break;
            case 3:
                op.kind = OpKind::AddLeaf;
                op.leaf = random_leaf(rng, family);
                break;
            case 4:
                op.kind = item.leaves.empty() ? OpKind::Noop : OpKind::RemoveLeaf;
                break;
            case 5:
                if (item.leaves.empty()) {
                    op.kind = OpKind::Noop;
                } else {
                    op.kind = OpKind::SetLeafSize;
                    op.leaf_index = pick(item.leaves.size());
                    op.a = 5.0f + static_cast<float>(pick(family == Family::Column ? 40 : 35));
                }
                break;
            case 6:
                op.kind = OpKind::SetItemSize;
                op.a = (family == Family::Column ? 20.0f : 30.0f) +
                       static_cast<float>(pick(family == Family::Column ? 40 : 60));
                break;
            case 7:
                op.kind = OpKind::InsertItem;
                op.inserted = random_item(rng, family, running.next_key, false);
                break;
            case 8:
                op.kind = running.items.size() > 3 ? OpKind::RemoveItem : OpKind::Noop;
                break;
            case 9:
                op.kind = OpKind::SetRootWidth;
                op.a = family == Family::Column ? (pick(2) == 0 ? 300.0f : 360.0f) : 4000.0f;
                break;
            case 10:
                if (item.leaves.empty()) {
                    op.kind = OpKind::Noop;
                } else {
                    op.kind = OpKind::ToggleAbsolute;
                    op.leaf_index = pick(item.leaves.size());
                }
                break;
            case 11:
            case 12:
                op.kind = OpKind::Noop; // a nested kid is touched: nothing changes in the model
                if (!item.leaves.empty()) {
                    static_cast<void>(pick(item.leaves.size()));
                }
                break;
            default:
                op.kind = OpKind::Noop;
                break;
            }
            apply(running, op);
            ops.push_back(std::move(op));
        }
        script.steps.push_back(std::move(ops));
    }
    return script;
}

void apply(Model& model, const Op& op) {
    const bool column = model.family == Family::Column;
    switch (op.kind) {
    case OpKind::Noop:
        break;
    case OpKind::AddLeaf:
        model.items[op.item].leaves.push_back(op.leaf);
        break;
    case OpKind::RemoveLeaf:
        model.items[op.item].leaves.pop_back();
        break;
    case OpKind::SetLeafSize: {
        LeafSpec& leaf = model.items[op.item].leaves[op.leaf_index];
        (column ? leaf.height : leaf.width) = op.a;
        break;
    }
    case OpKind::SetItemSize: {
        ItemSpec& item = model.items[op.item];
        (column ? item.height : item.width) = op.a;
        break;
    }
    case OpKind::InsertItem:
        model.items.insert(model.items.begin() + static_cast<std::ptrdiff_t>(op.item), op.inserted);
        model.next_key = op.inserted.key + 1;
        break;
    case OpKind::RemoveItem:
        model.items.erase(model.items.begin() + static_cast<std::ptrdiff_t>(op.item));
        break;
    case OpKind::SetRootWidth:
        model.root_width = op.a;
        break;
    case OpKind::ToggleAbsolute: {
        LeafSpec& leaf = model.items[op.item].leaves[op.leaf_index];
        leaf.absolute = !leaf.absolute;
        break;
    }
    }
}

LayoutInput build_input(const Model& model) {
    const bool column = model.family == Family::Column;
    LayoutInput body = box({{"display", "flex"}}, {}, 2);
    body.style.set("flex-direction", column ? "column" : "row");
    body.style.set("flex-wrap", model.body_wrap ? "wrap" : "nowrap");
    if (model.body_size >= 0.0f) {
        body.style.set("height", px(model.body_size));
    }
    if (model.body_padding_percent > 0.0f) {
        body.style.set("padding-left",
                       std::to_string(static_cast<int>(model.body_padding_percent)) + "%");
    }
    if (!column) {
        body.style.set("align-items", align_name(model.body_align_items));
    }
    for (const ItemSpec& item : model.items) {
        body.children.push_back(item_input(model, item));
    }
    const std::string width = px(model.root_width);
    LayoutInput root = box({{"display", "flex"}, {"flex-direction", "column"}}, {}, 1);
    root.style.set("width", width);
    root.children.push_back(std::move(body));
    return root;
}

ui::layout::LayoutViewport viewport_for(Family family) {
    return family == Family::Column ? ui::layout::LayoutViewport{400.0f, 600.0f}
                                    : ui::layout::LayoutViewport{600.0f, 400.0f};
}

std::string describe(const EditScript& script) {
    std::string out = "seed " + std::to_string(script.seed) + " items " +
                      std::to_string(script.initial.items.size()) + " root_width " +
                      quantize(script.initial.root_width) + " body " +
                      quantize(script.initial.body_size) + " wrap " +
                      std::to_string(script.initial.body_wrap) + " align " +
                      std::to_string(script.initial.body_align_items) + "\n";
    for (const ItemSpec& item : script.initial.items) {
        out += " item " + std::to_string(item.key) + " m" + std::to_string(item.mode) + " " +
               quantize(item.width) + "x" + quantize(item.height) + " mg" + quantize(item.margin) +
               (item.wrapped ? " wrapped" : "") + " leaves";
        for (const LeafSpec& leaf : item.leaves) {
            out += " " + quantize(leaf.width) + "x" + quantize(leaf.height) +
                   (leaf.absolute ? "a" : "") + "k" + std::to_string(leaf.kids);
        }
        out += "\n";
    }
    std::size_t index = 0;
    for (const std::vector<Op>& step : script.steps) {
        out += "step " + std::to_string(index++) + ":";
        for (const Op& op : step) {
            out += " " + std::to_string(static_cast<int>(op.kind)) + "@" + std::to_string(op.item) +
                   "/" + std::to_string(op.leaf_index) + "/" + quantize(op.a);
            if (op.kind == OpKind::AddLeaf) {
                out += "{" + quantize(op.leaf.width) + "x" + quantize(op.leaf.height) +
                       (op.leaf.absolute ? "a" : "") + "k" + std::to_string(op.leaf.kids) + "}";
            }
            if (op.kind == OpKind::InsertItem) {
                out += "{key" + std::to_string(op.inserted.key) + " m" +
                       std::to_string(op.inserted.mode) + " " + quantize(op.inserted.width) + "x" +
                       quantize(op.inserted.height) + (op.inserted.wrapped ? " w" : "") + " L" +
                       std::to_string(op.inserted.leaves.size()) + "}";
            }
        }
        out += "\n";
    }
    return out;
}

} // namespace tessera::layout_parity
