// SPDX-License-Identifier: MIT

#include "tessera/ui/behavior/document_title.hpp"
#include "tessera/ui/behavior/window_title.hpp"

#include <string_view>

namespace tessera::ui::behavior {
namespace {

// The manifest's option order: `title`.
constexpr std::string_view kOptionNames[] = {"title"};

} // namespace

DocumentTitle::~DocumentTitle() {
    detach();
}

void DocumentTitle::attach(const Targets& targets, const Services& services, const ArgsView& args) {
    (void)targets; // the title belongs to the window, not to an element
    sink_ = services.window_title;
    attached_ = true;
    applied_ = false;
    if (sink_ != nullptr) {
        previous_ = sink_->title();
    }
    apply(args);
}

void DocumentTitle::update(const ArgsView& args) {
    if (attached_) {
        apply(args);
    }
}

void DocumentTitle::detach() {
    if (sink_ != nullptr && applied_) {
        sink_->set_title(previous_);
    }
    sink_ = nullptr;
    attached_ = false;
    applied_ = false;
    previous_.clear();
    current_.clear();
}

std::span<const OutputValue> DocumentTitle::outputs() const {
    return {};
}

void DocumentTitle::apply(const ArgsView& args) {
    const ArgValue* title = args.find("title", kOptionNames);
    if (sink_ == nullptr || title == nullptr || title->kind != ArgValue::Kind::String) {
        return;
    }
    if (applied_ && current_ == title->text) {
        return;
    }
    current_.assign(title->text);
    sink_->set_title(current_);
    applied_ = true;
}

std::unique_ptr<Behavior> create_document_title() {
    return std::make_unique<DocumentTitle>();
}

} // namespace tessera::ui::behavior
