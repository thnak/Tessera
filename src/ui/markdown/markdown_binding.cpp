// SPDX-License-Identifier: MIT

#include "markdown_internal.hpp"
#include "tessera/ui/markdown/markdown_binding.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::markdown {
namespace {

constexpr std::uint64_t kFnvOffset = 1469598103934665603ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

std::uint64_t hash_source(std::string_view source) noexcept {
    std::uint64_t hash = kFnvOffset;
    for (const char c : source) {
        hash = (hash ^ static_cast<std::uint8_t>(c)) * kFnvPrime;
    }
    return hash;
}

} // namespace

struct MarkdownBinding::Impl {
    explicit Impl(ui::Node* node) noexcept
        : host(node) {}

    static void notify_link(void* owner, const std::string& url) {
        auto* impl = static_cast<Impl*>(owner);
        if (impl != nullptr && impl->link_callback != nullptr) {
            impl->link_callback(impl->link_context, url);
        }
    }

    ui::Node* host = nullptr;
    Document document;
    std::vector<Diagnostic> diagnostics;
    std::string source_prefix;
    std::size_t source_bytes = 0;
    std::uint64_t source_hash = 0;
    bool has_source = false;
    std::size_t parse_count = 0;
    std::size_t build_count = 0;
    LinkCallback link_callback = nullptr;
    void* link_context = nullptr;
    std::vector<std::unique_ptr<detail::LinkTarget>> link_targets;
    std::vector<std::unique_ptr<paint::ImageLoadTracker>> image_trackers;
    std::size_t image_load_count = 0;
    std::size_t image_error_count = 0;
};

namespace detail {

void markdown_link_click_handler(void* context, const ui::Event& /*event*/) {
    const auto* target = static_cast<const LinkTarget*>(context);
    if (target != nullptr && target->notify != nullptr) {
        target->notify(target->owner, target->url);
    }
}

} // namespace detail

MarkdownBinding::MarkdownBinding(ui::Node* host) noexcept
    : impl_(std::make_unique<Impl>(host)) {}

MarkdownBinding::~MarkdownBinding() = default;
MarkdownBinding::MarkdownBinding(MarkdownBinding&&) noexcept = default;
MarkdownBinding& MarkdownBinding::operator=(MarkdownBinding&&) noexcept = default;

void MarkdownBinding::set_link_callback(LinkCallback callback, void* context) noexcept {
    if (impl_ != nullptr) {
        impl_->link_callback = callback;
        impl_->link_context = context;
    }
}

void MarkdownBinding::set_source(std::string_view source) {
    if (impl_ == nullptr) {
        return;
    }
    Impl& impl = *impl_;
    const std::uint64_t hash = hash_source(source);
    const std::size_t prefix_size = std::min(source.size(), std::size_t{kMaxMarkdownSourceBytes});
    if (impl.has_source && impl.source_hash == hash && impl.source_bytes == source.size() &&
        impl.source_prefix.size() == prefix_size &&
        std::memcmp(impl.source_prefix.data(), source.data(), prefix_size) == 0) {
        return; // memoized: no parse, no allocation, no node churn
    }
    ParseResult parsed = parse_markdown(source);
    // Store only a bounded prefix; the full content hash and original size complete the cache key.
    impl.source_prefix.assign(source.data(), prefix_size);
    impl.source_bytes = source.size();
    impl.source_hash = hash;
    impl.has_source = true;
    ++impl.parse_count;

    // Keep the old document, trackers, click targets and nodes alive until the new build has
    // replaced the children; declaration order makes the reverse destruction sequence destroy
    // old nodes first, then their targets/trackers, then the strings they borrowed.
    Document old_document = std::move(impl.document);
    std::vector<std::unique_ptr<paint::ImageLoadTracker>> old_trackers =
        std::move(impl.image_trackers);
    std::vector<std::unique_ptr<detail::LinkTarget>> old_targets = std::move(impl.link_targets);
    std::vector<std::unique_ptr<ui::Node>> old_nodes;
    if (impl.host != nullptr) {
        while (!impl.host->children().empty()) {
            ui::Node& child = *impl.host->children().front();
            old_nodes.push_back(impl.host->remove_child(child));
        }
    }
    impl.document = std::move(parsed.document);
    impl.diagnostics = std::move(parsed.diagnostics);
    impl.image_load_count = 0;
    impl.image_error_count = 0;
    detail::RenderContext context;
    context.host = impl.host;
    context.document = &impl.document;
    context.link_targets = &impl.link_targets;
    context.image_trackers = &impl.image_trackers;
    context.link_owner = &impl;
    context.link_notify = &Impl::notify_link;
    context.image_load_count = &impl.image_load_count;
    context.image_error_count = &impl.image_error_count;
    if (impl.host != nullptr) {
        detail::render_document(context);
    }
    ++impl.build_count;
    (void)old_document;
    (void)old_trackers;
    (void)old_targets;
    (void)old_nodes;
}

const Document& MarkdownBinding::document() const noexcept {
    static const Document kEmpty;
    return impl_ != nullptr ? impl_->document : kEmpty;
}

const std::vector<Diagnostic>& MarkdownBinding::diagnostics() const noexcept {
    static const std::vector<Diagnostic> kEmpty;
    return impl_ != nullptr ? impl_->diagnostics : kEmpty;
}

std::uint64_t MarkdownBinding::source_hash() const noexcept {
    return impl_ != nullptr ? impl_->source_hash : 0;
}

std::size_t MarkdownBinding::parse_count() const noexcept {
    return impl_ != nullptr ? impl_->parse_count : 0;
}

std::size_t MarkdownBinding::build_count() const noexcept {
    return impl_ != nullptr ? impl_->build_count : 0;
}

std::size_t MarkdownBinding::image_load_count() const noexcept {
    return impl_ != nullptr ? impl_->image_load_count : 0;
}

std::size_t MarkdownBinding::image_error_count() const noexcept {
    return impl_ != nullptr ? impl_->image_error_count : 0;
}

ui::Node* MarkdownBinding::host() const noexcept {
    return impl_ != nullptr ? impl_->host : nullptr;
}

} // namespace tessera::ui::markdown
