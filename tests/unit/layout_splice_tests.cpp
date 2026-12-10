// SPDX-License-Identifier: MIT
//
// The incremental box path across structural changes (ADR-089 slice 3) against the from-scratch
// one. Like layout_splice_tests, but the apply is allowed to stay incremental after a node was
// inserted or removed whenever `structure_changes_covered` says the result lists every inserted
// node (the host's rule), and the edits are mostly structural: inserts at a random position,
// removals of any child (subtrees too), added containers, a node replaced by a twin with the same
// id and the same box (which the result cannot list, so the apply must fall back), and reordering.
// After every edit the scene must hold exactly the bounds and text-fit facts of a fresh engine and
// a full `apply_layout`, and the patched result must have the reference's boxes in the reference's
// order.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/apply_layout.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/layout/layout_scheduler.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace tessera::ui;
using layout::LayoutEngine;
using layout::LayoutInput;
using layout::LayoutScheduler;
using layout::LayoutViewport;

struct Model {
    std::uint64_t id = 0;
    std::string text;
    std::string width;
    std::string height;
    std::string padding;
    std::string display;
    bool column = false;
    std::vector<Model> kids;
};

struct Rng {
    std::uint64_t state = 0x2545F4914F6CDD1DULL;
    std::uint32_t next(std::uint32_t bound) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::uint32_t>((state >> 33) % bound);
    }
};

std::uint64_t g_next_id = 1;

Model leaf(Rng& rng) {
    Model m;
    m.id = g_next_id++;
    m.text = std::string(1 + rng.next(30), static_cast<char>('a' + rng.next(26)));
    return m;
}

Model container(Rng& rng, int leaves) {
    Model m;
    m.id = g_next_id++;
    m.display = "flex";
    m.column = rng.next(2) == 0;
    for (int i = 0; i < leaves; ++i) {
        m.kids.push_back(leaf(rng));
    }
    return m;
}

LayoutInput build_input(const Model& m) {
    LayoutInput in;
    in.id = m.id;
    in.set_text(m.text);
    if (!m.display.empty()) {
        in.style.set("display", m.display);
        in.style.set("flex-direction", m.column ? "column" : "row");
    }
    if (!m.width.empty()) {
        in.style.set("width", m.width);
    }
    if (!m.height.empty()) {
        in.style.set("height", m.height);
    }
    if (!m.padding.empty()) {
        in.style.set("padding-left", m.padding);
    }
    for (const Model& kid : m.kids) {
        in.children.push_back(build_input(kid));
    }
    return in;
}

std::unique_ptr<Node> build_nodes(const Model& m) {
    auto node = std::make_unique<Node>(m.id);
    for (const Model& kid : m.kids) {
        node->add_child(build_nodes(kid));
    }
    return node;
}

Node* find(Node& n, std::uint64_t id) {
    if (n.id() == id) {
        return &n;
    }
    for (const auto& kid : n.children()) {
        if (Node* hit = find(*kid, id)) {
            return hit;
        }
    }
    return nullptr;
}

void collect(Model& m, std::vector<Model*>& out) {
    out.push_back(&m);
    for (Model& kid : m.kids) {
        collect(kid, out);
    }
}

// The displays of the models from the root down to `id`, for a failure message.
bool path_displays(const Model& m, std::uint64_t id, std::string& out) {
    out += m.display.empty() ? "-" : m.display;
    if (m.id == id) {
        return true;
    }
    out += ">";
    for (const Model& kid : m.kids) {
        const std::size_t keep = out.size();
        if (path_displays(kid, id, out)) {
            return true;
        }
        out.resize(keep);
    }
    return false;
}

bool same_scene(const Node& a, const Node& b, int& mismatches) {
    const auto& x = a.bounds();
    const auto& y = b.bounds();
    if (a.id() != b.id() || x.x != y.x || x.y != y.y || x.width != y.width ||
        x.height != y.height || a.text_fits_box() != b.text_fits_box() ||
        a.children().size() != b.children().size()) {
        ++mismatches;
        tessera::testing::err() << "node " << a.id() << " differs: (" << x.x << "," << x.y << ","
                                << x.width << "," << x.height << ") fit " << a.text_fits_box()
                                << " vs (" << y.x << "," << y.y << "," << y.width << "," << y.height
                                << ") fit " << b.text_fits_box() << "\n";
        return false;
    }
    for (std::size_t i = 0; i < a.children().size(); ++i) {
        if (!same_scene(*a.children()[i], *b.children()[i], mismatches)) {
            return false;
        }
    }
    return true;
}

} // namespace

int main() {
    Rng rng;
    Model root;
    root.id = g_next_id++;
    root.display = "block";
    for (int i = 0; i < 6; ++i) {
        Model c = container(rng, 3 + static_cast<int>(rng.next(4)));
        c.kids.push_back(container(rng, 2 + static_cast<int>(rng.next(3)))); // a nested container
        root.kids.push_back(std::move(c));
    }

    LayoutEngine engine;
    LayoutScheduler scheduler(engine);
    std::unique_ptr<Node> scene = build_nodes(root);
    std::vector<const Node*> resized;
    const Node* applied_root = nullptr;
    std::uint64_t applied_epoch = 0;
    std::uint64_t applied_token = 0;
    LayoutViewport viewport{800.0f, 600.0f, 1.0f};

    int incremental_steps = 0;
    int partial_applies = 0;
    constexpr int kSteps = 600;
    layout::StructureCoverScratch cover;
    int spliced_steps = 0;
    int by_op_patched[16] = {};
    int by_op_fallback[16] = {};
    int fallback_after_structure = 0;
    for (int step = 0; step < kSteps; ++step) {
        std::vector<Model*> all;
        collect(root, all);
        const std::uint32_t op = rng.next(16);
        Model* target = all[rng.next(static_cast<std::uint32_t>(all.size()))];
        switch (op) {
        case 0:
            if (target->kids.empty()) {
                target->text = std::string(1 + rng.next(60), 'x');
            }
            break;
        case 1:
            target->width = std::to_string(30 + rng.next(300)) + "px";
            break;
        case 2:
            target->height = std::to_string(10 + rng.next(120)) + "px";
            break;
        case 3:
            target->padding = std::to_string(rng.next(20)) + "px";
            break;
        case 4:
            if (target != &root) {
                target->display = target->display == "none" ? "flex" : "none";
            }
            break;
        case 5:
            if (!target->kids.empty() || target == &root) {
                Model added = leaf(rng);
                Node* parent = find(*scene, target->id);
                parent->add_child(build_nodes(added));
                target->kids.push_back(std::move(added));
            }
            break;
        case 6:
            if (!target->kids.empty() && target->kids.back().kids.empty()) {
                const std::uint64_t gone = target->kids.back().id;
                Node* parent = find(*scene, target->id);
                Node* child = find(*scene, gone);
                (void)parent->remove_child(*child);
                target->kids.pop_back();
            }
            break;
        case 7:
            viewport.width = viewport.width == 800.0f ? 640.0f : 800.0f;
            break;
        case 9:
            if (target->kids.size() >= 2) {
                Node* parent = find(*scene, target->id);
                Node* first = find(*scene, target->kids.front().id);
                std::unique_ptr<Node> taken = parent->remove_child(*first);
                parent->insert_child(parent->children().size(), std::move(taken));
                std::rotate(target->kids.begin(), target->kids.begin() + 1, target->kids.end());
            }
            break;
        case 10: // insert a leaf at a random position
            if (!target->kids.empty() || target == &root) {
                Model added = leaf(rng);
                const std::size_t at =
                    rng.next(static_cast<std::uint32_t>(target->kids.size() + 1));
                Node* parent = find(*scene, target->id);
                parent->insert_child(at, build_nodes(added));
                target->kids.insert(target->kids.begin() + static_cast<std::ptrdiff_t>(at),
                                    std::move(added));
            }
            break;
        case 11: // remove any child, a whole subtree included
        case 12:
            if (!target->kids.empty()) {
                const std::size_t at = rng.next(static_cast<std::uint32_t>(target->kids.size()));
                Node* parent = find(*scene, target->id);
                Node* child = find(*scene, target->kids[at].id);
                (void)parent->remove_child(*child);
                target->kids.erase(target->kids.begin() + static_cast<std::ptrdiff_t>(at));
            }
            break;
        case 13: // add a container with a few leaves
            if (!target->kids.empty() || target == &root) {
                Model added = container(rng, 2 + static_cast<int>(rng.next(3)));
                Node* parent = find(*scene, target->id);
                parent->add_child(build_nodes(added));
                target->kids.push_back(std::move(added));
            }
            break;
        case 14: // replace a leaf by a twin: same id, same box
            if (!target->kids.empty() && target->kids.front().kids.empty()) {
                Node* parent = find(*scene, target->id);
                Node* child = find(*scene, target->kids.front().id);
                (void)parent->remove_child(*child);
                parent->insert_child(0, build_nodes(target->kids.front()));
            }
            break;
        case 15: // several gaps and several inserts in one step: the batched splice of one parent
            if (target->kids.size() >= 3 || target == &root) {
                Node* parent = find(*scene, target->id);
                for (std::size_t at = target->kids.size(); at-- > 0;) {
                    if (at % 2 == 0) {
                        continue;
                    }
                    Node* child = find(*scene, target->kids[at].id);
                    (void)parent->remove_child(*child);
                    target->kids.erase(target->kids.begin() + static_cast<std::ptrdiff_t>(at));
                }
                for (int added_count = 0; added_count < 3; ++added_count) {
                    Model added = leaf(rng);
                    const std::size_t at =
                        rng.next(static_cast<std::uint32_t>(target->kids.size() + 1));
                    parent->insert_child(at, build_nodes(added));
                    target->kids.insert(target->kids.begin() + static_cast<std::ptrdiff_t>(at),
                                        std::move(added));
                }
            }
            break;
        default:
            break; // no edit: a cache hit
        }

        const LayoutInput input = build_input(root);
        const layout::LayoutResult& result = scheduler.update(input, viewport, true);
        const bool structure_moved = applied_epoch != scene_structure_epoch();
        bool base_valid =
            applied_root == scene.get() && applied_token != 0 && applied_token == result.token;
        if (base_valid && structure_moved) {
            base_valid = layout::structure_changes_covered(result, applied_epoch, cover);
        }
        const bool all_changed = result.changed_all;
        const std::size_t changed_count = result.changed.size();
        const layout::LayoutApplyResult applied =
            layout::apply_layout_changes(result, *scene, resized, base_valid);
        if (structure_moved && !base_valid) {
            ++fallback_after_structure;
        }
        if (structure_moved) {
            ++(base_valid ? by_op_patched : by_op_fallback)[op];
        }
        applied_root = scene.get();
        applied_token = result.token;
        if (!all_changed && base_valid) {
            ++incremental_steps;
            if (structure_moved) {
                ++spliced_steps;
            }
            if (applied.applied < all.size()) {
                ++partial_applies;
            }
            if (applied.applied != changed_count) {
                tessera::testing::err() << "step " << step << ": applied " << applied.applied
                                        << " != changed " << changed_count << "\n";
                return 2;
            }
        }

        // The reference: a fresh engine, a fresh scene, the full apply.
        LayoutEngine reference_engine;
        const layout::LayoutResult reference = reference_engine.layout(input, viewport);
        std::unique_ptr<Node> expected = build_nodes(root);
        layout::apply_layout(reference, *expected);
        // Building the reference scene creates nodes, which moves the global epoch; the scene under
        // test is untouched by that, so the epoch it was applied at is the one after.
        applied_epoch = scene_structure_epoch();
        int mismatches = 0;
        if (!same_scene(*scene, *expected, mismatches)) {
            std::string chain;
            tessera::testing::err() << "layout_splice: step " << step << " op " << op
                                    << " diverged from the from-scratch layout\n";
            tessera::testing::err()
                << "target " << target->id << " displays "
                << (path_displays(root, target->id, chain) ? chain : "?")
                << " incremental=" << !all_changed << " base_valid=" << base_valid
                << " moved=" << structure_moved << "\n";
            return 1;
        }
        bool same_boxes = result.boxes.size() == reference.boxes.size();
        for (std::size_t i = 0; same_boxes && i < result.boxes.size(); ++i) {
            const layout::LayoutBox& got = result.boxes[i];
            const layout::LayoutBox& want = reference.boxes[i];
            same_boxes = got.id == want.id && got.bounds.x == want.bounds.x &&
                         got.bounds.y == want.bounds.y && got.bounds.width == want.bounds.width &&
                         got.bounds.height == want.bounds.height && got.text_fit == want.text_fit;
        }
        // The subtree counts a consumer steps over unchanged subtrees with must add up.
        for (std::size_t i = 0; same_boxes && !result.changed_all && i < result.boxes.size();) {
            same_boxes = result.subtree_boxes[i] >= 1;
            ++i;
        }
        if (!same_boxes) {
            tessera::testing::err() << "layout_splice: step " << step << " op " << op
                                    << " boxes differ from the from-scratch result\n";
            return 6;
        }
        if (result.boxes.size() != reference.boxes.size()) {
            tessera::testing::err()
                << "layout_splice: step " << step << " box count " << result.boxes.size() << " vs "
                << reference.boxes.size() << "\n";
            return 3;
        }
    }
    for (int i = 0; i < 16; ++i) {
        if (by_op_patched[i] + by_op_fallback[i] != 0) {
            tessera::testing::out() << "op " << i << ": " << by_op_patched[i] << " incremental, "
                                    << by_op_fallback[i] << " full\n";
        }
    }
    if (spliced_steps < kSteps / 15 || fallback_after_structure == 0) {
        tessera::testing::err() << "layout_splice: the splice path barely ran (" << spliced_steps
                                << " incremental applies after a structural change, "
                                << fallback_after_structure << " fallbacks)\n";
        return 5;
    }
    if (incremental_steps < kSteps / 4 || partial_applies < kSteps / 8) {
        tessera::testing::err() << "layout_splice: the incremental path barely ran ("
                                << incremental_steps << " incremental, " << partial_applies
                                << " partial of " << kSteps << ")\n";
        return 4;
    }
    tessera::testing::out() << "layout_splice: ok (" << incremental_steps << " incremental, "
                            << partial_applies << " partial, " << spliced_steps
                            << " after a structural change, " << fallback_after_structure
                            << " fallbacks)\n";
    return 0;
}
