// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string_view>

// Typed ARIA vocabulary (ADR-086 section 4, slice 86d). An `aria-*` attribute name is one of the
// known keys in `AriaKey`; the keys the accessibility passes decide on are parsed once, when the
// attribute is set, into the bit and enum state of `AriaState` so a pass reads a bit instead of
// scanning the pair table and trimming a string. `role` is parsed the same way into `AriaRole`
// (the canonical ARIA spelling table and its aliases), while the authored text stays beside it
// for attribute selectors and `role()`. The keys and roles are a closed built-in vocabulary, so
// they are enums and need no symbol table entry; only unrecognized attribute names stay text.
namespace tessera::ui {

// Every `aria-*` attribute name the scene, schema or accessibility layer knows. `Unknown` is any
// other name (a caller's custom `aria-*`, or a name cut by the metadata cap): it keeps the
// string path and no parsed state.
enum class AriaKey : std::uint8_t {
    Unknown = 0,
    Label,
    LabelledBy,
    DescribedBy,
    Description,
    Controls,
    Level,
    Start,
    Reversed,
    Value,
    ColSpan,
    RowSpan,
    Href,
    Current,
    For,
    Hidden,
    Disabled,
    Selected,
    Expanded,
    HasPopup,
    Busy,
    Invalid,
    ReadOnly,
    Required,
    Pressed,
    Modal,
    Live,
    Orientation,
    Checked,
    ValueNow,
    ValueMin,
    ValueMax,
    ValueText,
    Sort,
    MultiSelectable,
    RowCount,
    ColCount,
    RowIndex,
    ColIndex,
    SetSize,
    PosInSet,
    Placeholder,
    kCount,
};

// The full attribute spelling (`aria-label`) for a known key; empty for `Unknown`.
[[nodiscard]] std::string_view aria_key_name(AriaKey key) noexcept;
// The key of `name` (the full `aria-*` spelling, exact match), or `Unknown`.
[[nodiscard]] AriaKey aria_key_from_name(std::string_view name) noexcept;

// Explicit `aria-live` (WAI-ARIA 1.2 section 6.6): `Implicit` when absent or unrecognized, so the
// role's own politeness applies; `Off` is an explicit region that never announces and must stay
// distinct from absence.
enum class AriaLive : std::uint8_t {
    Implicit,
    Off,
    Polite,
    Assertive,
};

// The ARIA role vocabulary, in the same order as `a11y::Role` (`a11y_tree.hpp`): the accessibility
// layer maps values one to one and a static assertion plus the role round-trip test pin the order.
enum class AriaRole : std::uint8_t {
    Generic,
    Presentation,
    Button,
    Link,
    Text,
    Heading,
    Image,
    TextField,
    Checkbox,
    Radio,
    Switch,
    Slider,
    Progress,
    Meter,
    List,
    ListItem,
    ListBox,
    Option,
    Tab,
    TabList,
    TabPanel,
    Dialog,
    AlertDialog,
    Menu,
    MenuItem,
    ScrollView,
    Tooltip,
    Alert,
    Paragraph,
    Group,
    Status,
    Table,
    Row,
    Cell,
    ColumnHeader,
    RowHeader,
    RowGroup,
    TreeGrid,
    MenuBar,
    Grid,
    kCount,
};

// Parses an authored role like `a11y::role_from_string`: trimmed, ASCII case-insensitive, the
// canonical spellings and their aliases; an unknown or empty role is `Generic`.
[[nodiscard]] AriaRole aria_role_from_name(std::string_view name) noexcept;
// The canonical lowercase ARIA spelling of `role` (`generic` for an out-of-range value).
[[nodiscard]] std::string_view aria_role_name(AriaRole role) noexcept;

// The parsed boolean and enumerated aria state kept inline in `NodeMetadata`, four bytes (a
// sixteen-bit flag word and the live enum) in the slot's spare half. Each flag mirrors the rule
// the accessibility layer used to evaluate from text on every build (docs/specs/accessibility-
// v1.md section 2): `aria-hidden`/`aria-modal`/`aria-disabled`/`aria-selected`/`aria-expanded` are
// true; `aria-checked` is true or `mixed`; `aria-current`/`aria-haspopup` are present and not
// `false`; `aria-invalid` is `true`, `grammar` or `spelling`. Values are trimmed and matched
// ASCII case-insensitively, except `aria-live` which keeps its exact keyword spellings.
class AriaState {
public:
    [[nodiscard]] bool hidden() const noexcept {
        return test(kHidden);
    }
    [[nodiscard]] bool modal() const noexcept {
        return test(kModal);
    }
    [[nodiscard]] bool disabled() const noexcept {
        return test(kDisabled);
    }
    [[nodiscard]] bool selected() const noexcept {
        return test(kSelected);
    }
    [[nodiscard]] bool checked() const noexcept {
        return test(kChecked);
    }
    [[nodiscard]] bool expanded() const noexcept {
        return test(kExpanded);
    }
    // `aria-expanded` is `true` or `false`: the node opens and closes something. A leaf omits it
    // (or writes anything else, such as the empty string).
    [[nodiscard]] bool expandable() const noexcept {
        return test(kExpandable);
    }
    [[nodiscard]] bool current() const noexcept {
        return test(kCurrent);
    }
    [[nodiscard]] bool has_popup() const noexcept {
        return test(kHasPopup);
    }
    [[nodiscard]] bool invalid() const noexcept {
        return test(kInvalid);
    }
    [[nodiscard]] AriaLive live() const noexcept {
        return static_cast<AriaLive>(live_);
    }

    // Re-derives this key's state from the value just stored for it.
    void update(AriaKey key, std::string_view value) noexcept;
    // Returns this key's state to its absent default (the pair was removed).
    void clear(AriaKey key) noexcept;
    void reset() noexcept {
        bits_ = 0;
        live_ = static_cast<std::uint8_t>(AriaLive::Implicit);
    }

private:
    enum Bit : std::uint16_t {
        kHidden = 1u << 0,
        kModal = 1u << 1,
        kDisabled = 1u << 2,
        kSelected = 1u << 3,
        kChecked = 1u << 4,
        kExpanded = 1u << 5,
        kCurrent = 1u << 6,
        kHasPopup = 1u << 7,
        kInvalid = 1u << 8,
        kExpandable = 1u << 9,
    };
    [[nodiscard]] bool test(Bit bit) const noexcept {
        return (bits_ & bit) != 0;
    }
    void assign(Bit bit, bool on) noexcept {
        bits_ = static_cast<std::uint16_t>(on ? (bits_ | bit) : (bits_ & ~bit));
    }

    std::uint16_t bits_ = 0;
    std::uint8_t live_ = static_cast<std::uint8_t>(AriaLive::Implicit);
};

static_assert(sizeof(AriaState) == 4, "AriaState is four bytes on NodeMetadata");

} // namespace tessera::ui
