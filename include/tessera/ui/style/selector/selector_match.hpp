// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/detail/cache_line.hpp"
#include "tessera/foundation/value/class_list.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"
#include "tessera/ui/style/selector/selector.hpp"

#include <cstddef>
#include <functional>
#include <initializer_list>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace tessera::ui::style {

// A captured attribute of a node: the name is a symbol (role, aria or a hand-built view's name),
// the value stays text (ADR-086 slice 86e).
struct AttributeView {
    Symbol name = Symbol::None;
    std::string_view value;

    AttributeView() = default;
    AttributeView(Symbol attribute, std::string_view text) noexcept
        : name(attribute),
          value(text) {}
    // Hand-built views (tests, tools, the interpreter) name the attribute as text; it is interned
    // once here, at the boundary, so matching still compares symbols.
    AttributeView(std::string_view attribute, std::string_view text)
        : name(symbols().intern(attribute)),
          value(text) {}
};

// The names a selector can match by (tag, alias tag, id, classes) are symbols (ADR-086), interned
// when the view is captured, so a match compares integers. `part` stays text: it is a list read
// by `::part()` and is not on the hot path.
struct StyleNode;

// The parts of a captured node that most nodes do not have: attributes (a role or an aria pair) and
// a child list (a leaf has none). They sit behind one pointer so the part of `StyleNode` that every
// match reads fits one cache line; a leaf with no attribute never allocates it.
struct StyleLinks {
    std::vector<AttributeView> attributes;
    std::vector<StyleNode*> children;
};

struct StyleNode {
    Symbol tag = Symbol::None;
    // The HTML tag an alias was written as (`h1`); a type selector matches it as well as `tag`.
    Symbol alias_tag = Symbol::None;
    Symbol id = Symbol::None;
    // Whitespace-separated `part` attribute names: the styling API an element exposes to its host
    // (stylesheet-v1 section 6.3), interned as one value in the class-list table. `None` for an
    // element that is no part; `part_text()` reads the names.
    ClassList part_list = ClassList::None;
    // A view of the node's interned class list (`ClassListTable`): the table never moves or frees
    // an entry, so the span stays valid for the process and the view carries no storage of its own.
    std::span<const Symbol> classes;
    StyleNode* parent = nullptr;
    // The nearest ancestor component instance: the `::part()` boundary. A part outside a component
    // subtree is not a part, so `::part()` never matches a node whose `host` is null. The view is
    // precomputed when the tree is captured, so matching stays allocation-free.
    StyleNode* host = nullptr;
    PseudoState state = PseudoState::None;
    // True when this node is itself a component instance host (its `tag` is the component name).
    bool component_host = false;
    bool has_text = false;
    // True for the root of an attached stylesheet (ADR-141 section 2): `:scope` matches it. The
    // scene capture sets it; a hand-built view leaves it false, and `:scope` then falls back to the
    // tree root, as it does outside any `@scope`.
    bool scope_root = false;
    // Isolation boundary state (ADR-141 section 3): this node is the root of a boundary attachment,
    // it is inside a boundary (the root itself or a descendant), and it is marked as app-provided
    // content slotted into its nearest boundary for `::slotted()`. Captured by the style tree
    // from its attachments; hand-built views default false.
    bool boundary_root = false;
    bool inside_boundary = false;
    bool slotted = false;
    std::unique_ptr<StyleLinks> links_;

    [[nodiscard]] std::string_view part_text() const {
        return part_list == ClassList::None ? std::string_view{} : class_lists().text(part_list);
    }
    void set_part(std::string_view names) {
        part_list = class_lists().intern(names);
    }
    // Attributes and children read as empty until something is added, without allocating.
    [[nodiscard]] const std::vector<AttributeView>& attributes() const {
        static const std::vector<AttributeView> kNone;
        return links_ ? links_->attributes : kNone;
    }
    [[nodiscard]] std::vector<AttributeView>& attributes() {
        return links().attributes;
    }
    [[nodiscard]] const std::vector<StyleNode*>& children() const {
        static const std::vector<StyleNode*> kNone;
        return links_ ? links_->children : kNone;
    }
    [[nodiscard]] std::vector<StyleNode*>& children() {
        return links().children;
    }
    // Drops the node's attributes and children without freeing the block, so a restyle that
    // refills them reuses its capacity.
    void clear_links() {
        if (links_) {
            links_->attributes.clear();
            links_->children.clear();
        }
    }

    // Interning setters for code that builds a view by hand (tests, tools). The scene capture
    // interns the same way.
    void set_tag(std::string_view name) {
        tag = symbols().intern(name);
    }
    void set_alias_tag(std::string_view name) {
        alias_tag = symbols().intern(name);
    }
    void set_id(std::string_view name) {
        id = symbols().intern(name);
    }
    void add_class(std::string_view name) {
        std::string text;
        for (const Symbol existing : classes) {
            text += symbols().name(existing);
            text.push_back(' ');
        }
        text += name;
        set_class_text(text);
    }
    void set_classes(std::initializer_list<std::string_view> names) {
        std::string text;
        for (const std::string_view name : names) {
            text += name;
            text.push_back(' ');
        }
        set_class_text(text);
    }
    void set_class_text(std::string_view text) {
        classes = class_lists().symbols_of(class_lists().intern(text));
    }

private:
    StyleLinks& links() {
        if (!links_) {
            links_ = std::make_unique<StyleLinks>();
        }
        return *links_;
    }
};

struct SelectorMatch {
    std::size_t value = 0;
    Specificity specificity;
};

bool matches(const CompoundSelector& selector, const StyleNode& node);
bool matches(const ComplexSelector& selector, const StyleNode& node);
bool matches(const SelectorList& selectors, const StyleNode& node);
// Host-scoped matching for a boundary's attached sheet (`host` is the boundary root view):
// `:host` and `::slotted()` match against that host. `host == nullptr` means no host context, so
// neither pseudo matches. The three-argument forms above default `host` to the node's nearest
// boundary root (or null), which is what direct matcher tests expect.
bool matches(const CompoundSelector& selector, const StyleNode& node, const StyleNode* host);
bool matches(const ComplexSelector& selector, const StyleNode& node, const StyleNode* host);
bool matches(const SelectorList& selectors, const StyleNode& node, const StyleNode* host);

// Whether the pseudo-element `::<element>` of `node` is the subject of `selector`: the subject
// compound must name that pseudo-element, and everything else in it (and the rest of the selector)
// matches as for an ordinary selector. `element` is the bare name (`selection`).
[[nodiscard]] bool matches_pseudo_element(const ComplexSelector& selector, std::string_view element,
                                          const StyleNode& node);

// `:has(<relative selector list>)` (issue #622): whether the node's descendants or its following
// siblings (and their descendants) match the argument. Split into selector_has.cpp because it is
// the one selector form that looks *down*, so its walk and its cost bound live together.
[[nodiscard]] bool matches_has(const PseudoClass& pseudo, const StyleNode& node);
[[nodiscard]] bool matches_has(const PseudoClass& pseudo, const StyleNode& node,
                               const StyleNode* host);

// Keys the `::part()` bucket, the one index that still hashes text: a part list holds several
// names, so it is not a symbol. A `string_view` hashes with the same function as the `std::string`
// keys, so the node's own view probes it without a copy.
struct SelectorKeyHash {
    using is_transparent = void;
    [[nodiscard]] std::size_t operator()(std::string_view key) const noexcept {
        return std::hash<std::string_view>{}(key);
    }
};
using SelectorBucketMap =
    std::unordered_map<std::string, std::vector<std::size_t>, SelectorKeyHash, std::equal_to<>>;
// The id, class and tag buckets are keyed by symbol: a probe is an integer hash, not a string hash.
using SymbolBucketMap = std::unordered_map<Symbol, std::vector<std::size_t>>;

class SelectorIndex {
public:
    struct Entry {
        ComplexSelector selector;
        std::size_t value = 0;
        Specificity specificity;
    };

    void add(const ComplexSelector& selector, std::size_t value);
    void add(const SelectorList& selectors, std::size_t value);
    void clear();

    // Matches one node. The result is written into `out`, which the caller owns and reuses, so a
    // style pass over a whole tree allocates nothing per node (security review finding P3). The
    // scratch buffers below are reused the same way; the index is immutable while matching, so a
    // single-threaded caller can share one `SelectorIndex` across a pass.
    // A non-empty `pseudo_element` matches the selectors whose subject is that pseudo-element of
    // `node` instead of the ones that style `node` itself.
    void match(const StyleNode& node, std::vector<SelectorMatch>& out,
               std::string_view pseudo_element = {}) const;
    // Host-scoped match: every selector is matched with `host` as the boundary root for
    // `:host` / `::slotted()`. `host == nullptr` is no host context.
    void match(const StyleNode& node, std::vector<SelectorMatch>& out,
               std::string_view pseudo_element, const StyleNode* host) const;

    // Convenience overload for a one-off match; allocates the result vector.
    [[nodiscard]] std::vector<SelectorMatch> match(const StyleNode& node) const;

    [[nodiscard]] std::size_t size() const {
        return entries_.size();
    }
    // The indexed selectors in insertion order; `value` is the caller's rule handle. A combination
    // re-adds these entries against the shifted rule indices of its own sheet.
    [[nodiscard]] const std::vector<Entry>& entries() const {
        return entries_;
    }

private:
    void add_entry(Entry entry);

    std::vector<Entry> entries_;
    SymbolBucketMap id_index_;
    SymbolBucketMap class_index_;
    SymbolBucketMap tag_index_;
    // Selectors whose subject compound carries `::part()`: bucketed by the first part name, because
    // the compound's tag/class/id belong to the host and can never be read off the part element.
    SelectorBucketMap part_index_;
    std::vector<std::size_t> universal_index_;

    // Reused across `match` calls so a per-node match does not allocate. `seen_` is stamped with
    // `stamp_` rather than cleared, so its cost is proportional to the candidates examined instead
    // of to the number of indexed selectors.
    mutable std::vector<std::size_t> candidates_;
    mutable std::vector<std::size_t> seen_;
    mutable std::size_t stamp_ = 0;
};

TESSERA_CACHE_LINE_GROUP(StyleLinks);
TESSERA_CACHE_LINE_GROUP(StyleNode);

} // namespace tessera::ui::style
