// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/behavior/behavior.hpp"

#include <array>
#include <cstddef>
#include <string>

// `clipboard_read` (ADR-110, issue #1527): `useClipboardRead({ active })` is the substitute of
// `navigator.clipboard.readText()`. The read happens on the rising edge of `active` (attach with
// `active` true, or an update that turns it from false to true), through the same `hal::Clipboard`
// seam `useClipboard` writes to (UTF-8, bounded by `kMaxClipboardBytes`, failures as values, never
// a wait). A component sets `active` from the handler that asks for a paste and clears it when it
// has taken the text.
//
// Outputs, in manifest order: `text` (the last text read, kept until the next read), `read` (true
// while `active` and the last read succeeded) and `failed` (the last read failed: no seam, busy,
// unsupported). With no seam the read fails, so a headless build shows an error instead of
// pretending the clipboard is empty.
namespace tessera::hal {
class Clipboard;
}

namespace tessera::ui::behavior {

class ClipboardRead final : public Behavior {
public:
    static constexpr std::size_t kOutputCount = 3;

    ClipboardRead() = default;

    void attach(const Targets& targets, const Services& services, const ArgsView& args) override;
    void update(const ArgsView& args) override;
    void detach() override;
    [[nodiscard]] std::span<const OutputValue> outputs() const override;

private:
    void apply(const ArgsView& args);
    void read();
    void publish();

    hal::Clipboard* clipboard_ = nullptr;
    bool active_ = false;
    bool read_ok_ = false;
    bool failed_ = false;
    std::string text_;
    std::array<OutputValue, kOutputCount> outputs_{};
};

// The factory this behavior's generated hook attaches (issue #1559): one symbol per
// behavior, so generated code that uses this behavior links only this behavior.
[[nodiscard]] std::unique_ptr<Behavior> create_clipboard_read();

} // namespace tessera::ui::behavior
