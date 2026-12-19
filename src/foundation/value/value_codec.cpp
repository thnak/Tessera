// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/value_codec.hpp"

#include <atomic>

namespace tessera::ui::style {
namespace {

// Constant-initialized, so a parser installed from another translation unit's static initializer
// never races the first read.
constinit std::atomic<AggregateTextParser> g_aggregate{nullptr};
constinit std::atomic<ColorTextParser> g_color{nullptr};
constinit std::atomic<ClipPathTextParser> g_clip_path{nullptr};

} // namespace

void install_aggregate_text_parser(AggregateTextParser parser) noexcept {
    g_aggregate.store(parser, std::memory_order_release);
}

void install_color_text_parser(ColorTextParser parser) noexcept {
    g_color.store(parser, std::memory_order_release);
}

void install_clip_path_text_parser(ClipPathTextParser parser) noexcept {
    g_clip_path.store(parser, std::memory_order_release);
}

std::optional<AggregateValue> aggregate_value_from_text(AggregateKind kind, std::string_view text) {
    const AggregateTextParser parser = g_aggregate.load(std::memory_order_acquire);
    return parser != nullptr ? parser(kind, text) : std::nullopt;
}

ColorParseResult color_from_text(std::string_view text) {
    const ColorTextParser parser = g_color.load(std::memory_order_acquire);
    return parser != nullptr ? parser(text) : ColorParseResult{};
}

ClipPathValueResult clip_path_value_from_text(std::string_view text) {
    const ClipPathTextParser parser = g_clip_path.load(std::memory_order_acquire);
    if (parser != nullptr) {
        return parser(text);
    }
    ClipPathValueResult result;
    result.invalid = true;
    return result;
}

} // namespace tessera::ui::style
