// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/behavior/file_dialog_host.hpp"

#include <cstddef>
#include <initializer_list>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::testing {

// The file dialogs of a test: records what was asked and answers when the test says so, as a user
// choosing files does. One dialog at a time, like the shell module.
class FakeFileDialogs final : public ui::behavior::FileDialogHost {
public:
    bool open(ui::behavior::FileDialogRequest request, Done done) override {
        if (!available || done_) {
            return false;
        }
        requests.push_back(std::move(request));
        done_ = std::move(done);
        return true;
    }

    [[nodiscard]] bool showing() const {
        return static_cast<bool>(done_);
    }

    // Closes the open dialog with these paths (none: the user cancelled). False with none open.
    bool choose(std::initializer_list<std::string_view> paths, bool failed = false) {
        if (!done_) {
            return false;
        }
        ui::FileList files;
        for (const std::string_view path : paths) {
            ui::add_dropped_path(files, path);
        }
        // Cleared first: the answer may open the next dialog.
        const Done done = std::exchange(done_, {});
        done(std::move(files), failed);
        return true;
    }

    std::vector<ui::behavior::FileDialogRequest> requests;
    bool available = true; // false: a platform with no dialog

private:
    Done done_;
};

} // namespace tessera::testing
