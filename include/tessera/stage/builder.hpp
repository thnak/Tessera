// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/stage/catalog.hpp"
#include "tessera/stage/frame.hpp"
#include "tessera/stage/scene.hpp"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace tessera::diagnostics {
class TraceRecorder;
}

// The element surface of Stage (ADR-126 slice 1): a tree of catalog elements with typed props, what
// the TSX front end and the evaluator produce, is validated against the catalog and turned into
// StageScene commands. This is the one scene runtime both the generated C++ and the evaluator
// drive, so a differential test reduces to comparing scene dumps. No imperative frame API exists
// here (ADR-090): a scene is the value of the tree.

namespace tessera::stage {

// A prop value as the front end hands it over: numbers for numbers, booleans (0 or 1) and vectors;
// text for text, colors and tier names.
struct PropValue {
    std::vector<double> numbers;
    std::string text;
    bool is_text = false;

    [[nodiscard]] static PropValue num(double v) {
        return {{v}, {}, false};
    }
    [[nodiscard]] static PropValue boolean(bool v) {
        return {{v ? 1.0 : 0.0}, {}, false};
    }
    [[nodiscard]] static PropValue vec(std::vector<double> v) {
        return {std::move(v), {}, false};
    }
    [[nodiscard]] static PropValue str(std::string s) {
        return {{}, std::move(s), true};
    }

    friend bool operator==(const PropValue&, const PropValue&) = default;
};

struct ElementProp {
    std::string name;
    PropValue value;
    // A frame expression (design section 4): one program per component (one for a number or a
    // boolean, 2 to 4 for a vector). When non-empty the builder takes the initial value from the
    // programs evaluated at the zero clock, ignores `value`, and returns a FrameBinding so the
    // runtime keeps the field up to date. Only transform, visibility, light intensity and the
    // material scalars can be clock driven.
    std::vector<FrameProgram> frame = {};

    friend bool operator==(const ElementProp&, const ElementProp&) = default;
};

struct ElementNode {
    std::string element;
    std::vector<ElementProp> props;
    std::vector<ElementNode> children;

    friend bool operator==(const ElementNode&, const ElementNode&) = default;
};

struct Diagnostic {
    std::string code; // stable, for example "stage.missing_alt"
    std::string message;
    std::string path; // "Stage/Mesh[0]/BoxGeometry"
};

struct BuildOptions {
    // The tier the Stage runs at: a TierGate outside its range is not built.
    Tier tier = Tier::high;
    // Hard caps for a generative UI grant; 0 means no cap beyond the object limit.
    std::size_t max_nodes = 0;
    std::uint32_t max_triangles = 0;
    // Borrowed tracer for the `stage.build` CPU zone; null costs nothing.
    diagnostics::TraceRecorder* trace = nullptr;
};

struct StageDeclaration {
    std::string alt;
    std::string description;
    TierRequest tiers{};
};

struct BuildResult {
    bool ok = false; // false when any diagnostic was raised: the scene is left untouched
    std::vector<Diagnostic> diagnostics;
    StageDeclaration declaration;
    std::vector<std::pair<Handle, std::string>> labels; // accessible labels of interactive parts
    std::uint32_t nodes = 0;
    std::uint32_t triangles = 0;
    std::uint32_t gated_out = 0; // elements skipped by a TierGate
    // The clock driven props of the built scene, in creation order (empty for a static Stage).
    std::vector<FrameBinding> frame_bindings;
};

// Validates `root` (a Stage element) first; only a clean tree touches `scene`, so a rejected update
// keeps the previous scene (the generative UI rule). `scene` should be empty.
[[nodiscard]] BuildResult build_stage(const ElementNode& root, StageScene& scene,
                                      const BuildOptions& options = {});

// The working-space conversion for authored colors (one place to replace with the exact curve
// when the GPU tiers land); Tier 0 encodes with the inverse.
[[nodiscard]] float srgb_to_working(float c) noexcept;

} // namespace tessera::stage
