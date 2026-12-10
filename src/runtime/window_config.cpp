// SPDX-License-Identifier: MIT

#include "tessera/runtime/window_config.hpp"

#include "config_json.hpp"

#include <string_view>
#include <utility>

namespace tessera {
namespace {

namespace json = tessera::runtime::internal;

constexpr std::size_t kMaxDocumentDepth = 32;

std::unexpected<WindowChromeConfigError> fail(std::string field, std::string message,
                                              std::size_t offset) {
    return std::unexpected(WindowChromeConfigError{std::move(field), std::move(message), offset});
}

} // namespace

std::expected<WindowChromeConfig, WindowChromeConfigError>
parse_window_chrome_config(std::string_view project_json) {
    const auto document = json::parse_json(project_json, kMaxDocumentDepth);
    if (!document) {
        return fail("", "the document is not valid JSON", document.error().offset);
    }
    if (!document->is_object()) {
        return fail("", "the document must be a JSON object", document->offset);
    }
    WindowChromeConfig config;
    const json::JsonValue* window = document->find("window");
    if (window == nullptr || window->is_null()) {
        return config;
    }
    if (!window->is_object()) {
        return fail("window", "`window` must be an object", window->offset);
    }
    if (const json::JsonValue* title = window->find("title"); title != nullptr) {
        if (!title->is_string()) {
            return fail("window.title", "`window.title` must be a string", title->offset);
        }
        config.title = title->string;
    }
    if (const json::JsonValue* appearance = window->find("appearance"); appearance != nullptr) {
        if (!appearance->is_string()) {
            return fail("window.appearance", "`window.appearance` must be a string",
                        appearance->offset);
        }
        if (appearance->string == "auto") {
            config.appearance = WindowAppearance::Auto;
        } else if (appearance->string == "light") {
            config.appearance = WindowAppearance::Light;
        } else if (appearance->string == "dark") {
            config.appearance = WindowAppearance::Dark;
        } else {
            return fail("window.appearance", "`window.appearance` must be auto, light or dark",
                        appearance->offset);
        }
    }
    if (const json::JsonValue* bar = window->find("titleBar"); bar != nullptr) {
        if (!bar->is_string()) {
            return fail("window.titleBar", "`window.titleBar` must be a string", bar->offset);
        }
        if (bar->string == "system") {
            config.title_bar = TitleBarMode::System;
        } else if (bar->string == "custom") {
            config.title_bar = TitleBarMode::Custom;
        } else {
            return fail("window.titleBar", "`window.titleBar` must be system or custom",
                        bar->offset);
        }
    }
    return config;
}

} // namespace tessera
