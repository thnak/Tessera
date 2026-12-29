// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/behavior/behavior.hpp"
#include "tessera/ui/behavior/file_dialog_host.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <span>

// `file_dialog` (issue #1905): `useFileDialog({ open, mode, title, accept, multiple, suggestedName,
// onFile, onClose })` shows the operating system's file dialog on the rising edge of `open`
// (attach with `open` true, or an update that turns it from false to true). When the dialog closes,
// `onFile(path, name, index, count)` runs once per chosen file and then `onClose(count)`, with a
// count of 0 for a cancel. A component sets `open` from the handler that asks and clears it in
// `onClose`.
//
// Outputs, in manifest order: `pending` (a dialog is up) and `failed` (the last one could not be
// shown or could not report: no dialog on this platform, one already open, a refused path).
namespace tessera::ui::behavior {

class FileDialog final : public Behavior {
public:
    static constexpr std::size_t kOutputCount = 2;

    FileDialog() = default;

    void attach(const Targets& targets, const Services& services, const ArgsView& args) override;
    void update(const ArgsView& args) override;
    void detach() override;
    [[nodiscard]] std::span<const OutputValue> outputs() const override;
    [[nodiscard]] std::uint32_t handler_for_binding(std::uint32_t fired) const override;
    [[nodiscard]] CallbackPayload payload_for_binding(std::uint32_t fired) const override;

private:
    void apply(const ArgsView& args);
    void show(const ArgsView& args);
    // May destroy this behavior (a callback can unmount its component): nothing follows the call.
    void complete(FileList files, bool failed);
    void publish();

    // The pending dialog's way back. Reset by detach, so a late answer finds nothing.
    std::shared_ptr<FileDialog*> self_;
    FileDialogHost* host_ = nullptr;
    Services::DispatchSink dispatch_{};
    FileList files_;
    std::uint32_t bindings_ = 0;
    std::uint32_t file_handler_ = 0;
    std::uint32_t close_handler_ = 0;
    bool open_ = false;
    bool pending_ = false;
    bool failed_ = false;
    std::array<OutputValue, kOutputCount> outputs_{};
};

// The factory this behavior's generated hook attaches (issue #1559).
[[nodiscard]] std::unique_ptr<Behavior> create_file_dialog();

} // namespace tessera::ui::behavior
