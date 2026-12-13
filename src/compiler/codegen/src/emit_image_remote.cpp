// SPDX-License-Identifier: MIT

// Network `Image` sources (#1300): the scheme rule at build time, the `placeholder` and `loading`
// props, and the node binding a literal `https://` or dynamic `src` needs. Split from
// emit_image.cpp, which keeps the asset/`srcSet`/`sources` payload.

#include "emit_image.hpp"
#include "value_ops.hpp"

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

const ir::Expr* prop_of(const ir::Node& node, std::string_view name) {
    const auto found = node.props.find(std::string(name));
    return found == node.props.end() ? nullptr : found->second.get();
}

std::optional<std::string_view> literal_text_of(const ir::Expr* expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    if (const auto* text = std::get_if<std::string>(&expr->literal)) {
        return std::string_view(*text);
    }
    return std::nullopt;
}

char lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

int nibble(char c) {
    c = lower(c);
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

// `#rgb`, `#rgba`, `#rrggbb` or `#rrggbbaa` as four 0..1 channels; nullopt otherwise.
std::optional<std::array<float, 4>> hex_color(std::string_view text) {
    if (text.size() < 2 || text.front() != '#') {
        return std::nullopt;
    }
    const std::string_view digits = text.substr(1);
    int channel[4] = {0, 0, 0, 255};
    if (digits.size() == 3 || digits.size() == 4) {
        for (std::size_t index = 0; index < digits.size(); ++index) {
            const int value = nibble(digits[index]);
            if (value < 0) {
                return std::nullopt;
            }
            channel[index] = value * 17;
        }
    } else if (digits.size() == 6 || digits.size() == 8) {
        for (std::size_t index = 0; index < digits.size(); index += 2) {
            const int high = nibble(digits[index]);
            const int low = nibble(digits[index + 1]);
            if (high < 0 || low < 0) {
                return std::nullopt;
            }
            channel[index / 2] = high * 16 + low;
        }
    } else {
        return std::nullopt;
    }
    return std::array<float, 4>{channel[0] / 255.0f, channel[1] / 255.0f, channel[2] / 255.0f,
                                channel[3] / 255.0f};
}

std::string float_text(float value) {
    char buffer[64];
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof buffer, value);
    std::string out(buffer, result.ptr);
    if (out.find_first_of(".eE") == std::string::npos) {
        out += ".0";
    }
    out += 'f';
    return out;
}

bool any_network_candidate(const ir::Node& node) {
    for (const ir::ImageSourceGroup& group : node.image_sources) {
        for (const ir::ImageSourceFile& file : group.candidates) {
            if (classify_image_src_literal(file.src) == ImageSrcClass::network) {
                return true;
            }
        }
    }
    if (const auto src_set = literal_text_of(prop_of(node, "srcSet"))) {
        // Any entry that starts with the https scheme makes the node a network one.
        std::size_t at = 0;
        while ((at = src_set->find("https://", at)) != std::string_view::npos) {
            const char before = at == 0 ? ',' : (*src_set)[at - 1];
            if (before == ' ' || before == ',' || before == '\t' || before == '\n') {
                return true;
            }
            at += 8;
        }
    }
    return false;
}

} // namespace

ImageSrcClass classify_image_src_literal(std::string_view src) {
    if (src.size() >= 2 && src[0] == '/' && src[1] == '/') {
        return ImageSrcClass::rejected;
    }
    const std::size_t colon = src.find(':');
    const std::size_t slash = src.find('/');
    if (colon == std::string_view::npos || (slash != std::string_view::npos && slash < colon)) {
        return ImageSrcClass::asset;
    }
    constexpr std::string_view kHttps = "https://";
    if (src.size() <= kHttps.size() || src[kHttps.size()] == '/') {
        return ImageSrcClass::rejected;
    }
    for (std::size_t index = 0; index < kHttps.size(); ++index) {
        if (lower(src[index]) != kHttps[index]) {
            return ImageSrcClass::rejected;
        }
    }
    for (const char c : src) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte <= 0x20 || byte == 0x7F) {
            return ImageSrcClass::rejected;
        }
    }
    return src.size() <= 2048 ? ImageSrcClass::network : ImageSrcClass::rejected;
}

bool image_src_is_dynamic(const ir::Node& node) {
    const ir::Expr* src = prop_of(node, "src");
    return src != nullptr && !literal_text_of(src).has_value();
}

bool emit_image_remote_options(CppWriter& writer, const ir::Node& node, const std::string& paint,
                               std::string_view variable, bool needs_binding, std::string& error) {
    if (const ir::Expr* placeholder = prop_of(node, "placeholder")) {
        const std::optional<std::string_view> text = literal_text_of(placeholder);
        if (!text) {
            return fail(error, "`Image` node `" + node.id +
                                   "` has a dynamic `placeholder`; write a hex colour or an "
                                   "asset path");
        }
        if (const auto color = hex_color(*text)) {
            writer.line(
                paint +
                ".image_mut().extras_mut().placeholder_color = tessera::rendering::rhi::Color{" +
                float_text((*color)[0]) + ", " + float_text((*color)[1]) + ", " +
                float_text((*color)[2]) + ", " + float_text((*color)[3]) + "};");
        } else if (!text->empty() && classify_image_src_literal(*text) == ImageSrcClass::asset &&
                   text->find('.') != std::string_view::npos) {
            std::string path(*text);
            for (char& c : path) {
                c = c == '\\' ? '/' : c;
            }
            if (!path.empty() && path.front() == '/') {
                path.erase(path.begin());
            }
            // A placeholder asset is looked up in the same bundle, so it follows the same
            // normalized-name rule as `src` (#1727): `photo@2x.png` and `scan[final].png` are
            // valid placeholder names, and a refused byte is named here too.
            std::string reason;
            if (!asset_name_ok(path, reason)) {
                return fail(error, "`Image` node `" + node.id + "` has `placeholder=\"" +
                                       std::string(*text) +
                                       "\"`, which is not a normalized project-relative asset "
                                       "path: " +
                                       reason);
            }
            writer.line(paint + ".image_mut().extras_mut().placeholder_asset = " +
                        escape_string(path) + ";");
        } else {
            return fail(error, "`Image` node `" + node.id + "` has `placeholder=\"" +
                                   std::string(*text) +
                                   "\"`; expected a hex colour (#rgb, #rrggbb, #rrggbbaa) or a "
                                   "project-relative asset path (a placeholder is never a URL)");
        }
    }
    if (const ir::Expr* loading = prop_of(node, "loading")) {
        const std::optional<std::string_view> text = literal_text_of(loading);
        if (!text || (*text != "lazy" && *text != "eager")) {
            return fail(error, "`Image` node `" + node.id +
                                   "` has a `loading` other than the literal \"lazy\" or "
                                   "\"eager\"");
        }
        if (*text == "lazy") {
            writer.line(paint + ".image_mut().extras_mut().lazy = true;");
        }
    }
    if (needs_binding || any_network_candidate(node)) {
        // The node's lease holder (#1300): created before the payload moves into the node, so an
        // eager literal URL starts its fetch while the tree is built; a dynamic `src` is applied
        // (and validated) by apply_state through `apply_image_src`.
        writer.line("tessera::ui::paint::bind_remote_image(" + paint + ", &*" +
                    std::string(variable) + ");");
    }
    return true;
}

bool tree_uses_remote_images(const ir::Node& node) {
    if (node.kind == ir::NodeKind::Image) {
        const auto src = literal_text_of(prop_of(node, "src"));
        if (image_src_is_dynamic(node) ||
            (src && classify_image_src_literal(*src) == ImageSrcClass::network) ||
            any_network_candidate(node)) {
            return true;
        }
    }
    for (const ir::Node& child : node.children) {
        if (tree_uses_remote_images(child)) {
            return true;
        }
    }
    return (node.item_template && tree_uses_remote_images(*node.item_template)) ||
           (node.fallback && tree_uses_remote_images(*node.fallback));
}

} // namespace tessera::compiler::codegen::internal
