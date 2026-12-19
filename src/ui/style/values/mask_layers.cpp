// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/mask_layers.hpp"
#include "tessera/ui/style/values/mask_parse.hpp"

#include <string>
#include <string_view>

namespace tessera::ui::style {

using tessera::detail::lower;
using tessera::detail::trim;
namespace {

template<typename T, typename Parse>
std::optional<MaskValueList<T>> parse_list(std::string_view text, Parse parse) {
    MaskValueList<T> list;
    for (const std::string_view entry : tessera::detail::split_commas(text)) {
        if (list.count == kMaxBackgroundLayers) {
            return std::nullopt;
        }
        const std::optional<T> value = parse(entry);
        if (!value) {
            return std::nullopt;
        }
        list.values[list.count++] = *value;
    }
    if (list.count == 0) {
        return std::nullopt;
    }
    return list;
}

std::optional<MaskBox> parse_box(std::string_view text, bool allow_no_clip) {
    const std::string keyword = lower(trim(text));
    if (keyword == "border-box" || keyword == "stroke-box" || keyword == "view-box") {
        return MaskBox::Border;
    }
    if (keyword == "padding-box") {
        return MaskBox::Padding;
    }
    if (keyword == "content-box" || keyword == "fill-box") {
        return MaskBox::Content;
    }
    if (allow_no_clip && keyword == "no-clip") {
        return MaskBox::NoClip;
    }
    return std::nullopt;
}

} // namespace

std::optional<MaskMode> parse_mask_mode(std::string_view text) {
    const std::string keyword = lower(trim(text));
    if (keyword == "alpha") {
        return MaskMode::Alpha;
    }
    if (keyword == "luminance") {
        return MaskMode::Luminance;
    }
    if (keyword == "match-source") {
        return MaskMode::MatchSource;
    }
    return std::nullopt;
}

std::optional<MaskComposite> parse_mask_composite(std::string_view text) {
    const std::string keyword = lower(trim(text));
    if (keyword == "add") {
        return MaskComposite::Add;
    }
    if (keyword == "subtract") {
        return MaskComposite::Subtract;
    }
    if (keyword == "intersect") {
        return MaskComposite::Intersect;
    }
    if (keyword == "exclude") {
        return MaskComposite::Exclude;
    }
    return std::nullopt;
}

std::optional<MaskBox> parse_mask_origin(std::string_view text) {
    return parse_box(text, false);
}

std::optional<MaskBox> parse_mask_clip(std::string_view text) {
    return parse_box(text, true);
}

std::optional<MaskValueList<MaskMode>> parse_mask_mode_list(std::string_view text) {
    return parse_list<MaskMode>(text,
                                [](std::string_view entry) { return parse_mask_mode(entry); });
}

std::optional<MaskValueList<MaskComposite>> parse_mask_composite_list(std::string_view text) {
    return parse_list<MaskComposite>(
        text, [](std::string_view entry) { return parse_mask_composite(entry); });
}

std::optional<MaskValueList<MaskBox>> parse_mask_origin_list(std::string_view text) {
    return parse_list<MaskBox>(text,
                               [](std::string_view entry) { return parse_mask_origin(entry); });
}

std::optional<MaskValueList<MaskBox>> parse_mask_clip_list(std::string_view text) {
    return parse_list<MaskBox>(text, [](std::string_view entry) { return parse_mask_clip(entry); });
}

} // namespace tessera::ui::style
