// SPDX-License-Identifier: MIT
//
// Length-list interpolation of the background geometry longhands (issue #1883 slice 5):
// `background-size` and `background-position` blend token by token through the keyframe sampler
// when the lists have the same shape, and hold the discrete switch otherwise; `background-repeat`
// is discrete.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/keyframes.hpp"

#include <string>
#include <string_view>

namespace {

using tessera::ui::animation::FillMode;
using tessera::ui::animation::KeyframeTiming;
using tessera::ui::animation::sample_keyframes;
using tessera::ui::style::Declaration;
using tessera::ui::style::KeyframeBlock;
using tessera::ui::style::KeyframeStep;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "background_geometry_interpolation: " << message << "\n";
    }
    return condition;
}

std::string sample_at(std::string_view property, std::string_view from, std::string_view to,
                      double progress) {
    KeyframeBlock block;
    block.name = "geometry";
    block.steps.push_back(
        KeyframeStep{0.0, {Declaration{std::string(property), std::string(from), false, 0}}});
    block.steps.push_back(
        KeyframeStep{100.0, {Declaration{std::string(property), std::string(to), false, 0}}});
    KeyframeTiming timing;
    timing.duration = 1.0;
    timing.fill = FillMode::Forwards;
    for (const Declaration& declaration : sample_keyframes(block, timing, progress)) {
        if (declaration.property == property) {
            return declaration.value;
        }
    }
    return {};
}

bool size_pairs_blend() {
    return expect(sample_at("background-size", "10px 20px", "30px 40px", 0.5) == "20px 30px",
                  "two px lengths blend pairwise") &&
           expect(sample_at("background-size", "100% 66px", "100% 100px", 0.5) == "100% 83px",
                  "a percent and a px token mix in one list") &&
           expect(sample_at("background-size", "auto 10px", "auto 30px", 0.5) == "auto 20px",
                  "an equal keyword stays and the length blends") &&
           expect(sample_at("background-size", "10px, 20px", "30px, 40px", 0.5) == "20px, 30px",
                  "paired comma lists blend layer by layer");
}

bool position_pairs_blend() {
    return expect(sample_at("background-position", "0% 100%", "50% 0%", 0.5) == "25% 50%",
                  "percentage position pair") &&
           expect(sample_at("background-position", "right 10px bottom 20px",
                            "right 20px bottom 0px", 0.5) == "right 15px bottom 10px",
                  "matching edge keywords stay and their offsets blend") &&
           expect(sample_at("background-position", "0px 0px", "10px 20px", 0.5) == "5px 10px",
                  "px position pair");
}

bool bad_pairs_are_discrete() {
    const auto flip = [](std::string_view property, std::string_view from, std::string_view to) {
        return sample_at(property, from, to, 0.25) == from &&
               sample_at(property, from, to, 0.75) == to;
    };
    return expect(flip("background-size", "10px", "10px 20px"),
                  "a token-count mismatch flips at 50%") &&
           expect(flip("background-size", "10px 10px", "50% 50%"),
                  "a unit mismatch flips at 50%") &&
           expect(flip("background-size", "auto", "10px"), "a keyword to a length flips at 50%") &&
           expect(flip("background-size", "cover", "contain"), "cover to contain flips at 50%") &&
           expect(flip("background-position", "left top", "center"),
                  "a different position shape flips at 50%") &&
           expect(flip("background-repeat", "no-repeat", "repeat"),
                  "background-repeat is discrete");
}

} // namespace

int main() {
    bool ok = size_pairs_blend();
    ok = position_pairs_blend() && ok;
    ok = bad_pairs_are_discrete() && ok;
    if (!ok) {
        tessera::testing::err() << "background_geometry_interpolation: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "background_geometry_interpolation: ok\n";
    return 0;
}
