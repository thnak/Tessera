// SPDX-License-Identifier: MIT

#include "tessera/ui/behavior/file_dialog.hpp"

#include <string_view>
#include <utility>

namespace tessera::ui::behavior {
namespace {

// The manifest's option order.
constexpr std::string_view kOptionNames[] = {"open",     "mode",          "title",  "accept",
                                             "multiple", "suggestedName", "onFile", "onClose"};

std::string_view text_arg(const ArgsView& args, std::string_view name) {
    const ArgValue* const value = args.find(name, kOptionNames);
    return value != nullptr && value->kind == ArgValue::Kind::String ? value->text
                                                                     : std::string_view();
}

bool bool_arg(const ArgsView& args, std::string_view name) {
    const ArgValue* const value = args.find(name, kOptionNames);
    return value != nullptr && value->kind == ArgValue::Kind::Bool && value->boolean;
}

std::uint32_t handler_arg(const ArgsView& args, std::string_view name) {
    const ArgValue* const value = args.find(name, kOptionNames);
    return value != nullptr && value->kind == ArgValue::Kind::Handler ? value->handler : 0;
}

FileDialogRequest::Mode mode_of(std::string_view mode) {
    if (mode == "save") {
        return FileDialogRequest::Mode::Save;
    }
    return mode == "folder" ? FileDialogRequest::Mode::Folder : FileDialogRequest::Mode::Open;
}

} // namespace

void FileDialog::attach(const Targets& targets, const Services& services, const ArgsView& args) {
    (void)targets; // no target: the dialog is the window's
    detach();
    self_ = std::make_shared<FileDialog*>(this);
    host_ = services.file_dialogs;
    dispatch_ = services.dispatch;
    bindings_ = host_ != nullptr ? host_->reserve_bindings() : 0;
    apply(args);
}

void FileDialog::update(const ArgsView& args) {
    if (self_ != nullptr) {
        apply(args);
    }
}

void FileDialog::detach() {
    self_.reset();
    host_ = nullptr;
    dispatch_ = {};
    files_ = {};
    bindings_ = file_handler_ = close_handler_ = 0;
    open_ = pending_ = failed_ = false;
    publish();
}

std::span<const OutputValue> FileDialog::outputs() const {
    return outputs_;
}

std::uint32_t FileDialog::handler_for_binding(std::uint32_t fired) const {
    if (bindings_ == 0 || fired < bindings_) {
        return 0;
    }
    const std::uint32_t offset = fired - bindings_;
    if (offset == kFileDialogCloseOffset) {
        return close_handler_;
    }
    return offset < files_.paths.size() ? file_handler_ : 0;
}

CallbackPayload FileDialog::payload_for_binding(std::uint32_t fired) const {
    CallbackPayload payload;
    if (bindings_ == 0 || fired < bindings_) {
        return payload;
    }
    const std::uint32_t offset = fired - bindings_;
    const auto count = static_cast<double>(files_.paths.size());
    if (offset == kFileDialogCloseOffset) {
        (void)payload.push_number(count);
    } else if (offset < files_.paths.size()) {
        const std::string& path = files_.paths[offset];
        (void)payload.push_string(path);
        (void)payload.push_string(dropped_file_name(path));
        (void)payload.push_number(offset);
        (void)payload.push_number(count);
    }
    return payload;
}

void FileDialog::apply(const ArgsView& args) {
    file_handler_ = handler_arg(args, "onFile");
    close_handler_ = handler_arg(args, "onClose");
    const bool now = bool_arg(args, "open");
    const bool rising = now && !open_;
    open_ = now;
    if (rising && !pending_) {
        show(args);
    }
    publish();
}

void FileDialog::show(const ArgsView& args) {
    failed_ = host_ == nullptr;
    if (failed_) {
        return;
    }
    FileDialogRequest request;
    request.mode = mode_of(text_arg(args, "mode"));
    request.title = text_arg(args, "title");
    request.accept = text_arg(args, "accept");
    request.suggested_name = text_arg(args, "suggestedName");
    request.multiple = bool_arg(args, "multiple");
    pending_ = true;
    const std::weak_ptr<FileDialog*> self = self_;
    const bool shown = host_->open(std::move(request), [self](FileList files, bool failed) {
        if (const std::shared_ptr<FileDialog*> alive = self.lock()) {
            (*alive)->complete(std::move(files), failed);
        }
    });
    if (!shown) {
        pending_ = false;
        failed_ = true;
    }
}

void FileDialog::complete(FileList files, bool failed) {
    files_ = std::move(files);
    pending_ = false;
    failed_ = failed;
    publish();
    std::array<std::uint32_t, kMaxDropFiles + 1> fired{};
    std::size_t count = 0;
    if (file_handler_ != 0) {
        for (std::size_t index = 0; index < files_.paths.size() && index < kMaxDropFiles; ++index) {
            fired[count++] = bindings_ + static_cast<std::uint32_t>(index);
        }
    }
    if (close_handler_ != 0) {
        fired[count++] = bindings_ + kFileDialogCloseOffset;
    }
    // With nothing to call this still refreshes the outputs the component reads.
    const Services::DispatchSink dispatch = dispatch_;
    if (dispatch.run != nullptr) {
        dispatch.run(dispatch.context, std::span<const std::uint32_t>(fired.data(), count));
    }
}

void FileDialog::publish() {
    outputs_[0].kind = OutputValue::Kind::Bool;
    outputs_[0].boolean = pending_;
    outputs_[1].kind = OutputValue::Kind::Bool;
    outputs_[1].boolean = failed_;
}

std::unique_ptr<Behavior> create_file_dialog() {
    return std::make_unique<FileDialog>();
}

} // namespace tessera::ui::behavior
