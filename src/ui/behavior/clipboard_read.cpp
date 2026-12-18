// SPDX-License-Identifier: MIT

#include "tessera/hal/clipboard.hpp"
#include "tessera/ui/behavior/clipboard_read.hpp"

#include <expected>
#include <string_view>

namespace tessera::ui::behavior {
namespace {

// The manifest's option order: `active`.
constexpr std::string_view kOptionNames[] = {"active"};

} // namespace

void ClipboardRead::attach(const Targets& targets, const Services& services, const ArgsView& args) {
    (void)targets; // no target: the seam is the window's
    clipboard_ = services.clipboard;
    active_ = false;
    apply(args);
}

void ClipboardRead::update(const ArgsView& args) {
    apply(args);
}

void ClipboardRead::detach() {
    clipboard_ = nullptr;
    active_ = false;
    read_ok_ = false;
    failed_ = false;
    text_.clear();
    publish();
}

std::span<const OutputValue> ClipboardRead::outputs() const {
    return outputs_;
}

void ClipboardRead::apply(const ArgsView& args) {
    const ArgValue* active = args.find("active", kOptionNames);
    const bool now = active != nullptr && active->kind == ArgValue::Kind::Bool && active->boolean;
    const bool rising = now && !active_;
    active_ = now;
    if (rising) {
        read();
    } else if (!now) {
        read_ok_ = false;
    }
    publish();
}

void ClipboardRead::read() {
    if (clipboard_ == nullptr) {
        read_ok_ = false;
        failed_ = true;
        return;
    }
    std::expected<std::string, hal::ClipboardError> value = clipboard_->read_text();
    if (!value) {
        read_ok_ = false;
        failed_ = true;
        return;
    }
    text_ = std::move(*value);
    read_ok_ = true;
    failed_ = false;
}

void ClipboardRead::publish() {
    outputs_[0].kind = OutputValue::Kind::String;
    outputs_[0].text = text_;
    outputs_[1].kind = OutputValue::Kind::Bool;
    outputs_[1].boolean = read_ok_;
    outputs_[2].kind = OutputValue::Kind::Bool;
    outputs_[2].boolean = failed_;
}

std::unique_ptr<Behavior> create_clipboard_read() {
    return std::make_unique<ClipboardRead>();
}

} // namespace tessera::ui::behavior
