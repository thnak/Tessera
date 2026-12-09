// SPDX-License-Identifier: MIT

#pragma once

#include <string>
#include <string_view>

// The window title seam a behavior writes through (ADR-110, docs/specs/dom-substitutes-v1.md
// section 6). A behavior never sees a window handle (ADR-020), so the host hands it this two-method
// interface over its `WindowHost`. A host with no title (a headless run, a Wasm canvas) passes
// no sink, and the behavior treats that as a no-op rather than an error.
namespace tessera::ui::behavior {

class WindowTitleSink {
public:
    virtual ~WindowTitleSink() = default;

    // The title the window shows now.
    [[nodiscard]] virtual std::string title() const = 0;
    // Replaces the title. Never blocks.
    virtual void set_title(std::string_view title) = 0;
};

} // namespace tessera::ui::behavior
