// SPDX-License-Identifier: MIT
//
// Randomized structure changes against AppHost::verify_incremental(): after every frame, the style
// and layout the incremental paths left in place must equal what a from-scratch pass computes.
//
// The incremental paths are caches keyed on the scene's shape and on dirty flags, and a cache can
// only be shown right by a tree it was not written against. A hand-built scene exercises the cases
// its author thought of; a seeded random walk over insert, remove, move, class change and inline
// style reaches the ones nobody did (a node freed and its address reused, a move between parents,
// several changes in one frame, an insert at index 0). Seeds are fixed, so a failure names a seed
// and a step and reproduces exactly. Headless: ManualClock and a paint sink that counts.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;

class NullSink final : public tessera::ui::paint::PaintSink {
public:
    void fill_rect(const tessera::rendering::rhi::Rect&,
                   const tessera::rendering::rhi::Color&) override {}
    void fill_rounded_rect(const tessera::rendering::rhi::Rect&,
                           const tessera::rendering::rhi::Color&, float) override {}
};

// Rules that stay inside a subtree, and a sheet that does not: `+` and :first-child read siblings,
// which turns every incremental path that depends on locality off (`subtree_local`).
constexpr const char* kLocalCss = R"(
.box { display: flex; flex-direction: column; padding: 2px; width: 120px; }
.box .row { margin: 1px; }
.row { height: 10px; background-color: #123456; }
.wide { width: 80px; }
.tall { height: 30px; }
.row.tall { background-color: #654321; }
)";
constexpr const char* kSiblingCss = R"(
.box { display: flex; flex-direction: column; padding: 2px; width: 120px; }
.row { height: 10px; background-color: #123456; }
.row + .row { margin-top: 3px; }
.row:first-child { height: 14px; }
.wide { width: 80px; }
.tall { height: 30px; }
)";

// MSVC deprecates getenv (C4996 is an error here), so the read goes through one helper.
std::string env_text(const char* name) {
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t length = 0;
    std::string text;
    if (_dupenv_s(&value, &length, name) == 0 && value != nullptr) {
        text = value;
        std::free(value);
    }
    return text;
#else
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string{};
#endif
}

unsigned allowed_mask() {
    static const unsigned mask = [] {
        const std::string text = env_text("TESSERA_FUZZ_MASK");
        return !text.empty() ? static_cast<unsigned>(std::strtoul(text.c_str(), nullptr, 0))
                             : 0x7FU;
    }();
    return mask == 0 ? 0x7FU : mask;
}

// xorshift32: deterministic and independent of the standard library's distributions.
struct Rng {
    std::uint32_t state;
    std::uint32_t next() {
        state ^= state << 13U;
        state ^= state >> 17U;
        state ^= state << 5U;
        return state;
    }
    std::size_t below(std::size_t n) {
        return n == 0 ? 0 : next() % n;
    }
};

// Inline declarations borrow their text, so the values are literals that outlive every node.
constexpr const char* kInlineWidths[] = {"20px", "45px", "60px", "75px", "90px", "110px"};

struct Scene {
    explicit Scene(std::uint32_t seed)
        : rng{seed * 2654435761U + 1U} {
        root.set_element_kind("div");
        root.set_class_name("box");
        for (int i = 0; i < 4; ++i) {
            root.add_child(make_leaf());
        }
    }

    std::unique_ptr<Node> make_leaf() {
        auto leaf = std::make_unique<Node>(next_id++);
        leaf->set_element_kind("div");
        leaf->set_class_name(pick_class());
        return leaf;
    }
    std::unique_ptr<Node> make_container() {
        auto box = std::make_unique<Node>(next_id++);
        box->set_element_kind("div");
        box->set_class_name("box");
        const std::size_t kids = 1 + rng.below(3);
        for (std::size_t i = 0; i < kids; ++i) {
            box->add_child(make_leaf());
        }
        return box;
    }
    const char* pick_class() {
        static constexpr const char* kClasses[] = {"row",           "row wide", "row tall",
                                                   "row wide tall", "box",      "box wide"};
        return kClasses[rng.below(sizeof(kClasses) / sizeof(kClasses[0]))];
    }

    void collect(Node& node, std::vector<Node*>& out) {
        out.push_back(&node);
        for (const auto& child : node.children()) {
            collect(*child, out);
        }
    }
    static bool within(const Node& ancestor, const Node* node) {
        for (; node != nullptr; node = node->parent()) {
            if (node == &ancestor) {
                return true;
            }
        }
        return false;
    }

    // One random change. Returns a short name, for the failure message.
    const char* step() {
        std::vector<Node*> all;
        collect(root, all);
        Node& target = *all[rng.below(all.size())];
        // TESSERA_FUZZ_MASK picks which of the seven changes may run (bit i = change i), so a
        // failing seed can be narrowed to the change that causes it. Default: all.
        std::size_t kind = rng.below(7);
        while (((allowed_mask() >> kind) & 1U) == 0U) {
            kind = (kind + 1) % 7;
        }
        switch (kind) {
        case 0: { // insert a leaf at a random index
            const std::size_t at = rng.below(target.children().size() + 1);
            target.insert_child(at, make_leaf());
            return "insert leaf";
        }
        case 1: { // insert a container
            target.insert_child(rng.below(target.children().size() + 1), make_container());
            return "insert container";
        }
        case 2: { // remove (never the root)
            if (&target == &root || target.parent() == nullptr) {
                return "remove skipped";
            }
            (void)target.parent()->remove_child(target);
            return "remove";
        }
        case 3: { // move into another parent, never into its own subtree
            if (&target == &root || target.parent() == nullptr) {
                return "move skipped";
            }
            std::vector<Node*> parents;
            for (Node* candidate : all) {
                if (!within(target, candidate)) {
                    parents.push_back(candidate);
                }
            }
            Node& to = *parents[rng.below(parents.size())];
            std::unique_ptr<Node> moved = target.parent()->remove_child(target);
            to.insert_child(rng.below(to.children().size() + 1), std::move(moved));
            return "move";
        }
        case 4:
            target.set_class_name(pick_class());
            return "class";
        case 5:
            (void)target.set_inline_style_text("width", kInlineWidths[rng.below(6)]);
            return "inline width";
        default: { // remove, then add a fresh node: the allocator may hand the old address back
            if (&target == &root || target.parent() == nullptr) {
                return "churn skipped";
            }
            Node* parent = target.parent();
            (void)parent->remove_child(target);
            parent->add_child(make_leaf());
            return "churn";
        }
        }
    }

    Node root{1};
    Rng rng;
    std::uint64_t next_id = 100;
};

// Runs `steps` frames of 1-3 changes each. Returns an empty string, or what went wrong.
std::string run(const char* css, std::uint32_t seed, int steps) {
    Scene scene(seed);
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    tessera::app::HostConfig config;
    config.width = 320.0f;
    config.height = 400.0f;
    tessera::app::AppHost host(scene.root, compile_stylesheet(css), loop, config);
    NullSink sink;

    for (int frame = -1; frame < steps; ++frame) {
        std::string what;
        if (frame >= 0) {
            const std::size_t changes = 1 + scene.rng.below(3);
            for (std::size_t i = 0; i < changes; ++i) {
                what += std::string(i == 0 ? "" : ", ") + scene.step();
            }
        }
        (void)host.begin_frame(1.0 / 60.0);
        if (const auto difference = host.verify_incremental()) {
            return "seed " + std::to_string(seed) + ", frame " + std::to_string(frame) + " (" +
                   what + "): " + *difference;
        }
        (void)host.paint(sink);
        host.end_frame();
    }
    return {};
}

} // namespace

int main() {
    int failures = 0;
    // TESSERA_FUZZ_SEEDS raises the seed count for a longer soak; the registered test stays short.
    const std::string seeds_text = env_text("TESSERA_FUZZ_SEEDS");
    const std::uint32_t seeds =
        !seeds_text.empty()
            ? static_cast<std::uint32_t>(std::strtoul(seeds_text.c_str(), nullptr, 0))
            : 24U;
    const std::string only = env_text("TESSERA_FUZZ_SEED");
    for (const char* css : {kLocalCss, kSiblingCss}) {
        for (std::uint32_t seed = 1; seed <= seeds; ++seed) {
            if (!only.empty() &&
                seed != static_cast<std::uint32_t>(std::strtoul(only.c_str(), nullptr, 0))) {
                continue;
            }
            const std::string problem = run(css, seed, 60);
            if (!problem.empty()) {
                tessera::testing::err()
                    << "structure_fuzz [" << (css == kLocalCss ? "local" : "sibling") << " sheet] "
                    << problem << "\n";
                ++failures;
            }
        }
    }
    return failures == 0 ? 0 : 1;
}
