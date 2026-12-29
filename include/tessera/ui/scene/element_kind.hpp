// SPDX-License-Identifier: MIT
//
// The kind of a scene node ("View", "Text", "Button", ...): a 16-bit id, not a string. The set is
// open (the compiler emits the schema's element names, a custom element or a harness fixture adds
// its own), so an enum cannot be closed; instead the names the engine itself reads have constants
// and every other name is interned on first use into a bounded process-wide table. Comparing two
// kinds is an integer compare, and the node stores two bytes instead of a 16-byte string_view.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace tessera::ui {

class ElementKind {
public:
    using Id = std::uint16_t;

    // No kind (a freshly made node, or one cleared for recycling). Its name is empty.
    constexpr ElementKind() noexcept = default;

    // The kind called `name`, interned on first sight. A name over kMaxNameBytes is cut, the empty
    // name is the no-kind value, and a table that already holds kMaxDynamic custom names (far above
    // anything real) answers the no-kind value rather than growing without bound. Thread-safe;
    // the engine's own names are found without taking the lock.
    [[nodiscard]] static ElementKind named(std::string_view name);

    // The name this kind was made from. The view is valid for the life of the process.
    [[nodiscard]] std::string_view name() const noexcept;
    [[nodiscard]] constexpr bool empty() const noexcept {
        return id_ == 0;
    }
    [[nodiscard]] constexpr Id id() const noexcept {
        return id_;
    }

    // Read as its name where a string is wanted (a selector tag, a diagnostic).
    operator std::string_view() const noexcept { // NOLINT(google-explicit-constructor)
        return name();
    }

    friend constexpr bool operator==(ElementKind a, ElementKind b) noexcept {
        return a.id_ == b.id_;
    }
    friend bool operator==(ElementKind a, std::string_view b) noexcept {
        return a.name() == b;
    }

    static constexpr std::size_t kMaxNameBytes = 256;
    static constexpr Id kMaxDynamic = 1024;

    static const ElementKind View;
    static const ElementKind Text;
    static const ElementKind Button;
    static const ElementKind TextInput;
    static const ElementKind TextArea;
    static const ElementKind Image;
    static const ElementKind Path;
    static const ElementKind Scroll;
    static const ElementKind Spacer;
    static const ElementKind VirtualList;
    static const ElementKind VirtualGrid;
    static const ElementKind ErrorBoundary;
    static const ElementKind Suspense;
    static const ElementKind CustomElement;
    static const ElementKind Component;
    static const ElementKind Slot;
    static const ElementKind VirtualItem;
    static const ElementKind Canvas;

private:
    explicit constexpr ElementKind(Id id) noexcept
        : id_(id) {}

    Id id_ = 0;
};

inline constexpr ElementKind ElementKind::View{1};
inline constexpr ElementKind ElementKind::Text{2};
inline constexpr ElementKind ElementKind::Button{3};
inline constexpr ElementKind ElementKind::TextInput{4};
inline constexpr ElementKind ElementKind::TextArea{5};
inline constexpr ElementKind ElementKind::Image{6};
inline constexpr ElementKind ElementKind::Path{7};
inline constexpr ElementKind ElementKind::Scroll{8};
inline constexpr ElementKind ElementKind::Spacer{9};
inline constexpr ElementKind ElementKind::VirtualList{10};
inline constexpr ElementKind ElementKind::VirtualGrid{11};
inline constexpr ElementKind ElementKind::ErrorBoundary{12};
inline constexpr ElementKind ElementKind::Suspense{13};
inline constexpr ElementKind ElementKind::CustomElement{14};
inline constexpr ElementKind ElementKind::Component{15};
inline constexpr ElementKind ElementKind::Slot{16};
inline constexpr ElementKind ElementKind::VirtualItem{17};
// P18: the foreign-surface leaf (docs/design/canvas-seam.md section 5). Declared after the
// original seventeen so every existing builtin id is unchanged.
inline constexpr ElementKind ElementKind::Canvas{18};

// The kinds whose box holds an editable line.
[[nodiscard]] constexpr bool is_text_field(ElementKind kind) noexcept {
    return kind == ElementKind::TextInput || kind == ElementKind::TextArea;
}

// The count of engine-named kinds; ids from here up are interned custom names.
inline constexpr ElementKind::Id kBuiltinElementKinds = 18;

} // namespace tessera::ui
