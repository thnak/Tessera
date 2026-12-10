// SPDX-License-Identifier: MIT
//
// The window driver's half of docs/specs/window-chrome-v1.md: the P1 sequence (decide the title bar,
// apply the chrome record on the hidden window, mount the framework title bar, show) and the caption
// regions republished with the client width. Split out of window.cpp (file-size limit).

#include "window_impl.hpp"

#include <cstdio>
#include <utility>

namespace tessera::app {
void WindowHost::Impl::configure_chrome_desc(hal::WindowDesc& desc) {
    const TitleBarDecision decision =
        decide_title_bar(options.title_bar, hal::platform_supports_custom_title_bar());
    effective_title_bar = decision.effective;
    desc.custom_title_bar = decision.effective == TitleBarMode::Custom;
    if (decision.unsupported) {
        // One line per window, never a failure: the system chrome stays (section 9, C7).
        const std::string line = chrome_unsupported_message(hal::chrome_platform_name(),
                                                            "window.titleBar \"custom\"");
        std::fprintf(stderr, "%s\n", line.c_str());
    }
    // DWM must see the chrome before the first show (C1): where the platform can apply it, the
    // window is created hidden and mount_chrome() shows it after the P1 sequence.
    if ((desc.custom_title_bar || options.chrome.has_value()) &&
        hal::platform_supports_custom_title_bar() && desc.visible) {
        desc.visible = false;
        chrome_show_deferred = true;
    }
}

void WindowHost::Impl::publish_chrome_regions(const hal::WindowMetrics& metrics) const {
    if (window == nullptr || host == nullptr || host->window_chrome() == nullptr) {
        return;
    }
    const ChromeRegions regions = chrome_caption_regions(static_cast<float>(metrics.logical_width));
    window->set_caption_regions(regions.view());
}

void WindowHost::Impl::mount_chrome(const hal::WindowMetrics& metrics) {
    const bool custom = effective_title_bar == TitleBarMode::Custom;
    if (options.chrome.has_value() || custom) {
        const ChromeRecord record = options.chrome.value_or(ChromeRecord{});
        // One bounded call per attribute, on this thread, before show(): no compositor round trip.
        const hal::ChromeResult applied = window->apply_chrome(to_chrome_request(record, custom));
        if (applied == hal::ChromeResult::Partial) {
            const std::string line = chrome_unsupported_message(
                hal::chrome_platform_name(), "a window chrome attribute (an older OS build)");
            std::fprintf(stderr, "%s\n", line.c_str());
        }
        if (custom) {
            WindowChromeOptions bar;
            bar.title = options.title;
            bar.record = record;
            // An accessibility invoke of a control; mouse presses on them are the HAL's.
            bar.on_command = [](void* context, hal::CaptionRegionKind kind) {
                auto* self = static_cast<Impl*>(context);
                if (self->window != nullptr) {
                    self->window->perform_caption_action(kind);
                }
            };
            bar.command_context = this;
            host->mount_window_chrome(std::move(bar));
            host->set_window_metrics(metrics);
            publish_chrome_regions(metrics);
        }
    }
    if (chrome_show_deferred) {
        chrome_show_deferred = false;
        window->show();
    }
}

} // namespace tessera::app
