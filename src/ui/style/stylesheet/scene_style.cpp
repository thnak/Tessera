// SPDX-License-Identifier: MIT

#include "attribute_declarations.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/computed/layout_digest.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::style {

namespace {

// The query containers among the ancestors resolved so far, nearest last.
class AncestorContainers final : public ContainerSizeSource {
public:
    AncestorContainers(SceneStyleTree::ContainerSizeFn size, void* context)
        : size_(size),
          context_(context) {}

    void push(const Node& node, const ComputedStyle& computed) {
        const auto type = computed.keyword_or_raw(PropertyId::ContainerType);
        if (type == nullptr || (*type != "size" && *type != "inline-size")) {
            return;
        }
        const auto name = computed.keyword_or_raw(PropertyId::ContainerName);
        containers_.push_back(
            Container{&node, *type == "size",
                      name != nullptr && *name != "none" ? std::string(*name) : std::string{}});
    }

    bool find(const StyleNode&, std::string_view name, ContainerSize& out) const override {
        if (size_ == nullptr) {
            return false;
        }
        for (std::size_t i = containers_.size(); i-- > 0;) {
            const Container& container = containers_[i];
            if (!name.empty() && !has_name(container.names, name)) {
                continue;
            }
            if (!size_(context_, *container.node, out)) {
                return false;
            }
            out.height_queryable = container.block_axis;
            return true;
        }
        return false;
    }

private:
    struct Container {
        const Node* node = nullptr;
        bool block_axis = false;
        std::string names; // whitespace-separated `container-name` list
    };

    static bool has_name(const std::string& names, std::string_view wanted) {
        std::size_t pos = 0;
        while (pos < names.size()) {
            const std::size_t end = names.find(' ', pos);
            const std::size_t stop = end == std::string::npos ? names.size() : end;
            if (std::string_view(names).substr(pos, stop - pos) == wanted) {
                return true;
            }
            pos = stop + 1;
        }
        return false;
    }

    SceneStyleTree::ContainerSizeFn size_;
    void* context_;
    std::vector<Container> containers_;
};

// The memoised container chain of one node, presented as a `ContainerSizeSource` so a `@container`
// rule resolves without walking the ancestors again (issue #693). The chain is nearest last, the
// same order `AncestorContainers` builds, so both paths answer identically.
class ChainContainers final : public ContainerSizeSource {
public:
    ChainContainers(const std::vector<SceneStyleTree::ContainerRef>& chain,
                    SceneStyleTree::ContainerSizeFn size, void* context)
        : chain_(chain),
          size_(size),
          context_(context) {}

    bool find(const StyleNode&, std::string_view name, ContainerSize& out) const override {
        if (size_ == nullptr) {
            return false;
        }
        for (std::size_t i = chain_.size(); i-- > 0;) {
            const SceneStyleTree::ContainerRef& container = chain_[i];
            if (!name.empty() && !has_name(container.names, name)) {
                continue;
            }
            if (!size_(context_, *container.node, out)) {
                return false;
            }
            out.height_queryable = container.block_axis;
            return true;
        }
        return false;
    }

private:
    static bool has_name(const std::string& names, std::string_view wanted) {
        std::size_t pos = 0;
        while (pos < names.size()) {
            const std::size_t end = names.find(' ', pos);
            const std::size_t stop = end == std::string::npos ? names.size() : end;
            if (std::string_view(names).substr(pos, stop - pos) == wanted) {
                return true;
            }
            pos = stop + 1;
        }
        return false;
    }

    const std::vector<SceneStyleTree::ContainerRef>& chain_;
    SceneStyleTree::ContainerSizeFn size_;
    void* context_;
};

} // namespace

namespace {

// The node's inline custom properties, for the cascade step: a stylesheet rule on the same node
// reads them with `var()`, and `var()` is resolved inside the cascade, before the inline pass below
// runs (ADR-113). Empty (no allocation) for the node without any, which is almost every node.
std::vector<Declaration> inline_custom_properties(const Node& node) {
    std::vector<Declaration> customs;
    for (const Node::InlineStyleDeclaration& declaration : node.inline_style()) {
        if (declaration.name().starts_with("--")) {
            customs.push_back(Declaration{std::string(declaration.name()),
                                          std::string(declaration.value()), false});
        }
    }
    return customs;
}

// Inline declarations win over the cascade (Origin::Inline). They are already bounded and borrowed
// on the node; the registry expands shorthands into longhands. They may define or override custom
// properties on this node, so substitution runs again with the parent's computed style as the
// inheritance fallback. Call it before a node's style becomes its children's parent.
void apply_inline_declarations(const CompiledStyleSheet& sheet, const Node& node,
                               ComputedStyle& result, const ComputedStyle* parent) {
    if (node.inline_style().empty()) {
        return;
    }
    // Expand first so the delta is sized once: a row's style is shared with its parent, so the
    // first write clones it, and a clone grown by `emplace_back` doubles its capacity for a few
    // entries.
    std::vector<PropertyExpansionResult> expansions;
    expansions.reserve(node.inline_style().size());
    std::size_t longhands = 0;
    apply_attribute_declarations(node, result, parent);
    for (const Node::InlineStyleDeclaration& declaration : node.inline_style()) {
        if (is_attribute_declaration(declaration.name())) {
            continue;
        }
        const bool typed = declaration.property() != PropertyId::Count &&
                           declaration.typed().tag != ValueTag::None &&
                           declaration.property() == property_id(declaration.name());
        std::string text =
            typed ? inline_value_text(declaration.typed()) : std::string(declaration.value());
        Declaration parsed{std::string(declaration.name()), std::move(text), false};
        if (typed) {
            parsed.typed = declaration.typed();
        }
        expansions.push_back(sheet.registry().expand(parsed));
        longhands += expansions.back().declarations.size();
    }
    result.reserve_for_set(longhands);
    bool typed = false;
    for (const PropertyExpansionResult& expanded : expansions) {
        for (const Declaration& longhand : expanded.declarations) {
            const PropertyId id = property_id(longhand.property);
            if (longhand.typed.tag != ValueTag::None && id == longhand.typed.id) {
                result.set_typed(id, longhand.typed);
                typed = true;
            } else {
                result.set(longhand.property, longhand.value);
            }
        }
    }
    if (typed) {
        result.attach_typed_tables(sheet.typed_tables_ptr());
    }
    const std::shared_ptr<const TypedTables> sheet_tables = sheet.typed_tables_ptr();
    resolve_variables(result, parent, nullptr, sheet.environment(), &sheet.property_registrations(),
                      &sheet.typed_theme_tokens(), &sheet_tables);
    resolve_font_size(result, parent);
}

} // namespace

void SceneStyleTree::begin_memo(bool keep_entries) {
    memo_active_ = true;
    invalidate_counters();
    if (!keep_entries) {
        // Every slot is dropped at once: the flag array is the whole "has a memoised style" state,
        // so clearing it is one fill instead of a walk over the styles. The styles themselves are
        // released too, so a dropped generation does not keep its shared entries alive; that is a
        // per-generation cost, not a per-frame one (a new generation rebuilds the tree anyway).
        // The chains are dropped with the styles they belong to; a chain is only meaningful for the
        // style generation that produced it.
        memo_.reset();
        viewport_font_.clear();
    }
}

void SceneStyleTree::end_memo() {
    // The entries are the tree's computed styles for this generation; keep them for the paint pass.
}

void SceneStyleTree::set_container_source(ContainerSizeFn size, void* context) {
    // A host calls this every frame (the settle loop installs or clears the source as the sheet
    // gains or loses `@container` rules), so an unchanged source must not drop the memo: doing so
    // would make every frame a cold style generation and defeat the layout-unchanged gate.
    if (size == container_size_ && context == container_context_) {
        return;
    }
    container_size_ = size;
    container_context_ = context;
    // The chain a memoised style was computed under is only valid for the source that produced it,
    // so a new source starts a new generation.
    memo_.reset();
    viewport_font_.clear();
    invalidate_counters();
}

bool SceneStyleTree::finish_font_size(ComputedStyle& computed, const ComputedStyle* parent,
                                      const ContainerSizeSource* containers,
                                      const StyleNode& view) const {
    const std::optional<ComputedValue> typed = computed.find_typed(PropertyId::FontSize);
    if (!typed || (typed->tag == ValueTag::Length && typed->unit == Unit::Px)) {
        return false; // almost every node
    }
    LengthContext context;
    context.viewport_width = viewport_width_;
    context.viewport_height = viewport_height_;
    context.has_viewport = has_viewport_;
    ContainerSize size;
    if (containers != nullptr && containers->find(view, {}, size)) {
        context.has_container = true;
        context.has_container_height = size.height_queryable;
        context.container_width = static_cast<float>(size.width);
        context.container_height = static_cast<float>(size.height);
    }
    // Without a viewport there is no settle loop behind this tree either, so leave the value.
    return resolve_font_size(computed, parent, has_viewport_ ? &context : nullptr).viewport;
}

void SceneStyleTree::mark_viewport_dependents(Node& node) const {
    if (viewport_font_.empty()) {
        return;
    }
    const std::size_t slot = slots_.of(node);
    if (slot < viewport_font_.size() && viewport_font_[slot]) {
        node.mark_dirty(Dirty::Style); // the subtree inherits it
        return;
    }
    for (const auto& child : node.live_children()) {
        mark_viewport_dependents(*child);
    }
}

void SceneStyleTree::append_container(std::vector<ContainerRef>& chain, const Node& node,
                                      const ComputedStyle& computed) {
    const auto type = computed.keyword_or_raw(PropertyId::ContainerType);
    if (type == nullptr || (*type != "size" && *type != "inline-size")) {
        return;
    }
    const auto name = computed.keyword_or_raw(PropertyId::ContainerName);
    chain.push_back(
        ContainerRef{&node, *type == "size",
                     name != nullptr && *name != "none" ? std::string(*name) : std::string{}});
}

const ComputedStyle& SceneStyleTree::resolve(const CompiledStyleSheet& sheet, const Node& node) {
    const std::size_t slot = slots_.of(node);
    if (slot == kNoSlot) {
        // Outside the captured tree: the registry's initial style, computed once per generation.
        return memo_.outside(sheet);
    }
    return resolve_slot(sheet, slot);
}

const ComputedStyle& SceneStyleTree::resolve_slot(const CompiledStyleSheet& sheet,
                                                  std::size_t slot) {
    const Node& node = *slots_.node(slot);
    slots_.set_cursor(slot + 1); // the next node of a pre-order walk
    if (memo_.has(slot)) {
        return memo_.at(slot);
    }
    // The scene stays the source of truth for interaction state, so the view is refreshed from the
    // node before it is matched (what `mutable_view` does; the index lookup is already done here).
    entries_[slot].view.state = node.pseudo_state();
    // The chain stops at the first ancestor outside the captured tree, as the un-memoised walk
    // does.
    const std::size_t parent_slot = slots_.parent(slot);
    const bool has_parent = parent_slot != kNoSlot;
    const ComputedStyle* parent = has_parent ? &resolve_slot(sheet, parent_slot) : nullptr;
    // A `@container` rule resolves against the nearest ancestor container, never the node itself,
    // so the chain handed to the cascade is the parent's (issue #693). The chain is only built for
    // a sheet that actually has container queries, so a sheet without them pays nothing.
    const bool use_containers = container_size_ != nullptr &&
                                (sheet.has_container_queries() || sheet.has_container_units());
    const std::vector<ContainerRef>* parent_chain = nullptr;
    if (use_containers) {
        memo_.ensure_chains();
        if (has_parent) {
            parent_chain = &memo_.chain(parent_slot);
        }
    }
    const std::vector<ContainerRef> empty;
    ChainContainers containers(parent_chain != nullptr ? *parent_chain : empty, container_size_,
                               container_context_);
    const std::vector<Declaration> customs = inline_custom_properties(node);
    const std::vector<AttachedSheet> attached = attached_for(node);
    ComputedStyle computed =
        attached.empty()
            ? sheet.compute(entries_[slot].view, parent, use_containers ? &containers : nullptr,
                            &customs)
            : sheet.compute_attached(entries_[slot].view, parent,
                                     use_containers ? &containers : nullptr, &customs, attached);
    ++resolved_;
    apply_inline_declarations(sheet, node, computed, parent);
    const bool from_viewport = finish_font_size(
        computed, parent, use_containers ? &containers : nullptr, entries_[slot].view);
    if (from_viewport || slot < viewport_font_.size()) {
        if (slot >= viewport_font_.size()) {
            viewport_font_.resize(slots_.size(), false);
        }
        viewport_font_[slot] = from_viewport;
    }
    // The slot already exists (the array was sized at the end of `build`), so this assignment never
    // reallocates and the reference below stays valid for the generation.
    const ComputedStyle& stored = memo_.store(slot, std::move(computed));
    slots_.set_cursor(slot + 1); // resolving the parent above moved it
    if (use_containers) {
        // This node's chain is its parent's plus this node when this node is a query container, so
        // a child's `@container` lookup is a scan of a short vector instead of an ancestor walk.
        std::vector<ContainerRef>& chain = memo_.chain(slot);
        chain.clear();
        if (parent_chain != nullptr) {
            chain = *parent_chain;
        }
        append_container(chain, node, stored);
    }
    return stored;
}

bool SceneStyleTree::restyled_layout_changed(const CompiledStyleSheet& sheet) {
    // One answer per restyle round: the record is consumed here, so a frame that declines cannot
    // leave its entries behind for the next frame to re-detect (which would make every frame after
    // a real layout change decline too, and the gate would never accept again).
    for (const RestyleLog::Entry& entry : restyle_log_.take_entries()) {
        // No "before" digest: the node had no memoised style, so nothing proves the restyle kept
        // its layout inputs. Treat it as changed rather than guess.
        if (entry.digest == 0) {
            return true;
        }
        // Resolving recomputes exactly the nodes `restyle_subtree` dropped, from their parent's
        // memoised style, so this is the same work the layout input would have done - but only for
        // the restyled subtree, not the whole tree.
        const ComputedStyle& after = resolve(sheet, *entry.node);
        if (layout_digest(after) != entry.digest) {
            return true;
        }
    }
    return false;
}

ComputedStyle SceneStyleTree::compute(const CompiledStyleSheet& sheet, const Node& node,
                                      ContainerSizeFn container_size, void* container_context) {
    if (memo_active_ && container_size == nullptr) {
        return resolve(sheet, node);
    }
    // A caller that names no source gets the tree's own: a paint outside a restyle pass (a view
    // transition snapshot) must size `cqw` as the frame did, not drop the declaration.
    if (container_size == nullptr) {
        container_size = container_size_;
        container_context = container_context_;
    }
    std::vector<const StyleNode*> chain;
    std::vector<const Node*> nodes;
    for (const Node* current = &node; current != nullptr; current = current->parent()) {
        StyleNode* view = mutable_view(*current);
        if (view == nullptr) {
            break;
        }
        chain.push_back(view);
        nodes.push_back(current);
    }
    if (chain.empty()) {
        return sheet.registry().initial_style();
    }
    std::reverse(chain.begin(), chain.end());
    std::reverse(nodes.begin(), nodes.end());

    AncestorContainers containers(container_size, container_context);
    const bool use_containers =
        container_size != nullptr && (sheet.has_container_queries() || sheet.has_container_units());
    // Keep every computed style of the chain, inline declarations included: a child inherits its
    // parent's *computed* value (issue #719), and the parent value is also what resolves a `var()`
    // in an inline declaration that ends up invalid at computed-value time.
    std::vector<ComputedStyle> styles;
    styles.reserve(chain.size());
    for (std::size_t i = 0; i < chain.size(); ++i) {
        const ComputedStyle* parent = i == 0 ? nullptr : &styles.back();
        const std::vector<Declaration> customs = inline_custom_properties(*nodes[i]);
        const std::vector<AttachedSheet> attached = attached_for(*nodes[i]);
        styles.push_back(
            attached.empty()
                ? sheet.compute(*chain[i], parent, use_containers ? &containers : nullptr, &customs)
                : sheet.compute_attached(*chain[i], parent, use_containers ? &containers : nullptr,
                                         &customs, attached));
        apply_inline_declarations(sheet, *nodes[i], styles.back(), parent);
        (void)finish_font_size(styles.back(), parent, use_containers ? &containers : nullptr,
                               *chain[i]);
        if (use_containers && i + 1 < chain.size()) {
            containers.push(*nodes[i], styles.back());
        }
    }
    return std::move(styles.back());
}

ComputedStyle SceneStyleTree::compute_starting(const CompiledStyleSheet& sheet, const Node& node,
                                               ContainerSizeFn container_size,
                                               void* container_context) {
    std::vector<const StyleNode*> chain;
    std::vector<const Node*> nodes;
    for (const Node* current = &node; current != nullptr; current = current->parent()) {
        StyleNode* view = mutable_view(*current);
        if (view == nullptr) {
            break;
        }
        chain.push_back(view);
        nodes.push_back(current);
    }
    if (chain.empty()) {
        return sheet.registry().initial_style();
    }
    std::reverse(chain.begin(), chain.end());
    std::reverse(nodes.begin(), nodes.end());

    AncestorContainers containers(container_size, container_context);
    const bool use_containers =
        container_size != nullptr && (sheet.has_container_queries() || sheet.has_container_units());
    std::vector<ComputedStyle> styles;
    styles.reserve(chain.size());
    for (std::size_t i = 0; i < chain.size(); ++i) {
        const ComputedStyle* parent = i == 0 ? nullptr : &styles.back();
        const std::vector<Declaration> customs = inline_custom_properties(*nodes[i]);
        const std::vector<AttachedSheet> attached = attached_for(*nodes[i]);
        const bool starting = i + 1 == chain.size();
        ComputedStyle computed;
        if (starting) {
            computed =
                attached.empty()
                    ? sheet.compute_starting(*chain[i], parent,
                                             use_containers ? &containers : nullptr, &customs)
                    : sheet.compute_attached_starting(*chain[i], parent,
                                                      use_containers ? &containers : nullptr,
                                                      &customs, attached);
        } else {
            computed = attached.empty()
                           ? sheet.compute(*chain[i], parent,
                                           use_containers ? &containers : nullptr, &customs)
                           : sheet.compute_attached(*chain[i], parent,
                                                    use_containers ? &containers : nullptr,
                                                    &customs, attached);
        }
        apply_inline_declarations(sheet, *nodes[i], computed, parent);
        (void)finish_font_size(computed, parent, use_containers ? &containers : nullptr, *chain[i]);
        if (use_containers && !starting) {
            containers.push(*nodes[i], computed);
        }
        styles.push_back(std::move(computed));
    }
    return std::move(styles.back());
}

} // namespace tessera::ui::style
