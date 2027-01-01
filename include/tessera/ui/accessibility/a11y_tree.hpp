// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/detail/cache_line.hpp"
#include "tessera/detail/copy_ptr.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string_view>
#include <vector>

namespace tessera::ui::a11y {

// Accessibility semantics snapshot (docs/specs/accessibility-v1.md section 1). The builder turns
// the scene graph plus node metadata (role/aria/id/automationId), computed style, focus, and scroll
// state into one flat, pre-order snapshot that a platform bridge can consume without touching the
// scene. This slice never calls a platform API and never invokes an action.
//
// Determinism: the same scene, style, focus, and options produce the same snapshot byte-for-byte.
// Bounds are world bounds in window logical pixels. Ordering is the pre-order traversal of the
// emitted nodes (parent first, then children in child order). The snapshot is bounded: at most
// kMaxNodes entries and kMaxChildren children per entry, with truncation reported in BuildStats.
inline constexpr std::size_t kMaxNodes = 256;
inline constexpr std::size_t kMaxChildren = 64;
// Cap for one stored name/value/description in bytes (UTF-8, truncated at a code-point boundary,
// NUL-terminated inside the array).
inline constexpr std::size_t kMaxTextBytes = 128;

using A11yIndex = std::uint16_t;
inline constexpr A11yIndex kInvalidIndex = std::numeric_limits<A11yIndex>::max();

enum class Role : std::uint8_t {
    Generic,
    Presentation, // decorative: the node itself is not emitted, its children are still visited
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
    Meter, // ARIA `meter`: a scalar gauge in a known range (docs/specs/accessibility-v1.md section
           // 2)
    List,
    ListItem,
    ListBox, // `listbox`: the popup of a Selector/DropdownMenu (ARIA `listbox`)
    Option,  // `option`: one row of a listbox (ARIA `option`)
    Tab,
    TabList, // `tablist`: the container of a tab set (ARIA `tablist`)
    TabPanel,
    Dialog,
    AlertDialog, // a dialog that demands a choice (ARIA `alertdialog`); see Dialog
    Menu,
    MenuItem,
    ScrollView,
    Tooltip,
    Alert,
    Paragraph,    // a block of text (`p`); the user-agent sheet gives it a margin
    Group,        // `group`/`radiogroup`: a labelled grouping container
    Status,       // a polite live region such as the LiveCapsule; announced by its name
    Table,        // `table`: a grid of rows and cells (docs/design/table-layout.md section 6)
    Row,          // `tr`
    Cell,         // `td`
    ColumnHeader, // `th`
    RowHeader,    // `th scope="row"` (ARIA `rowheader`)
    RowGroup,     // `thead`, `tbody`, `tfoot` (ARIA `rowgroup`)
    TreeGrid,     // ARIA `treegrid`: a table whose rows form a hierarchy (`aria-level`)
    MenuBar,      // `menubar`: a row of menu titles (the library MenuBar)
    Grid,         // ARIA `grid`: a table whose cells are navigated (the DataGrid)
    // Not a role: the count of real values, so the role trait table can be sized and checked at
    // compile time (src/ui/accessibility/a11y_role_traits.hpp).
    kCount,
};

// Whether a node of this role is a table: it has rows, cells and the table counts.
[[nodiscard]] constexpr bool is_table_role(Role role) {
    return role == Role::Table || role == Role::TreeGrid || role == Role::Grid;
}

// Stable lowercase names (used by tests, diagnostics, and bridge mapping tables).
[[nodiscard]] std::string_view to_string(Role role);
// Maps an ARIA role name (or a schema `impliedRole` spelling such as "scroll view" or "textbox")
// case-insensitively. Unknown names return Role::Generic.
[[nodiscard]] Role role_from_string(std::string_view name);

// The live-region politeness a node carries (WAI-ARIA 1.2 section 6.6), resolved by the builder: an
// explicit `aria-live` wins, else the role's implicit one (`alert` assertive, `status` polite),
// else `Off`. The channels of the announcement queue map one to one.
enum class Live : std::uint8_t {
    Off,
    Polite,
    Assertive,
};

enum class State : std::uint32_t {
    None = 0,
    Focusable = 1U << 0,
    Focused = 1U << 1,
    Disabled = 1U << 2,
    Selected = 1U << 3,
    Checked = 1U << 4,
    Expanded = 1U << 5,
    Current = 1U << 6, // aria-current set to anything but "false"; no platform bridge maps it yet
    Invalid = 1U << 7, // aria-invalid="true": the value is in an error state (an input's state,
                       // never the message's — a themed message is styled by its part, not this)
    HasPopup =
        1U
        << 8, // aria-haspopup set to anything but "false" (ADR-100); no platform bridge maps it yet
    // `aria-expanded` is `true` or `false`: with `Expanded` clear the node is collapsed, which a
    // client must not read as a leaf.
    Expandable = 1U << 9,
};

constexpr State operator|(State lhs, State rhs) {
    return static_cast<State>(static_cast<std::uint32_t>(lhs) | static_cast<std::uint32_t>(rhs));
}
constexpr State operator&(State lhs, State rhs) {
    return static_cast<State>(static_cast<std::uint32_t>(lhs) & static_cast<std::uint32_t>(rhs));
}
constexpr bool has_state(State value, State flag) {
    return (value & flag) != State::None;
}

enum class Action : std::uint32_t {
    None = 0,
    Focus = 1U << 0,
    Press = 1U << 1,
    SetValue = 1U << 2,
    Scroll = 1U << 3,
};

constexpr Action operator|(Action lhs, Action rhs) {
    return static_cast<Action>(static_cast<std::uint32_t>(lhs) | static_cast<std::uint32_t>(rhs));
}
constexpr Action operator&(Action lhs, Action rhs) {
    return static_cast<Action>(static_cast<std::uint32_t>(lhs) & static_cast<std::uint32_t>(rhs));
}
constexpr bool has_action(Action value, Action flag) {
    return (value & flag) != Action::None;
}

// One semantics node. Text fields are inline bounded copies so a snapshot owns no scene strings and
// stays valid after scene mutations; `A11yNode` is trivially copyable apart from nothing (arrays
// only), so a snapshot can be copied or shipped to a bridge thread.
// Where one node sits in a collection, the way ARIA's `aria-setsize`/`aria-posinset` and Android's
// `CollectionItemInfo` describe it (docs/specs/accessibility-v1.md section 5).
//
// **Why it is on the node and not a second table.** A screen reader asks a node "how many items are
// in your list, and which one are you" while it walks that node; a side table keyed by id would be
// a second thing to keep consistent with the snapshot, and the snapshot is already the answer to
// everything else. `set_size == 0` means "not a collection item", so a node outside a collection
// carries the default and costs nothing.
struct CollectionPosition {
    // The collection's item count (`aria-setsize`, Android `rowCount`/`columnCount`).
    std::size_t set_size = 0;
    // This item's 1-based position (`aria-posinset`), matching `virtualization::kPosInSetBase`.
    std::size_t pos_in_set = 1;
};

// A header's sort state, `aria-sort`. `None` covers both "not stated" and the explicit "none":
// neither has anything to announce.
enum class Sort : std::uint8_t {
    None,
    Ascending,
    Descending,
    Other,
};

// The `aria-sort` token of `sort`; empty for `None`.
[[nodiscard]] constexpr std::string_view sort_token(Sort sort) {
    switch (sort) {
    case Sort::Ascending:
        return "ascending";
    case Sort::Descending:
        return "descending";
    case Sort::Other:
        return "other";
    case Sort::None:
        break;
    }
    return {};
}

// Where a table, or one cell of it, sits in the grid (docs/design/table-layout.md section 2).
// The builder fills it with the layout engine's placement rule: a cell takes the first free column
// of its row, and a rowspan reserves the slot in the rows below it up to the end of its row group.
// A `Table` node carries the counts; a `Cell`/`ColumnHeader`/`RowHeader` node inside one carries
// its 0-based position and spans. `is_cell` is false for everything else, so a node outside a table
// costs nothing and a cell that no table placed (an orphan `td`) is reported as not a cell.
struct TablePosition {
    std::uint16_t row_count = 0;    // Table: placed rows
    std::uint16_t column_count = 0; // Table: widest row, in columns
    std::uint16_t row = 0;          // cell: 0-based row of its top edge
    std::uint16_t column = 0;       // cell: 0-based column of its left edge
    std::uint16_t row_span = 1;     // cell: rows covered (rowspan 0 and overflow are clamped)
    std::uint16_t column_span = 1;  // cell: columns covered
    bool is_cell = false;
};

struct A11yNode {
    NodeId id = 0;
    std::uint64_t automation_id = 0;
    Role role = Role::Generic;
    State states = State::None;
    Action actions = Action::None;
    // The node is a live region when this is not `Off`; `collect_live_announcements` turns a change
    // of its name or value into an announcement.
    Live live = Live::Off;
    std::uint16_t child_count = 0;
    bool children_truncated = false;
    // World bounds in logical pixels (the scene's world_bounds AABB).
    rendering::rhi::Rect bounds{};

    // Everything bounded and bulky (text, child links, collection/table position) lives in one
    // block allocated on first write, so the node itself is a single cache line and a node that
    // carries none of it (a bare generic box) allocates nothing. Reads of an absent block give the
    // default value. Copying a node copies the block.
    [[nodiscard]] const CollectionPosition& collection() const {
        return payload_ ? payload_.get()->collection : empty().collection;
    }
    [[nodiscard]] CollectionPosition& collection_mut() {
        return payload_.ensure().collection;
    }
    // The depth in a hierarchy, `aria-level` (a treegrid row, a heading); 0 when not stated.
    [[nodiscard]] std::uint16_t level() const {
        return payload_ ? payload_.get()->level : empty().level;
    }
    [[nodiscard]] std::uint16_t& level_mut() {
        return payload_.ensure().level;
    }
    // The column's sort state, `aria-sort` (a column or row header).
    [[nodiscard]] Sort sort() const {
        return payload_ ? payload_.get()->sort : empty().sort;
    }
    [[nodiscard]] Sort& sort_mut() {
        return payload_.ensure().sort;
    }
    // The table counts or the cell position; see `TablePosition`.
    [[nodiscard]] const TablePosition& table() const {
        return payload_ ? payload_.get()->table : empty().table;
    }
    [[nodiscard]] TablePosition& table_mut() {
        return payload_.ensure().table;
    }
    [[nodiscard]] const std::array<char, kMaxTextBytes>& name() const {
        return payload_ ? payload_.get()->name : empty().name;
    }
    [[nodiscard]] std::array<char, kMaxTextBytes>& name_mut() {
        return payload_.ensure().name;
    }
    [[nodiscard]] const std::array<char, kMaxTextBytes>& value() const {
        return payload_ ? payload_.get()->value : empty().value;
    }
    [[nodiscard]] std::array<char, kMaxTextBytes>& value_mut() {
        return payload_.ensure().value;
    }
    [[nodiscard]] const std::array<char, kMaxTextBytes>& description() const {
        return payload_ ? payload_.get()->description : empty().description;
    }
    [[nodiscard]] std::array<char, kMaxTextBytes>& description_mut() {
        return payload_.ensure().description;
    }
    [[nodiscard]] const std::array<A11yIndex, kMaxChildren>& children() const {
        return payload_ ? payload_.get()->children : empty().children;
    }
    [[nodiscard]] std::array<A11yIndex, kMaxChildren>& children_mut() {
        return payload_.ensure().children;
    }

private:
    struct Payload {
        CollectionPosition collection{};
        TablePosition table{};
        std::uint16_t level = 0;
        Sort sort = Sort::None;
        std::array<char, kMaxTextBytes> name{};
        std::array<char, kMaxTextBytes> value{};
        std::array<char, kMaxTextBytes> description{};
        std::array<A11yIndex, kMaxChildren> children{};
    };
    static const Payload& empty() {
        static const Payload kEmpty;
        return kEmpty;
    }

    tessera::detail::CopyPtr<Payload> payload_;
};
static_assert(sizeof(A11yNode) <= 64);

// Stable views over the inline bounded text.
[[nodiscard]] std::string_view name_of(const A11yNode& node);
[[nodiscard]] std::string_view value_of(const A11yNode& node);
[[nodiscard]] std::string_view description_of(const A11yNode& node);

// One node's share of the current static-text selection (issue #1326 tail T3b), in the same
// plain-data form the scene-side selection bridge describes: the node id, the construction serial
// the range was captured against, and a half-open UTF-8 byte range in the node's text.
struct A11ySelectionSegment {
    NodeId node = 0;
    std::uint32_t serial = 0;
    std::uint32_t begin = 0;
    std::uint32_t end = 0;
};

// The static-text selection carried alongside one snapshot. It travels WITH the tree rather than
// in a second publish so a client can never read a selection against a different tree, and the
// node offsets are bytes in the painted text, the same unit every scene-side range speaks. The
// AT-SPI bridge converts them to code points at its boundary (`atspi_text_offsets.hpp`).
//
// The bound is the snapshot's own node cap: one segment per selected text node, and a tree can
// emit at most kMaxNodes nodes. `caret_node == 0` means no caret; a collapsed caret is a caret
// with no (or an empty) segment.
inline constexpr std::size_t kMaxSelectionSegments = kMaxNodes;

struct A11ySelection {
    std::array<A11ySelectionSegment, kMaxSelectionSegments> segments{};
    std::size_t count = 0;
    NodeId caret_node = 0;
    std::uint32_t caret = 0;

    [[nodiscard]] bool empty() const noexcept {
        return count == 0 && caret_node == 0;
    }
    void clear() noexcept {
        count = 0;
        caret_node = 0;
        caret = 0;
    }
    // The segment for `node`, or nullptr when the selection does not cover it.
    [[nodiscard]] const A11ySelectionSegment* segment_for(NodeId node) const noexcept {
        for (std::size_t index = 0; index < count; ++index) {
            if (segments[index].node == node) {
                return &segments[index];
            }
        }
        return nullptr;
    }
};

// A reusable snapshot buffer. `clear` keeps the capacity, so a steady-state rebuild allocates
// nothing after the first pass: call `reserve()` (or build once) before the frame loop.
struct A11ySnapshot {
    std::vector<A11yNode> nodes;
    // The static-text selection current when the tree was built (issue #1326 tail T3b). The
    // builder clears it; the caller's snapshot source fills it from the selection bridge, so a
    // snapshot is the one consistent answer to "the tree and what is selected in it".
    A11ySelection selection;

    void clear() {
        nodes.clear();
        selection.clear();
    }
    [[nodiscard]] std::size_t size() const {
        return nodes.size();
    }
};

// Resolves the computed style of a scene node. Same shape as paint::StyleProvider but declared
// here so the accessibility layer does not depend on the paint/render libraries; a paint pass
// provider can be adapted with a one-line forwarding wrapper. `compute` must not mutate the scene.
class StyleProvider {
public:
    virtual ~StyleProvider() = default;
    [[nodiscard]] virtual style::ComputedStyle compute(const Node& node) = 0;
};

// Answers "where does this node sit in its collection", for the builder (docs/specs/
// accessibility-v1.md section 5).
//
// It is a callback rather than a container so the caller can keep the collection's own source of
// truth - `virtualization::CollectionSemantics` answers from its key index, which is the same
// object the range is driven by. Returning `std::nullopt` means "not a collection item", so a
// builder configured with a source that recognises nothing produces exactly the snapshot it did
// before this existed.
using CollectionPositionSource = std::function<std::optional<CollectionPosition>(NodeId)>;

// One hosted element's accessibility refinement, as the bridge hands it to the builder (issue
// #1432 slice 4, docs/specs/custom-elements-v1.md section 10). This is the ONLY shape that crosses
// from the element world into the a11y layer: four borrowed string views, no element types, no
// link. Precedence in the builder (see `fill_node`): an explicit author role wins over `role`,
// which wins over the schema-implied role; the author name/description win over `name`/
// `description`; `value` fills only where the node derives no value of its own.
struct NodeSemantics {
    std::string_view role;
    std::string_view name;
    std::string_view value;
    std::string_view description;
};

// Answers "what does the hosted element at this node announce", for the builder. Same callback
// shape as `CollectionPositionSource`, and the same contract: returning `std::nullopt` means "no
// element here", so an absent source produces exactly the snapshot it did before. The views are
// BORROWED DURING THE BUILD: the source may point them at storage that only stays valid for the
// duration of the `build_a11y_tree` call (the bridge's per-entry scratch), and the builder copies
// them into its fixed `kMaxTextBytes` arrays via `store_text` before that call returns - a caller
// must not retain the views past it, and must not let the source's storage die or change while
// the builder holds them inside the call. A truncating view is truncated and counted exactly like
// author text.
using NodeSemanticsSource = std::function<std::optional<NodeSemantics>(NodeId)>;

struct BuildOptions {
    // The FocusManager's current focus (`0` = none). Only this node can carry State::Focused, and
    // it is the caller's source of truth: the builder never derives focus from pseudo-state bits.
    NodeId focused_id = 0;
    // Hard cap for this snapshot; clamped to kMaxNodes.
    std::size_t max_nodes = kMaxNodes;
    // Where a node sits in a collection. Empty means no node is a collection item, which is what a
    // caller without a virtualized list wants.
    CollectionPositionSource collection_position;
    // What a hosted custom element announces at a node (section 10, slice 4). Empty means every
    // node derives plainly, which is what a tree with no custom elements wants. See
    // `NodeSemantics` for the precedence and the borrow-during-build contract.
    NodeSemanticsSource semantics;
};

// Counters for one build. "skipped_*" count skipped subtrees/nodes exactly as documented in
// docs/specs/accessibility-v1.md section 12.
struct BuildStats {
    std::size_t visited = 0;              // scene nodes examined
    std::size_t emitted = 0;              // snapshot entries produced
    std::size_t skipped_invisible = 0;    // Node::visible() == false (subtree)
    std::size_t skipped_aria_hidden = 0;  // aria-hidden="true" (subtree)
    std::size_t skipped_inert = 0;        // before a visible aria-modal="true" node (subtree)
    std::size_t skipped_style_hidden = 0; // display:none or visibility:hidden|collapse (subtree)
    std::size_t skipped_clipped = 0;      // outside every ancestor scrollport (subtree or node)
    std::size_t skipped_zero_size = 0;    // zero-area node; children still visited
    std::size_t skipped_decorative = 0;   // presentation/none role; children still visited
    std::size_t dropped_nodes = 0;        // nodes not emitted because the cap was reached
    std::size_t truncated_children = 0;   // nodes whose child list hit kMaxChildren
    std::size_t truncated_text = 0;       // name/value/description strings truncated
    bool truncated = false;               // the node cap was reached (traversal stopped)
};

// Builds the semantics snapshot of `root` into `out` (cleared first, capacity reused).
// The scene is only read. Every emitted node records its children's indices into `out.nodes`.
[[nodiscard]] BuildStats build_a11y_tree(Node& root, StyleProvider& styles, A11ySnapshot& out,
                                         const BuildOptions& options = {});

// First pre-order entry matching `automation_id`/`node id`; kInvalidIndex when absent.
[[nodiscard]] A11yIndex find_by_automation_id(const A11ySnapshot& snapshot,
                                              std::uint64_t automation_id);
[[nodiscard]] A11yIndex find_by_node_id(const A11ySnapshot& snapshot, NodeId id);

TESSERA_CACHE_LINE_GROUP(A11yNode);

} // namespace tessera::ui::a11y
