// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/markdown/document.hpp"
#include "tessera/ui/markdown/parser.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace tessera::ui {
class Node;
}

// The node side of the Markdown component (docs/specs/components/Markdown.md): it owns the current
// parsed Document, the parsed source cache, the rendered child nodes under its host node and the
// link/image-outcome state. `set_source` reparses and rebuilds children only when the source
// content changes (content hash plus an exact prefix/size check), so an unchanged Markdown node
// does no parse, allocation or node churn on the steady render path.
//
// Lifetimes: the host node outlives the binding while mounted (the generated component builds the
// node, then emplaces the binding in a member). The binding keeps the current Document and every
// string its child nodes borrow (aria values, link targets, image URLs) alive until those children
// are detached and destroyed; a rebuild detaches the old children first and destroys them before
// the old Document. The Markdown tree uses MarkdownBinding's own NodeId range (below the overlay
// and capsule ranges) so child ids are unique across every binding in the process.
namespace tessera::ui::markdown {

class MarkdownBinding final {
public:
    // Called when a rendered link span is activated. The URL is owned by the binding, so it stays
    // valid for the duration of the call.
    using LinkCallback = void (*)(void* context, const std::string& url);

    // `host` is the Markdown host scene node, configured by generated code (class `tmd`, label and
    // role). The binding appends and replaces its children; it never owns the host.
    explicit MarkdownBinding(ui::Node* host) noexcept;
    ~MarkdownBinding();

    MarkdownBinding(const MarkdownBinding&) = delete;
    MarkdownBinding& operator=(const MarkdownBinding&) = delete;
    MarkdownBinding(MarkdownBinding&&) noexcept;
    MarkdownBinding& operator=(MarkdownBinding&&) noexcept;

    void set_link_callback(LinkCallback callback, void* context) noexcept;

    // Parses `source` and renders it under `host` when its content changed. Source larger than
    // kMaxMarkdownSourceBytes is truncated at a UTF-8 boundary by the parser with an InputTooLarge
    // diagnostic; the full input still participates in the content hash.
    void set_source(std::string_view source);

    [[nodiscard]] const Document& document() const noexcept;
    [[nodiscard]] const std::vector<Diagnostic>& diagnostics() const noexcept;
    [[nodiscard]] std::uint64_t source_hash() const noexcept;
    [[nodiscard]] std::size_t parse_count() const noexcept;
    [[nodiscard]] std::size_t build_count() const noexcept;
    // Image load outcomes delivered through the existing ImageLoadTracker seam: one count per
    // resolved selection of a Markdown image (loaded / every candidate failed).
    [[nodiscard]] std::size_t image_load_count() const noexcept;
    [[nodiscard]] std::size_t image_error_count() const noexcept;
    [[nodiscard]] ui::Node* host() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tessera::ui::markdown
