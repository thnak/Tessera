// SPDX-License-Identifier: MIT

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/animation/style_overlay.hpp"
#include "tessera/ui/style/syntax/keyframes.hpp"

#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::ui::animation::AnimationOverlay;
using tessera::ui::animation::AnimationSample;
using tessera::ui::animation::AnimationTickResult;
using tessera::ui::animation::apply_animation_result;
using tessera::ui::animation::apply_animation_sample;
using tessera::ui::animation::apply_declarations;
using tessera::ui::animation::collect_animation_declarations;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::Declaration;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "animation_overlay: " << message << "\n";
    }
    return condition;
}

bool has(const ComputedStyle& style, const std::string& property, const std::string& value) {
    const auto found = style.find(property);
    return found != nullptr && *found == value;
}

Declaration declaration(std::string property, std::string value) {
    return Declaration{std::move(property), std::move(value), false, 0};
}

AnimationSample sample(std::uint64_t target, std::vector<Declaration> declarations) {
    AnimationSample result;
    result.target = target;
    result.declarations = std::move(declarations);
    return result;
}

} // namespace

int main() {
    ComputedStyle style;
    style.set("color", "red");
    style.set("width", "100px");

    AnimationTickResult result;
    result.samples.push_back(sample(7, {declaration("opacity", "0.5")}));
    result.samples.push_back(sample(8, {declaration("opacity", "1")}));
    result.samples.push_back(
        sample(7, {declaration("width", "200px"), declaration("", "ignored")}));
    result.samples.push_back(sample(7, {declaration("opacity", "0.75")}));

    apply_animation_result(style, result, 7);
    if (!expect(has(style, "opacity", "0.75"), "later sample wins") ||
        !expect(has(style, "width", "200px"), "multiple properties merge") ||
        !expect(has(style, "color", "rgb(255, 0, 0)"), "unanimated property preserved") ||
        !expect(!style.contains(""), "empty property skipped")) {
        return 1;
    }

    ComputedStyle other;
    other.set("opacity", "0.25");
    apply_animation_result(other, result, 8);
    if (!expect(has(other, "opacity", "1"), "target filter") ||
        !expect(!other.contains("width"), "other target untouched")) {
        return 2;
    }

    ComputedStyle missing;
    missing.set("opacity", "0.25");
    apply_animation_result(missing, result, 99);
    if (!expect(has(missing, "opacity", "0.25"), "missing target no-op")) {
        return 3;
    }

    const AnimationOverlay overlay = collect_animation_declarations(result);
    if (!expect(overlay.size() == 2, "overlay targets") ||
        !expect(overlay.at(7).size() == 3, "overlay target 7 declarations") ||
        !expect(overlay.at(8).size() == 1, "overlay target 8 declarations") ||
        !expect(overlay.at(7)[2].value == "0.75", "overlay sample order")) {
        return 4;
    }

    ComputedStyle direct;
    direct.set("color", "blue");
    apply_declarations(direct, {declaration("height", "10px"), declaration("", "skip")});
    apply_animation_sample(
        direct, sample(1, {declaration("opacity", "0.5"), declaration("width", "20px")}));
    if (!expect(has(direct, "height", "10px") && has(direct, "opacity", "0.5") &&
                    has(direct, "width", "20px") && has(direct, "color", "rgb(0, 0, 255)"),
                "direct declarations")) {
        return 5;
    }

    // `z-index` interpolates as an integer (CSS Values 4: round half towards +infinity).
    {
        tessera::ui::style::AtRule rule;
        rule.name = "keyframes";
        rule.prelude = "raise";
        rule.block = "from { z-index: 0; } to { z-index: 10; }";
        rule.has_block = true;
        const auto parsed = tessera::ui::style::parse_keyframes(rule);
        tessera::ui::animation::KeyframeTiming timing;
        timing.duration = 1.0;
        for (const auto& [time, value] : {std::pair{0.25, "3"}, std::pair{0.62, "6"}}) {
            const auto sampled =
                tessera::ui::animation::sample_keyframes(parsed.keyframes, timing, time);
            ComputedStyle target;
            apply_declarations(target, sampled);
            if (!expect(has(target, "z-index", value), "z-index is an interpolated integer")) {
                return 6;
            }
        }
    }

    tessera::testing::out() << "animation_overlay: ok\n";
    return 0;
}
