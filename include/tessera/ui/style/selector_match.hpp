// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/inline_list.hpp"
#include "tessera/ui/style/pseudo_state.hpp"
#include "tessera/ui/style/selector.hpp"

#include <cstddef>
#include <functional>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace tessera::ui::style {

struct AttributeView {
    std::string_view name;
    std::string_view value;
};

struct StyleNode {
    std::string_view tag;
    // The HTML tag an alias was written as (`h1`); a type selector matches it as well as `tag`.
    std::string_view alias_tag;
    std::string_view id;
    // Whitespace-separated `part` attribute names: the styling API an element exposes to its host
    // (stylesheet-v1 section 6.3). Empty for an element that is no part.
    std::string_view part;
    InlineList<std::string_view, 3> classes;
    std::vector<AttributeView> attributes;
    std::vector<StyleNode*> children;
    StyleNode* parent = nullptr;
    // The nearest ancestor component instance: the `::part()` boundary. A part outside a component
    // subtree is not a part, so `::part()` never matches a node whose `host` is null. The view is
    // precomputed when the tree is captured, so matching stays allocation-free.
    StyleNode* host = nullptr;
    PseudoState state = PseudoState::None;
    // True when this node is itself a component instance host (its `tag` is the component name).
    bool component_host = false;
    bool has_text = false;
};

struct SelectorMatch {
    std::size_t value = 0;
    Specificity specificity;
};

bool matches(const CompoundSelector& selector, const StyleNode& node);
bool matches(const ComplexSelector& selector, const StyleNode& node);
bool matches(const SelectorList& selectors, const StyleNode& node);

// Whether the pseudo-element `::<element>` of `node` is the subject of `selector`: the subject
// compound must name that pseudo-element, and everything else in it (and the rest of the selector)
// matches as for an ordinary selector. `element` is the bare name (`selection`).
[[nodiscard]] bool matches_pseudo_element(const ComplexSelector& selector, std::string_view element,
                                          const StyleNode& node);

// `:has(<relative selector list>)` (issue #622): whether the node's descendants or its following
// siblings (and their descendants) match the argument. Split into selector_has.cpp because it is
// the one selector form that looks *down*, so its walk and its cost bound live together.
[[nodiscard]] bool matches_has(const PseudoClass& pseudo, const StyleNode& node);

// Hashing a string_view with the same function as the std::string keys lets the index be probed
// with the node's own views: a lookup per class, tag and id of every node used to copy each name
// into a temporary std::string first.
struct SelectorKeyHash {
    using is_transparent = void;
    [[nodiscard]] std::size_t operator()(std::string_view key) const noexcept {
        return std::hash<std::string_view>{}(key);
    }
};
using SelectorBucketMap =
    std::unordered_map<std::string, std::vector<std::size_t>, SelectorKeyHash, std::equal_to<>>;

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
    SelectorBucketMap id_index_;
    SelectorBucketMap class_index_;
    SelectorBucketMap tag_index_;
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

} // namespace tessera::ui::style
