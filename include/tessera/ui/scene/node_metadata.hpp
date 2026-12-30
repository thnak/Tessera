// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/name_ids.hpp"
#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/scene/aria_key.hpp"
#include "tessera/ui/scene/element_kind.hpp"
#include "tessera/ui/scene/event_type.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// Element metadata of one scene node: what selector matching, codegen and the accessibility bridge
// read (part, component, tag and the tables), the bounded aria
// pair table, the inline style declarations, the generated event bindings, and the optional paint
// payload. Extracted from `ui::Node` (docs/architecture/god-type-audit-v1.md section 3.1, slice 2)
// so a change to one of those rules starts in its own header instead of the tree's most-included
// one.
//
// The type owns storage and no frame policy: a mutator returns the dirty domain its change implies
// (`Dirty::Clean` when nothing changed) and the owner applies it. That keeps "which domain does
// this rule invalidate" in one place and lets a metadata change compile without the geometry,
// scroll or interaction declarations.
//
// The storage layout is deliberately unchanged - plain views inline, each rare payload behind one
// lazily allocated pointer - because `kNodeSizeBudget` and the allocation-count test encode a
// measured decision for 10k-node screens (docs/design/performance.md, memory budgets).
namespace tessera::ui {

// Only ever named through a reference in a function-pointer signature and a dispatch call, so the
// payload header is not needed here. `event_type.hpp` above supplies `EventType`, which the binding
// table stores by value.
struct Event;

// Held behind a `unique_ptr`, so a forward declaration is enough for the member. The constructor
// and destructor are out of line for exactly this reason: their implicit versions instantiate
// `unique_ptr<optional<PaintData>>::~unique_ptr`, which needs the complete type.
struct PaintData;

// Element metadata is borrowed (docs/design/scene-graph.md section 5): every string is a view the
// caller keeps alive, so the caps below shorten a view and nothing here copies text into the node.
inline constexpr std::size_t kMaxMetadataBytes = 256;
// A class attribute is a list, and utility-class CSS writes hundreds of bytes of it per element; a
// cut list loses its last classes without a diagnostic, so it has its own, larger cap.
inline constexpr std::size_t kMaxClassListBytes = 4096;
inline constexpr std::size_t kMaxAriaPairs = 16;
inline constexpr std::size_t kMaxAriaNameBytes = 32;
inline constexpr std::size_t kMaxAriaValueBytes = 128;
// `aria-href` (the lowering of `a href`) is a URL a click navigates to, so a truncated value would
// go somewhere else. It is the one pair with a longer cap, equal to `kMaxShellUrlBytes`.
inline constexpr std::size_t kMaxAriaHrefBytes = 2048;
inline constexpr std::size_t kMaxInlineStyleDeclarations = 20;
inline constexpr std::size_t kMaxInlineStyleNameBytes = 64;
inline constexpr std::size_t kMaxInlineStyleValueBytes = 256;
inline constexpr std::size_t kMaxEventBindings = 8;

struct AriaAttribute {
    std::string_view name; // the full attribute name, for example `aria-label`
    std::string_view value;

    bool operator==(const AriaAttribute&) const = default;
};

// Inline style declarations (compiler `style={{...}}`, docs/design/compiler.md section 11).
// Bounded and borrowed like the metadata views; the style tree applies them with Origin::Inline
// after the cascade.
class InlineStyleDeclaration {
public:
    enum class Kind : std::uint8_t { Text, Typed };

    InlineStyleDeclaration() = default;
    [[nodiscard]] static InlineStyleDeclaration text(std::string_view name,
                                                     std::string_view value) noexcept {
        InlineStyleDeclaration out;
        out.kind_ = Kind::Text;
        out.payload_.text = TextPayload{name, value};
        return out;
    }
    [[nodiscard]] static InlineStyleDeclaration typed_value(style::PropertyId property,
                                                            style::ComputedValue value) noexcept {
        InlineStyleDeclaration out;
        out.kind_ = Kind::Typed;
        out.payload_.typed = TypedPayload{property, value};
        return out;
    }

    // Both kinds read back and remove by name: a typed declaration uses the static canonical
    // property name (`property_name(property)`), a text declaration its borrowed input name.
    [[nodiscard]] std::string_view name() const noexcept {
        return kind_ == Kind::Text ? payload_.text.name
                                   : style::property_name(payload_.typed.property);
    }
    // The authored CSS text of a text declaration, borrowed from the caller. Empty for a typed
    // declaration: ADR-085 slice 7c removed the owned canonical text, so a typed declaration stores
    // only the typed value and computes its text on demand (`inline_value_text`).
    [[nodiscard]] std::string_view value() const noexcept {
        return kind_ == Kind::Text ? payload_.text.value : std::string_view{};
    }
    // Set when the declaration carries a typed value (slice 6 scalar, slice 7b keyword/colour/
    // aggregate); `Count`/`None` for a raw text declaration.
    [[nodiscard]] style::PropertyId property() const noexcept {
        return kind_ == Kind::Typed ? payload_.typed.property : style::PropertyId::Count;
    }
    [[nodiscard]] style::ComputedValue typed() const noexcept {
        return kind_ == Kind::Typed ? payload_.typed.value : style::ComputedValue{};
    }
    [[nodiscard]] Kind kind() const noexcept {
        return kind_;
    }
    [[nodiscard]] bool is_typed() const noexcept {
        return kind_ == Kind::Typed;
    }

    bool operator==(const InlineStyleDeclaration& other) const noexcept {
        if (kind_ != other.kind_) {
            return false;
        }
        return kind_ == Kind::Text ? payload_.text.name == other.payload_.text.name &&
                                         payload_.text.value == other.payload_.text.value
                                   : payload_.typed.property == other.payload_.typed.property &&
                                         payload_.typed.value == other.payload_.typed.value;
    }

private:
    struct TextPayload {
        std::string_view name;
        std::string_view value;
    };
    struct TypedPayload {
        style::PropertyId property = style::PropertyId::Count;
        style::ComputedValue value{};
    };
    union Payload {
        TextPayload text;
        TypedPayload typed;
        Payload() noexcept
            : text{} {}
        ~Payload() {}
    };
    Payload payload_{};
    Kind kind_ = Kind::Text;
};

static_assert(sizeof(InlineStyleDeclaration) == 40 || sizeof(void*) != 8,
              "an inline declaration stays 40 bytes: 32 bytes of payload plus its kind");

// Generated event bindings (docs/design/scene-graph.md section 6). Storage is bounded and
// allocation-free: at most kMaxEventBindings per node, invoked at the Target phase after the node's
// own on_event listeners and before bubbling. A binding receives a read-only const Event&, so it
// cannot consume the event.
using BoundEventHandler = void (*)(void* context, const Event& event);

struct EventBinding {
    EventType type = EventType::PointerDown;
    // Issue #1861: `on<Gesture>Capture` bindings run in the capture phase (root -> target-1, and
    // on the target before its target listener); every other binding runs at Target/bubble.
    bool capture = false;
    // The node's own default action for the event (a text field's editing command): it runs after
    // the whole capture/target/bubble dispatch, and only when no handler prevented the default.
    bool default_action = false;
    BoundEventHandler handler = nullptr;
    void* context = nullptr;
};

// Result of an inline-style write: whether the declaration was stored (false at the table cap or
// for an empty name) and which dirty domain the write implies. They are separate because rewriting
// the same declaration is accepted but changes nothing, so it must not dirty the frame.
struct StyleWrite {
    bool accepted = false;
    Dirty dirty = Dirty::Clean;

    bool operator==(const StyleWrite&) const = default;
};

// The attachments slot of a node's parts block (node_parts.hpp, slot 4): the five lazily allocated
// payloads - ARIA pairs, inline style, event bindings, the component record and the paint payload -
// as five pointers, 40 bytes. Identity (kind, id, class) lives in `NodeIdentity` and the role,
// automation id and item key in `NodeDecor`; a node that never sets an attachment never stores
// this slot at all. Movable, because the block that holds it is reallocated when a later slot is
// first stored.
class NodeMetadata {
public:
    // Out of line: the implicit versions instantiate
    // `unique_ptr<optional<PaintData>>::~unique_ptr`, which needs the complete `PaintData` - the
    // include this header deliberately avoids. See the forward-declaration note above.
    NodeMetadata();
    ~NodeMetadata();
    NodeMetadata(const NodeMetadata&) = delete;
    NodeMetadata& operator=(const NodeMetadata&) = delete;
    NodeMetadata(NodeMetadata&& other) noexcept;
    NodeMetadata& operator=(NodeMetadata&&) = delete;

    // The `part` attribute (stylesheet-v1 section 6.3, ADR-047 item 3): the names that expose this
    // element to its component host's `::part(name)`.
    // Held as an interned class list (ADR-086): style capture copies the handle, and a generated
    // component writes a build-time constant. The text overload interns once and is the path of
    // the interpreter, hot reload and hand-written scenes.
    [[nodiscard]] std::string_view part() const;
    [[nodiscard]] style::ClassList part_list() const {
        return component_metadata_ ? component_metadata_->part : style::ClassList::None;
    }
    Dirty set_part(std::string_view part);
    Dirty set_part(style::ClassList part);
    Dirty clear_part();

    // The component a component instance host was built from (`Button`); empty elsewhere. It types
    // the host for matching, so `::part()` can name it; the caller must mark the whole subtree,
    // because every descendant's rules are re-evaluated against it.
    [[nodiscard]] std::string_view component_name() const;
    [[nodiscard]] style::Symbol component_symbol() const {
        return component_metadata_ ? component_metadata_->component_name : style::Symbol::None;
    }
    Dirty set_component_name(std::string_view component);
    Dirty set_component_name(style::Symbol component);
    Dirty clear_component_name();

    // The text runtime attached to this node, when it is a controlled text field (issue #1273).
    // Borrowed; null elsewhere. The app-layer caret seam reads it while walking the tree, so a
    // field inside a nested component is reached from the window root with no codegen accessor.
    [[nodiscard]] void* text_runtime() const {
        return component_metadata_ ? component_metadata_->text_runtime : nullptr;
    }
    // Stores or clears the borrowed runtime. Touches no dirty domain: it is a lookup, not paint.
    void set_text_runtime(void* runtime);

    [[nodiscard]] std::string_view element_tag() const;
    [[nodiscard]] style::Symbol element_tag_symbol() const {
        return component_metadata_ ? component_metadata_->element_tag : style::Symbol::None;
    }
    Dirty set_element_tag(std::string_view tag);
    Dirty set_element_tag(style::Symbol tag);

    // The manifest id of a `CustomElement` node (`Gauge`, `acme.Gauge`, issue #1432 slice 6); empty
    // elsewhere. The entry table and the element snapshot are the authority for lifecycle; this is
    // the node's build-time marker the mounting code reads to find the manifest entry.
    [[nodiscard]] std::string_view custom_element_id() const;
    [[nodiscard]] style::Symbol custom_element_symbol() const {
        return component_metadata_ ? component_metadata_->custom_element_id : style::Symbol::None;
    }
    Dirty set_custom_element_id(std::string_view id);
    Dirty set_custom_element_id(style::Symbol id);

    // Stores or replaces one `aria-*` pair. False when the pair cap is reached or the name is
    // empty; the name is truncated to kMaxAriaNameBytes and the value to kMaxAriaValueBytes.
    bool set_aria(std::string_view name, std::string_view value);
    // Generated-code form (ADR-086 slice 86e): the known key arrives as an enum constant, so no
    // name lookup or cap probe runs at run time. `Unknown` is rejected.
    bool set_aria(AriaKey key, std::string_view value);
    // Drops one pair; true when it existed. Pairs borrow their text, so an owner of that text
    // removes them before the text dies.
    bool remove_aria(std::string_view name);
    bool remove_aria(AriaKey key);
    void clear_aria();
    // The stored pairs in insertion order: the accessor the accessibility bridge consumes.
    [[nodiscard]] std::span<const AriaAttribute> aria_attributes() const {
        return aria_ ? std::span<const AriaAttribute>(aria_->items.data(), aria_->count)
                     : std::span<const AriaAttribute>();
    }
    // The parsed boolean, enumerated and live-region states (ADR-086 slice 86d): derived once at
    // set time into `aria_state_`, so the accessibility pass reads a bit instead of scanning and
    // trimming the pair table. Absent attributes read as false / `AriaLive::Implicit`.
    [[nodiscard]] bool aria_hidden() const noexcept {
        return aria_state_.hidden();
    }
    [[nodiscard]] bool aria_modal() const noexcept {
        return aria_state_.modal();
    }
    [[nodiscard]] bool aria_disabled() const noexcept {
        return aria_state_.disabled();
    }
    [[nodiscard]] bool aria_selected() const noexcept {
        return aria_state_.selected();
    }
    [[nodiscard]] bool aria_checked() const noexcept {
        return aria_state_.checked();
    }
    [[nodiscard]] bool aria_expanded() const noexcept {
        return aria_state_.expanded();
    }
    [[nodiscard]] bool aria_expandable() const noexcept {
        return aria_state_.expandable();
    }
    [[nodiscard]] bool aria_current() const noexcept {
        return aria_state_.current();
    }
    [[nodiscard]] bool aria_has_popup() const noexcept {
        return aria_state_.has_popup();
    }
    [[nodiscard]] bool aria_invalid() const noexcept {
        return aria_state_.invalid();
    }
    [[nodiscard]] AriaLive aria_live() const noexcept {
        return aria_state_.live();
    }

    // Appends or replaces one text declaration from authored CSS (the Studio preview, hot reload,
    // the interpreter and designer-override path: the text is the input). `accepted` is false at
    // the declaration cap or for an empty name, and `dirty` is Clean when the pair was already
    // stored verbatim. The value is borrowed; the caller keeps it alive with the node.
    StyleWrite set_inline_style_text(std::string_view name, std::string_view value);
    // Typed inline writes (ADR-085 slices 6 and 7b). The value overload stores `value` directly
    // (no parse; scalars and inline-tag values); the text overload parses once at the call and
    // stores the typed result, falling back to a borrowed text declaration only for holes,
    // relative units, open-ended values and invalid text. Neither owns value text (slice 7c), so
    // `inline_style()` reads the typed value and computes text on demand. The value overload and
    // storage live in this library (`node_metadata_inline.cpp`); the text overload is in
    // `tessera_style` (`inline_style_setters.cpp`), which links this library, not the other way
    // round, so the storage primitive below is public only for that TU.
    StyleWrite set_inline_style(style::PropertyId property, style::ComputedValue value);
    StyleWrite set_inline_style(style::PropertyId property, std::string_view value);
    StyleWrite set_inline_style_impl(std::string_view name, std::string_view value,
                                     style::PropertyId property, style::ComputedValue typed);
    // Drops one declaration; true when it existed. A text declaration borrows its name and value,
    // so an owner of that text removes them before the text dies.
    bool remove_inline_style(std::string_view name);
    Dirty clear_inline_style();
    [[nodiscard]] std::span<const InlineStyleDeclaration> inline_style() const {
        return inline_style_ ? std::span<const InlineStyleDeclaration>(inline_style_->items.data(),
                                                                       inline_style_->count)
                             : std::span<const InlineStyleDeclaration>();
    }

    // False when `handler` is null or the node already has kMaxEventBindings bindings.
    bool bind_event(EventType type, BoundEventHandler handler, void* context = nullptr);
    // Issue #1861: the capture-phase form (`onDragCapture`, ...). Routed in dispatch_event_to's
    // capture pass instead of Target/bubble; otherwise identical to bind_event.
    bool bind_capture_event(EventType type, BoundEventHandler handler, void* context = nullptr);
    // The default-action form: runs after propagation, on the target only, unless a handler called
    // `preventDefault` (see EventBinding::default_action).
    bool bind_default_action(EventType type, BoundEventHandler handler, void* context = nullptr);
    // Removes the first binding for `type`; false when none was installed.
    bool unbind_event(EventType type);
    // Removes the first binding for `type` registered with `context` (identity compare); false
    // when none matches. The context-checked takedown a host that shares the binding table with
    // generated bindings needs: unlike `unbind_event(type)`, it can never remove somebody else's
    // same-type binding (issue #1704).
    bool unbind_event(EventType type, void* context);
    void clear_event_bindings();
    [[nodiscard]] bool has_event_binding(EventType type) const;
    [[nodiscard]] std::span<const EventBinding> event_bindings() const {
        return event_bindings_ ? std::span<const EventBinding>(event_bindings_->items.data(),
                                                               event_bindings_->count)
                               : std::span<const EventBinding>();
    }
    // Invokes every binding registered for `event.type` in registration order, in the requested
    // phase (`capture` selects the capture-phase bindings; default is Target/bubble). Called by
    // dispatch_event_to; returns the number of bindings invoked.
    std::size_t run_event_bindings(const Event& event, bool capture = false) const;
    void run_default_actions(const Event& event) const;

    // Optional app/compiler-supplied paint payload (D9): currently a text run painted after this
    // node's background and borders and inside the active clip. Purely visual - it never affects
    // layout, style, or hit testing. Text longer than PaintData::kMaxTextBytes is truncated at a
    // UTF-8 code-point boundary.
    // Defined in `node_metadata.cpp`: returning a reference to the empty slot needs the complete
    // `PaintData`, and this header must not include `paint_data.hpp`.
    [[nodiscard]] const std::optional<PaintData>& paint_data() const;
    Dirty set_paint_data(std::optional<PaintData> data);
    Dirty clear_paint_data();

private:
    bool add_event_binding(const EventBinding& binding);
    bool set_aria_entry(AriaKey key, std::string_view bounded_name, std::string_view bounded_value);
    // Rarely used payloads live behind lazily allocated pointers so a plain View pays one pointer
    // each instead of the full inline tables (docs/design/performance.md, memory budgets). A table
    // is allocated by the first set/bind and kept until the node dies; clearing only resets the
    // count, so a node that toggles a value never reallocates.
    struct AriaTable {
        std::array<AriaAttribute, kMaxAriaPairs> items{};
        std::size_t count = 0;
    };
    struct InlineStyleTable {
        std::array<InlineStyleDeclaration, kMaxInlineStyleDeclarations> items{};
        std::size_t count = 0;
    };
    struct BindingTable {
        std::array<EventBinding, kMaxEventBindings> items{};
        std::size_t count = 0;
    };
    // The component-library metadata (`part` names, the component name of a component instance
    // host, its element tag and the manifest id of a custom element). All are interned names
    // (ADR-086: four bytes each) and most nodes carry none, so they live behind one lazily
    // allocated record: a plain View pays the pointer only, exactly like the other rare payloads
    // above.
    struct ComponentMetadata {
        style::ClassList part = style::ClassList::None;
        style::Symbol component_name = style::Symbol::None;
        style::Symbol element_tag = style::Symbol::None;
        style::Symbol custom_element_id = style::Symbol::None;
        // The generated `TextInputRuntime` whose decoration carries this field's caret
        // (`TextInputRuntime::attach` sets it, issue #1273). Borrowed and typed as `void*` so this
        // header does not depend on the text layer; a node is never a component host and a field
        // at once today, so it shares this rare record with the three names above.
        void* text_runtime = nullptr;
    };

    ComponentMetadata& ensure_component_metadata();

    std::unique_ptr<AriaTable> aria_;
    std::unique_ptr<InlineStyleTable> inline_style_;
    std::unique_ptr<BindingTable> event_bindings_;
    std::unique_ptr<ComponentMetadata> component_metadata_;
    std::unique_ptr<std::optional<PaintData>> paint_data_;
    // The parsed aria flags and live enum (ADR-086 slice 86d). The node's first line is full, so
    // they live in the slack of this slot (five pointers plus four bytes in one 64-byte line);
    // the pair table itself stays the source of truth for text and attribute selectors.
    AriaState aria_state_{};
};

static_assert(sizeof(NodeMetadata) == 48 || sizeof(void*) != 8,
              "NodeMetadata is five pointers and the four-byte parsed aria state");

} // namespace tessera::ui
