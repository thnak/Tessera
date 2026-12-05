// SPDX-License-Identifier: MIT
//
// `NodeMetadata` - element metadata, ARIA attributes, event bindings, inline styles and the paint
// payload (docs/architecture/god-type-audit-v1.md section 3.1, slice 2). The type owns storage and
// returns the dirty domain a mutation implies; the `Node` forwarders at the bottom of this file
// turn that answer into the node's dirty marks, so the frame policy stays on the tree and this TU
// never touches geometry or scroll state.

#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_metadata.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui {
namespace {

// Truncates to at most `max_bytes` without splitting a UTF-8 code point.
std::string truncate_utf8(std::string_view text, std::size_t max_bytes) {
    if (text.size() <= max_bytes) {
        return std::string(text);
    }
    std::size_t end = max_bytes;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) {
        --end;
    }
    return std::string(text.substr(0, end));
}

constexpr std::string_view kAriaModal = "aria-modal";

// Whether an aria table holds the `aria-modal` attribute, for the process-wide count that lets the
// accessibility build skip its search for a modal dialog. A template so it can name the private
// table type without befriending a free function.
template<typename Table> bool aria_holds_modal(const Table& table) {
    for (std::size_t i = 0; i < table.count; ++i) {
        if (table.items[i].name == kAriaModal) {
            return true;
        }
    }
    return false;
}

// Element metadata is borrowed (docs/design/scene-graph.md section 5), so a cap only shortens the
// view; it never copies or allocates.
std::string_view bounded_view(std::string_view text, std::size_t max_bytes) {
    return text.substr(0, std::min(text.size(), max_bytes));
}

} // namespace

Dirty NodeMetadata::set_part(std::string_view part) {
    const std::string_view next = bounded_view(part, kMaxMetadataBytes);
    if (next.empty()) {
        return clear_part();
    }
    if (component_metadata_ && component_metadata_->part == next) {
        return Dirty::Clean;
    }
    if (!component_metadata_) {
        component_metadata_ = std::make_unique<ComponentMetadata>();
    }
    component_metadata_->part = next;
    // `part` is a selector input for the host's `::part()` rules.
    return Dirty::Style;
}

Dirty NodeMetadata::clear_part() {
    if (!component_metadata_ || component_metadata_->part.empty()) {
        return Dirty::Clean;
    }
    component_metadata_->part = {};
    return Dirty::Style;
}

std::string_view NodeMetadata::element_tag() const {
    return component_metadata_ ? component_metadata_->element_tag : std::string_view{};
}

Dirty NodeMetadata::set_element_tag(std::string_view tag) {
    const std::string_view next = bounded_view(tag, kMaxMetadataBytes);
    if (element_tag() == next) {
        return Dirty::Clean;
    }
    if (!component_metadata_) {
        component_metadata_ = std::make_unique<ComponentMetadata>();
    }
    component_metadata_->element_tag = next;
    return Dirty::Style;
}

Dirty NodeMetadata::set_component_name(std::string_view component) {
    const std::string_view next = bounded_view(component, kMaxMetadataBytes);
    if (next.empty()) {
        return clear_component_name();
    }
    if (component_metadata_ && component_metadata_->component_name == next) {
        return Dirty::Clean;
    }
    if (!component_metadata_) {
        component_metadata_ = std::make_unique<ComponentMetadata>();
    }
    component_metadata_->component_name = next;
    // Types the host for matching, so every `::part()` rule of the subtree re-resolves.
    return Dirty::Style;
}

Dirty NodeMetadata::clear_component_name() {
    if (!component_metadata_ || component_metadata_->component_name.empty()) {
        return Dirty::Clean;
    }
    component_metadata_->component_name = {};
    return Dirty::Style;
}

bool NodeMetadata::set_aria(std::string_view name, std::string_view value) {
    const std::string_view bounded_name = bounded_view(name, kMaxAriaNameBytes);
    if (bounded_name.empty()) {
        return false;
    }
    const std::string_view bounded_value =
        bounded_view(value, bounded_name == "aria-href" ? kMaxAriaHrefBytes : kMaxAriaValueBytes);
    if (!aria_) {
        aria_ = std::make_unique<AriaTable>();
    }
    for (std::size_t i = 0; i < aria_->count; ++i) {
        if (aria_->items[i].name == bounded_name) {
            aria_->items[i].value = bounded_value;
            return true;
        }
    }
    if (aria_->count == kMaxAriaPairs) {
        return false;
    }
    aria_->items[aria_->count++] = AriaAttribute{bounded_name, bounded_value};
    if (bounded_name == kAriaModal) {
        note_aria_modal_change(true);
    }
    return true;
}

void NodeMetadata::clear_aria() {
    if (aria_) {
        if (aria_holds_modal(*aria_)) {
            note_aria_modal_change(false);
        }
        aria_->count = 0;
    }
}

bool NodeMetadata::bind_event(EventType type, BoundEventHandler handler, void* context) {
    if (handler == nullptr) {
        return false;
    }
    if (!event_bindings_) {
        event_bindings_ = std::make_unique<BindingTable>();
    }
    if (event_bindings_->count == kMaxEventBindings) {
        return false;
    }
    event_bindings_->items[event_bindings_->count++] = EventBinding{type, handler, context};
    return true;
}

bool NodeMetadata::unbind_event(EventType type) {
    if (!event_bindings_) {
        return false;
    }
    BindingTable& table = *event_bindings_;
    for (std::size_t i = 0; i < table.count; ++i) {
        if (table.items[i].type != type) {
            continue;
        }
        for (std::size_t j = i; j + 1 < table.count; ++j) {
            table.items[j] = table.items[j + 1];
        }
        --table.count;
        table.items[table.count] = EventBinding{};
        return true;
    }
    return false;
}

void NodeMetadata::clear_event_bindings() {
    if (event_bindings_) {
        event_bindings_->count = 0;
    }
}

bool NodeMetadata::has_event_binding(EventType type) const {
    for (const EventBinding& binding : event_bindings()) {
        if (binding.type == type) {
            return true;
        }
    }
    return false;
}

std::size_t NodeMetadata::run_event_bindings(const Event& event) const {
    std::size_t invoked = 0;
    for (const EventBinding& binding : event_bindings()) {
        if (binding.type == event.type) {
            binding.handler(binding.context, event);
            ++invoked;
        }
    }
    return invoked;
}

StyleWrite NodeMetadata::set_inline_style(std::string_view name, std::string_view value) {
    const std::string_view bounded_name = bounded_view(name, kMaxInlineStyleNameBytes);
    if (bounded_name.empty()) {
        return {};
    }
    const std::string_view bounded_value = bounded_view(value, kMaxInlineStyleValueBytes);
    if (!inline_style_) {
        inline_style_ = std::make_unique<InlineStyleTable>();
    }
    InlineStyleTable& table = *inline_style_;
    for (std::size_t i = 0; i < table.count; ++i) {
        if (table.items[i].name != bounded_name) {
            continue;
        }
        if (table.items[i].value == bounded_value) {
            return {true, Dirty::Clean};
        }
        table.items[i].value = bounded_value;
        return {true, Dirty::Style};
    }
    if (table.count == kMaxInlineStyleDeclarations) {
        return {};
    }
    table.items[table.count++] = InlineStyleDeclaration{bounded_name, bounded_value};
    return {true, Dirty::Style};
}

bool NodeMetadata::remove_inline_style(std::string_view name) {
    if (!inline_style_) {
        return false;
    }
    InlineStyleTable& table = *inline_style_;
    for (std::size_t i = 0; i < table.count; ++i) {
        if (table.items[i].name != name) {
            continue;
        }
        for (std::size_t j = i + 1; j < table.count; ++j) {
            table.items[j - 1] = table.items[j];
        }
        --table.count;
        return true;
    }
    return false;
}

Dirty NodeMetadata::clear_inline_style() {
    if (!inline_style_ || inline_style_->count == 0) {
        return Dirty::Clean;
    }
    inline_style_->count = 0;
    return Dirty::Style;
}

NodeMetadata::NodeMetadata() = default;
NodeMetadata::NodeMetadata(NodeMetadata&& other) noexcept = default;
NodeMetadata::~NodeMetadata() {
    if (aria_ && aria_holds_modal(*aria_)) {
        note_aria_modal_change(false);
    }
}

const std::optional<PaintData>& NodeMetadata::paint_data() const {
    static const std::optional<PaintData> kNone;
    return paint_data_ ? *paint_data_ : kNone;
}

namespace {

// A text payload that goes from empty to non-empty (or back) changes what layout measures: an empty
// text leaf is an ordinary box with no content size, and gets its measured size only once it has
// text. Without a re-layout it stays 0x0 and its new text never paints (a list row's check box
// that starts blank). Any other text change keeps the paint-only contract: the box was already
// measured, and the glyphs are laid out at paint time (D9).
bool crosses_empty_text(const std::optional<PaintData>& before,
                        const std::optional<PaintData>& after) {
    if (!before || !after || before->kind != PaintKind::Text || after->kind != PaintKind::Text) {
        return false;
    }
    return before->empty() != after->empty();
}

} // namespace

Dirty NodeMetadata::set_paint_data(std::optional<PaintData> data) {
    if (data) {
        data->text = truncate_utf8(data->text, PaintData::kMaxTextBytes);
    }
    if (paint_data() == data) {
        return Dirty::Clean;
    }
    const bool measure_changed = crosses_empty_text(paint_data(), data);
    if (!data) {
        paint_data_.reset();
    } else if (paint_data_) {
        *paint_data_ = std::move(data);
    } else {
        paint_data_ = std::make_unique<std::optional<PaintData>>(std::move(data));
    }
    // Empty <-> non-empty text re-resolves style and re-runs layout (see crosses_empty_text);
    // everything else is a paint payload change only.
    return measure_changed ? Dirty::Layout | Dirty::Paint | Dirty::Render
                           : Dirty::Paint | Dirty::Render;
}

Dirty NodeMetadata::clear_paint_data() {
    return set_paint_data(std::nullopt);
}

// --- Node forwarders ------------------------------------------------------------------------
//
// The public surface stays on `Node` so no call site moved with the split; each setter only turns
// the domain the stored type reported into the node's dirty marks. Identity and decor values are
// stored by `NodeIdentity` and `NodeDecor`; the attachments (`NodeMetadata`) are stored only once
// something is attached, so a clear on a node without them is a no-op and a read answers from a
// shared empty record.

void NodeMetadataApi::set_element_kind(std::string_view kind) {
    node().ident().kind = ElementKind::named(kind);
}

void NodeMetadataApi::set_element_kind(ElementKind kind) {
    node().ident().kind = kind;
}

void NodeMetadataApi::set_element_id(std::string_view id) {
    Node& self = node();
    self.mark_dirty(self.ident().names.set_element_id(id));
}

void NodeMetadataApi::clear_element_id() {
    Node& self = node();
    self.mark_dirty(self.ident().names.clear_element_id());
}

void NodeMetadataApi::set_class_name(std::string_view class_name) {
    Node& self = node();
    self.mark_dirty(self.ident().names.set_class_name(class_name));
}

void NodeMetadataApi::clear_class_name() {
    Node& self = node();
    self.mark_dirty(self.ident().names.clear_class_name());
}

void NodeMetadataApi::set_part(std::string_view part) {
    Node& self = node();
    if (bounded_view(part, kMaxMetadataBytes).empty()) {
        clear_part();
        return;
    }
    self.mark_dirty(self.slot<NodeMetadata>().set_part(part));
}

void NodeMetadataApi::clear_part() {
    Node& self = node();
    if (NodeMetadata* attached = self.parts_->find<NodeMetadata>()) {
        self.mark_dirty(attached->clear_part());
    }
}

void NodeMetadataApi::set_element_tag(std::string_view tag) {
    Node& self = node();
    if (self.peek<NodeMetadata>().element_tag() == bounded_view(tag, kMaxMetadataBytes)) {
        return;
    }
    self.mark_dirty(self.slot<NodeMetadata>().set_element_tag(tag));
}

void NodeMetadataApi::set_component_name(std::string_view component) {
    Node& self = node();
    if (bounded_view(component, kMaxMetadataBytes).empty()) {
        clear_component_name();
        return;
    }
    // Types the host for matching, so every `::part()` rule of the subtree re-resolves.
    const Dirty flags = self.slot<NodeMetadata>().set_component_name(component);
    if (flags != Dirty::Clean) {
        self.mark_subtree_dirty(flags);
    }
}

void NodeMetadataApi::clear_component_name() {
    Node& self = node();
    NodeMetadata* attached = self.parts_->find<NodeMetadata>();
    if (attached == nullptr) {
        return;
    }
    const Dirty flags = attached->clear_component_name();
    if (flags != Dirty::Clean) {
        self.mark_subtree_dirty(flags);
    }
}

void NodeMetadataApi::set_automation_id(std::uint64_t automation_id) {
    node().write_slot<NodeDecor>([&](NodeDecor& decor) {
        const bool changed = decor.automation_id != automation_id;
        decor.automation_id = automation_id;
        return changed;
    });
}

void NodeMetadataApi::set_role(std::string_view role) {
    const std::string_view next = bounded_view(role, kMaxMetadataBytes);
    node().write_slot<NodeDecor>([&](NodeDecor& decor) {
        const bool changed = decor.role != next;
        decor.role = next;
        return changed;
    });
}

void NodeMetadataApi::clear_role() {
    set_role({});
}

bool NodeMetadataApi::set_inline_style(std::string_view name, std::string_view value) {
    Node& self = node();
    const StyleWrite write = self.slot<NodeMetadata>().set_inline_style(name, value);
    self.mark_dirty(write.dirty);
    return write.accepted;
}

bool NodeMetadataApi::remove_inline_style(std::string_view name) {
    Node& self = node();
    NodeMetadata* attached = self.parts_->find<NodeMetadata>();
    if (attached == nullptr || !attached->remove_inline_style(name)) {
        return false;
    }
    self.mark_dirty(Dirty::Style);
    return true;
}

void NodeMetadataApi::clear_inline_style() {
    Node& self = node();
    if (NodeMetadata* attached = self.parts_->find<NodeMetadata>()) {
        self.mark_dirty(attached->clear_inline_style());
    }
}

bool NodeMetadataApi::set_aria(std::string_view name, std::string_view value) {
    return node().slot<NodeMetadata>().set_aria(name, value);
}

void NodeMetadataApi::clear_aria() {
    if (NodeMetadata* attached = node().parts_->find<NodeMetadata>()) {
        attached->clear_aria();
    }
}

bool NodeMetadataApi::bind_event(EventType type, BoundEventHandler handler, void* context) {
    return node().slot<NodeMetadata>().bind_event(type, handler, context);
}

bool NodeMetadataApi::unbind_event(EventType type) {
    NodeMetadata* attached = node().parts_->find<NodeMetadata>();
    return attached != nullptr && attached->unbind_event(type);
}

void NodeMetadataApi::clear_event_bindings() {
    if (NodeMetadata* attached = node().parts_->find<NodeMetadata>()) {
        attached->clear_event_bindings();
    }
}

void NodeMetadataApi::set_paint_data(std::optional<PaintData> data) {
    Node& self = node();
    if (!data && self.parts_->find<NodeMetadata>() == nullptr) {
        return;
    }
    self.mark_dirty(self.slot<NodeMetadata>().set_paint_data(std::move(data)));
}

void NodeMetadataApi::clear_paint_data() {
    Node& self = node();
    if (NodeMetadata* attached = self.parts_->find<NodeMetadata>()) {
        self.mark_dirty(attached->clear_paint_data());
    }
}

} // namespace tessera::ui
