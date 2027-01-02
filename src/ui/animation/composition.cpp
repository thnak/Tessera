// SPDX-License-Identifier: MIT

#include "composition_apply.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/ui/animation/composition.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "transform_typed.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <span>

namespace tessera::ui::animation {
namespace {

using tessera::detail::lower;
using tessera::detail::trim;

struct Quantity {
    double value = 0.0;
    std::string unit;
};

std::optional<Quantity> parse_quantity(std::string_view text) {
    const std::string owned(trim(text));
    if (owned.empty()) {
        return std::nullopt;
    }
    char* end = nullptr;
    const double value = std::strtod(owned.c_str(), &end);
    if (end == owned.c_str() || !std::isfinite(value)) {
        return std::nullopt;
    }
    const std::string unit(trim(end));
    const bool word = std::all_of(unit.begin(), unit.end(), [](char c) {
        return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '%';
    });
    return word ? std::optional<Quantity>(Quantity{value, unit}) : std::nullopt;
}

std::string format_quantity(double value, const std::string& unit) {
    char buffer[64] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", std::abs(value) < 0.00005 ? 0.0 : value);
    std::string text(buffer);
    while (text.back() == '0') {
        text.pop_back();
    }
    if (text.back() == '.') {
        text.pop_back();
    }
    return text + unit;
}

std::optional<std::string> sum_quantities(std::string_view lhs, std::string_view rhs,
                                          bool scale_function) {
    const auto a = parse_quantity(lhs);
    const auto b = parse_quantity(rhs);
    if (!a || !b || a->unit != b->unit) {
        return std::nullopt;
    }
    // A scale factor's identity is 1, so two factors accumulate as a + b - 1.
    return format_quantity(a->value + b->value - (scale_function ? 1.0 : 0.0), a->unit);
}

struct TransformFunction {
    std::string name;
    std::vector<std::string> args;
};

bool parse_function_list(std::string_view text, std::vector<TransformFunction>& out) {
    text = trim(text);
    if (lower(text) == "none") {
        return true;
    }
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i])) != 0) {
            ++i;
        }
        if (i >= text.size()) {
            break;
        }
        const std::size_t open = text.find('(', i);
        const std::size_t close = open == std::string_view::npos ? open : text.find(')', open);
        if (close == std::string_view::npos) {
            return false;
        }
        TransformFunction function;
        function.name = std::string(trim(text.substr(i, open - i)));
        for (const std::string_view arg :
             tessera::detail::split_commas(text.substr(open + 1, close - open - 1))) {
            function.args.emplace_back(trim(arg));
        }
        out.push_back(std::move(function));
        i = close + 1;
    }
    return true;
}

std::string join_functions(const std::vector<TransformFunction>& list) {
    if (list.empty()) {
        return "none";
    }
    std::string text;
    for (const TransformFunction& function : list) {
        if (!text.empty()) {
            text += ' ';
        }
        text += function.name + '(';
        for (std::size_t i = 0; i < function.args.size(); ++i) {
            text += (i == 0 ? "" : ", ") + function.args[i];
        }
        text += ')';
    }
    return text;
}

std::optional<TransformFunction> accumulate_pair(const TransformFunction& lhs,
                                                 const TransformFunction& rhs) {
    if (lhs.name != rhs.name || lhs.args.size() != rhs.args.size()) {
        return std::nullopt;
    }
    const bool scale = lhs.name.rfind("scale", 0) == 0;
    const bool additive = lhs.name.rfind("translate", 0) == 0 || lhs.name.rfind("rotate", 0) == 0 ||
                          lhs.name.rfind("skew", 0) == 0;
    if (!scale && !additive) {
        return std::nullopt;
    }
    TransformFunction merged;
    merged.name = lhs.name;
    for (std::size_t i = 0; i < lhs.args.size(); ++i) {
        const auto sum = sum_quantities(lhs.args[i], rhs.args[i], scale);
        if (!sum) {
            return std::nullopt;
        }
        merged.args.push_back(*sum);
    }
    return merged;
}

std::optional<std::string> compose_transform(std::string_view underlying, std::string_view effect,
                                             Composition mode) {
    std::vector<TransformFunction> base;
    std::vector<TransformFunction> top;
    if (!parse_function_list(underlying, base) || !parse_function_list(effect, top)) {
        return std::nullopt;
    }
    if (mode == Composition::Accumulate && base.size() == top.size()) {
        std::vector<TransformFunction> merged;
        for (std::size_t i = 0; i < base.size(); ++i) {
            auto pair = accumulate_pair(base[i], top[i]);
            if (!pair) {
                merged.clear();
                break;
            }
            merged.push_back(std::move(*pair));
        }
        if (merged.size() == base.size() && !merged.empty()) {
            return join_functions(merged);
        }
    }
    base.insert(base.end(), top.begin(), top.end());
    return join_functions(base);
}

std::optional<std::string> compose_color(std::string_view underlying, std::string_view effect) {
    const style::ColorParseResult a = style::parse_color(underlying);
    const style::ColorParseResult b = style::parse_color(effect);
    if (!a.ok || !b.ok) {
        return std::nullopt;
    }
    // Premultiplied components add, so a translucent effect does not tint by its colour alone.
    const float alpha = std::clamp(a.color.a + b.color.a, 0.0f, 1.0f);
    const auto channel = [&](float x, float y) {
        if (alpha <= 0.0f) {
            return 0.0f;
        }
        return std::clamp((x * a.color.a + y * b.color.a) / alpha, 0.0f, 1.0f);
    };
    return style::format_color(style::ColorRgba{channel(a.color.r, b.color.r),
                                                channel(a.color.g, b.color.g),
                                                channel(a.color.b, b.color.b), alpha});
}

} // namespace

bool apply_animation_compositions(std::vector<AnimationSpec>& animations, std::string_view text) {
    std::vector<Composition> modes;
    for (const std::string_view part : tessera::detail::split_commas(text)) {
        const std::string word = lower(trim(part));
        if (word == "replace") {
            modes.push_back(Composition::Replace);
        } else if (word == "add") {
            modes.push_back(Composition::Add);
        } else if (word == "accumulate") {
            modes.push_back(Composition::Accumulate);
        } else {
            return false;
        }
    }
    if (modes.empty()) {
        return false;
    }
    for (std::size_t i = 0; i < animations.size(); ++i) {
        animations[i].composition = modes[i % modes.size()];
    }
    return true;
}

std::optional<std::string> compose_values(std::string_view property, std::string_view underlying,
                                          std::string_view effect, Composition mode) {
    if (mode == Composition::Replace) {
        return std::nullopt;
    }
    if (property == "transform") {
        return compose_transform(underlying, effect, mode);
    }
    if (const auto sum = sum_quantities(underlying, effect, false)) {
        return sum;
    }
    return compose_color(underlying, effect);
}

void compose_sample_span(std::span<const AnimationSample> earlier, const AnimationEntry& entry,
                         AnimationSample& sample) {
    if (entry.timing.composition == Composition::Replace) {
        return;
    }
    for (style::Declaration& declaration : sample.declarations) {
        const style::Declaration* underlying = nullptr;
        for (auto it = earlier.rbegin(); it != earlier.rend() && underlying == nullptr; ++it) {
            if (it->target != entry.target) {
                continue;
            }
            for (const style::Declaration& candidate : it->declarations) {
                if (candidate.property == declaration.property) {
                    underlying = &candidate;
                }
            }
        }
        if (underlying == nullptr) {
            for (const style::Declaration& candidate : entry.base) {
                if (candidate.property == declaration.property) {
                    underlying = &candidate;
                }
            }
        }
        if (underlying == nullptr) {
            continue;
        }
        if (auto composed = compose_values(declaration.property, underlying->value,
                                           declaration.value, entry.timing.composition)) {
            declaration.value = std::move(*composed);
            // Keep the typed slot consistent with the composed text: a same-kind scalar pair
            // composes directly; anything else clears the stale endpoint so the overlay reads the
            // composed text (composition remains a boundary form).
            const style::ComputedValue lhs = underlying->typed;
            const style::ComputedValue rhs = declaration.typed;
            declaration.typed = style::ComputedValue{};
            const bool scalar =
                lhs.tag == rhs.tag &&
                (lhs.tag == style::ValueTag::Number || lhs.tag == style::ValueTag::Percent ||
                 ((lhs.tag == style::ValueTag::Length || lhs.tag == style::ValueTag::Time ||
                   lhs.tag == style::ValueTag::Angle) &&
                  lhs.unit == rhs.unit));
            if (scalar) {
                char buffer[64] = {};
                const float total = lhs.as_float() + rhs.as_float();
                std::snprintf(buffer, sizeof(buffer), "%.4f", total);
                float rounded = std::strtof(buffer, nullptr);
                style::ComputedValue value = lhs;
                value.payload = std::bit_cast<std::uint32_t>(rounded);
                declaration.typed = value;
            }
            // The typed longhand of this sample follows the composed text.
            read_individual_transform(declaration, sample.individual);
        }
    }
}

void compose_sample(const std::vector<AnimationSample>& earlier, const AnimationEntry& entry,
                    AnimationSample& sample) {
    compose_sample_span(std::span<const AnimationSample>(earlier.data(), earlier.size()), entry,
                        sample);
}

} // namespace tessera::ui::animation
