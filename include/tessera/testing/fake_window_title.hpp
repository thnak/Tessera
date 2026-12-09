// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/behavior/window_title.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::testing {

// A window title that records what a behavior (`useDocumentTitle`) wrote, with no window behind
// it. `TestApp` owns one and hands it to every behavior as the host's `WindowTitleSink`, so a
// test asserts the title the app would have shown.
class FakeWindowTitle final : public ui::behavior::WindowTitleSink {
public:
    explicit FakeWindowTitle(std::string initial = "Tessera")
        : title_(std::move(initial)) {}

    [[nodiscard]] std::string title() const override {
        return title_;
    }
    void set_title(std::string_view title) override {
        title_.assign(title);
        ++writes_;
    }

    // How many times a behavior wrote the title: "writes only on change" is a counter assertion.
    [[nodiscard]] std::size_t writes() const noexcept {
        return writes_;
    }

private:
    std::string title_;
    std::size_t writes_ = 0;
};

} // namespace tessera::testing
