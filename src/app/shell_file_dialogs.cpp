// SPDX-License-Identifier: MIT

#include "shell_file_dialogs.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::app::detail {
namespace {

// "png, .jpg" to one filter of ".png" and ".jpg". A MIME type has no extension to offer, so it is
// skipped; with nothing left the dialog shows every file.
std::vector<appfw::DialogFilter> filters_of(std::string_view accept) {
    appfw::DialogFilter filter;
    while (!accept.empty()) {
        const std::size_t comma = accept.find(',');
        std::string_view entry = accept.substr(0, comma);
        accept = comma == std::string_view::npos ? std::string_view() : accept.substr(comma + 1);
        while (!entry.empty() && (entry.front() == ' ' || entry.front() == '.')) {
            entry.remove_prefix(1);
        }
        while (!entry.empty() && entry.back() == ' ') {
            entry.remove_suffix(1);
        }
        if (entry.empty() || entry.find_first_of("/*") != std::string_view::npos) {
            continue;
        }
        filter.extensions.push_back("." + std::string(entry));
        if (!filter.label.empty()) {
            filter.label += ", ";
        }
        filter.label += filter.extensions.back();
    }
    std::vector<appfw::DialogFilter> filters;
    if (!filter.extensions.empty()) {
        filters.push_back(std::move(filter));
    }
    return filters;
}

} // namespace

ShellFileDialogs::ShellFileDialogs(appfw::ShellBackend& backend,
                                   runtime::CompletionQueue& completions, Wake wake,
                                   void* wake_context)
    : shell_(appfw::ShellConfig{}, backend, completions),
      wake_(wake),
      wake_context_(wake_context) {}

bool ShellFileDialogs::open(ui::behavior::FileDialogRequest request, Done done) {
    using Mode = ui::behavior::FileDialogRequest::Mode;
    auto answer = [this, done = std::move(done)](
                      std::expected<std::vector<appfw::FileHandle>, appfw::ShellError> result) {
        ui::FileList files;
        bool failed = false;
        if (result) {
            for (const appfw::FileHandle& handle : *result) {
                ui::add_dropped_path(files, handle.path);
            }
        } else {
            failed = result.error().kind != appfw::ShellErrorKind::Cancelled;
        }
        done(std::move(files), failed);
        if (wake_ != nullptr) {
            wake_(wake_context_);
        }
    };
    switch (request.mode) {
    case Mode::Save: {
        appfw::SaveDialogSpec spec;
        spec.title = std::move(request.title);
        spec.filters = filters_of(request.accept);
        spec.suggested_name = std::move(request.suggested_name);
        return shell_.submit_save_dialog(std::move(spec), std::move(answer)).has_value();
    }
    case Mode::Folder: {
        appfw::FolderDialogSpec spec;
        spec.title = std::move(request.title);
        return shell_.submit_folder_dialog(std::move(spec), std::move(answer)).has_value();
    }
    case Mode::Open:
        break;
    }
    appfw::OpenDialogSpec spec;
    spec.title = std::move(request.title);
    spec.filters = filters_of(request.accept);
    spec.multiple = request.multiple;
    return shell_.submit_open_dialog(std::move(spec), std::move(answer)).has_value();
}

} // namespace tessera::app::detail
