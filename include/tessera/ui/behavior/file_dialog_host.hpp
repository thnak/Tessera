// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/file_drop.hpp"

#include <cstdint>
#include <functional>
#include <string>

// What a window lends to `useFileDialog` (behavior-hooks-v1.md, the `file_dialog` behavior). The
// behavior asks; the host shows the operating system's dialog off the UI thread and answers on it.
// The UI layer names no shell type, so a headless test answers with a fake.
namespace tessera::ui::behavior {

struct FileDialogRequest {
    enum class Mode : std::uint8_t {
        Open,
        Save,
        Folder,
    };

    Mode mode = Mode::Open;
    std::string title;
    // Comma-separated extensions, with or without the dot ("png,.jpg"). Empty: any file.
    std::string accept;
    std::string suggested_name; // Save only
    bool multiple = false;      // Open only
};

// The accelerator bindings `file_dialog` reports its callbacks with: one block per behavior, from a
// range the router never allocates. Offsets below kMaxDropFiles are the chosen files.
inline constexpr std::uint32_t kFileDialogBindingBase = 0xE0000000U;
inline constexpr std::uint32_t kFileDialogBindingStride = 32;
inline constexpr std::uint32_t kFileDialogCloseOffset = static_cast<std::uint32_t>(kMaxDropFiles);

class FileDialogHost {
public:
    // The chosen paths, empty when the user cancelled. `failed`: the dialog could not do its work.
    using Done = std::function<void(FileList files, bool failed)>;

    virtual ~FileDialogHost() = default;
    FileDialogHost(const FileDialogHost&) = delete;
    FileDialogHost& operator=(const FileDialogHost&) = delete;

    // Shows one dialog. False when it cannot (no dialog on this platform, or one of its kind is
    // already open); `done` is then never called. Otherwise `done` runs once, later, on the UI
    // thread, unless the host is destroyed first.
    virtual bool open(FileDialogRequest request, Done done) = 0;

    [[nodiscard]] std::uint32_t reserve_bindings() {
        constexpr std::uint32_t kBlocks = 0x0F000000U / kFileDialogBindingStride;
        return kFileDialogBindingBase + (blocks_++ % kBlocks) * kFileDialogBindingStride;
    }

protected:
    FileDialogHost() = default;

private:
    std::uint32_t blocks_ = 0;
};

} // namespace tessera::ui::behavior
