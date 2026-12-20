// SPDX-License-Identifier: MIT
//
// The incremental box path (docs/design/performance-findings.md 3.4i) against the from-scratch one:
// a scene kept up to date by `LayoutScheduler` + `apply_layout_changes` must hold exactly the
// bounds and text-fit facts a fresh engine and a full `apply_layout` give, after every edit of a
// random sequence (text, sizes, padding, display, added and removed nodes, reordering, viewport).

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/apply_layout.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/layout/layout_scheduler.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"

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

bool same_scene(const Node& a, const Node& b, int& mismatches) {
    const auto& x = a.bounds();
    const auto& y = b.bounds();
    if (a.id() != b.id() || x.x != y.x || x.y != y.y || x.width != y.width ||
        x.height != y.height || a.text_fits_box() != b.text_fits_box() ||
        a.used_content_width() != b.used_content_width() ||
        a.used_content_height() != b.used_content_height() ||
        a.children().size() != b.children().size()) {
        ++mismatches;
        tessera::testing::err() << "node " << a.id() << " differs: (" << x.x << "," << x.y << ","
                                << x.width << "," << x.height << ") fit " << a.text_fits_box()
                                << " content " << a.used_content_width() << "x"
                                << a.used_content_height() << " vs (" << y.x << "," << y.y << ","
                                << y.width << "," << y.height << ") fit " << b.text_fits_box()
                                << " content " << b.used_content_width() << "x"
                                << b.used_content_height() << "\n";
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
    constexpr int kSteps = 400;
    for (int step = 0; step < kSteps; ++step) {
        std::vector<Model*> all;
        collect(root, all);
        const std::uint32_t op = rng.next(11);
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
        default:
            break; // no edit: a cache hit
        }

        const LayoutInput input = build_input(root);
        const layout::LayoutResult& result = scheduler.update(input, viewport, true);
        const bool base_valid = applied_root == scene.get() &&
                                applied_epoch == scene_structure_epoch() && applied_token != 0 &&
                                applied_token == result.token;
        const bool all_changed = result.changed_all;
        const std::size_t changed_count = result.changed.size();
        const layout::LayoutApplyResult applied =
            layout::apply_layout_changes(result, *scene, resized, base_valid);
        applied_root = scene.get();
        applied_token = result.token;
        if (!all_changed && base_valid) {
            ++incremental_steps;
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
            tessera::testing::err() << "layout_incremental: step " << step << " op " << op
                                    << " diverged from the from-scratch layout\n";
            return 1;
        }
        if (result.boxes.size() != reference.boxes.size()) {
            tessera::testing::err()
                << "layout_incremental: step " << step << " box count " << result.boxes.size()
                << " vs " << reference.boxes.size() << "\n";
            return 3;
        }
    }
    if (incremental_steps < kSteps / 4 || partial_applies < kSteps / 8) {
        tessera::testing::err() << "layout_incremental: the incremental path barely ran ("
                                << incremental_steps << " incremental, " << partial_applies
                                << " partial of " << kSteps << ")\n";
        return 4;
    }
    tessera::testing::out() << "layout_incremental: ok (" << incremental_steps << " incremental, "
                            << partial_applies << " partial)\n";
    return 0;
}
