// SPDX-License-Identifier: MIT

#include "tessera/ui/style/cascade.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <iterator>
#include <utility>

namespace tessera::ui::style {
namespace {

// The engine-provided direction signal (see compute_style); documented in stylesheet-v1.
constexpr std::string_view kDirectionSign = "--tessera-dir-sign";

int origin_rank(Origin origin, bool important) {
    if (important) {
        switch (origin) {
        case Origin::UserAgent:
            return 5;
        case Origin::User:
            return 4;
        case Origin::Theme:
            return 3;
        case Origin::Inline:
            return 2;
        case Origin::Author:
            return 1;
        }
    } else {
        switch (origin) {
        case Origin::Inline:
            return 5;
        case Origin::Author:
            return 4;
        case Origin::Theme:
            return 3;
        case Origin::User:
            return 2;
        case Origin::UserAgent:
            return 1;
        }
    }
    return 0;
}

bool is_keyword(std::string_view value, std::string_view keyword) {
    if (value.size() != keyword.size()) {
        return false;
    }
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(value[i])) !=
            std::tolower(static_cast<unsigned char>(keyword[i]))) {
            return false;
        }
    }
    return true;
}

bool is_unset_keyword(std::string_view value) {
    return is_keyword(value, "unset") || is_keyword(value, "revert") ||
           is_keyword(value, "revert-layer");
}

void apply_keyword(ComputedStyle& style, std::string_view property, std::string_view value,
                   const ComputedStyle* parent) {
    if (is_keyword(value, "inherit")) {
        if (parent != nullptr) {
            if (const std::string* inherited = parent->find(property); inherited != nullptr) {
                style.set(std::string(property), *inherited);
                return;
            }
        }
        style.erase(property);
        return;
    }
    if (is_keyword(value, "initial")) {
        style.erase(property);
        return;
    }
    if (is_unset_keyword(value)) {
        if (is_inherited_property(property) && parent != nullptr) {
            if (const std::string* inherited = parent->find(property); inherited != nullptr) {
                style.set(std::string(property), *inherited);
                return;
            }
        }
        style.erase(property);
        return;
    }
    style.set(std::string(property), std::string(value));
}

} // namespace

CascadeKey cascade_key(const CascadeDeclaration& declaration) {
    return CascadeKey{declaration.origin, declaration.important, declaration.specificity,
                      declaration.source_order, declaration.layer};
}

bool cascades_over(const CascadeKey& candidate, const CascadeKey& current) {
    if (candidate.important != current.important) {
        return candidate.important;
    }
    const int candidate_rank = origin_rank(candidate.origin, candidate.important);
    const int current_rank = origin_rank(current.origin, current.important);
    if (candidate_rank != current_rank) {
        return candidate_rank > current_rank;
    }

    if (candidate.layer != current.layer) {
        if (candidate.important) {
            if (candidate.layer == kUnlayeredLayer) {
                return false;
            }
            if (current.layer == kUnlayeredLayer) {
                return true;
            }
            return candidate.layer < current.layer;
        }
        if (candidate.layer == kUnlayeredLayer) {
            return true;
        }
        if (current.layer == kUnlayeredLayer) {
            return false;
        }
        return candidate.layer > current.layer;
    }

    if (candidate.specificity != current.specificity) {
        return candidate.specificity > current.specificity;
    }
    return candidate.source_order > current.source_order;
}

bool cascades_over(const CascadeDeclaration& candidate, const CascadeDeclaration& current) {
    return cascades_over(cascade_key(candidate), cascade_key(current));
}

std::string normalize_property(std::string_view property) {
    if (property.size() >= 2 && property[0] == '-' && property[1] == '-') {
        return std::string(property);
    }
    std::string result(property);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

void CascadeTable::add(CascadeDeclaration declaration) {
    const std::string property = normalize_property(declaration.property);
    declaration.property = property;
    const auto found = winners_.find(property);
    if (found == winners_.end() || cascades_over(declaration, found->second)) {
        winners_[property] = std::move(declaration);
    }
}

void CascadeTable::add_declarations(const std::vector<Declaration>& declarations, Origin origin,
                                    Specificity specificity, std::uint64_t& source_order,
                                    std::uint32_t layer) {
    for (const Declaration& declaration : declarations) {
        add(CascadeDeclaration{declaration.property, declaration.value, declaration.important,
                               origin, specificity, source_order, layer});
        ++source_order;
    }
}

void CascadeTable::clear() {
    winners_.clear();
}

const CascadeDeclaration* CascadeTable::winner(std::string_view property) const {
    const std::string normalized = normalize_property(property);
    const auto found = winners_.find(normalized);
    return found == winners_.end() ? nullptr : &found->second;
}

std::vector<CascadeDeclaration> CascadeTable::winners() const {
    std::vector<CascadeDeclaration> result;
    result.reserve(winners_.size());
    for (const auto& [property, declaration] : winners_) {
        (void)property;
        result.push_back(declaration);
    }
    return result;
}

namespace {
// Defined with `ComputedStyle::lower_bound` below; the custom-property paths above it use it too.
ComputedStyle::Entries::const_iterator lower_bound_in(const ComputedStyle::Entries& values,
                                                      std::string_view normalized);
} // namespace

void ComputedStyle::set(std::string property, std::string value) {
    set_normalized(normalize_property(property), std::move(value));
}

const ComputedStyle::Entries& ComputedStyle::empty_entries() {
    static const Entries kEmpty;
    return kEmpty;
}

struct ComputedStyle::Derived {
    std::atomic<std::uint64_t> digest{0};
    struct Slot {
        std::atomic<void*> value{nullptr};
        void (*release)(void*) = nullptr; // written once by the thread that stored `value`
    };
    Slot slots[static_cast<std::size_t>(DerivedSlot::Count)];

    ~Derived() {
        for (Slot& slot : slots) {
            if (void* value = slot.value.load(std::memory_order_relaxed)) {
                slot.release(value);
            }
        }
    }
};

ComputedStyle::Storage::~Storage() {
    delete derived.load(std::memory_order_relaxed);
}

std::uint64_t ComputedStyle::cached_digest() const noexcept {
    if (properties_ == nullptr) {
        return 0;
    }
    const Derived* table = properties_->derived.load(std::memory_order_acquire);
    return table != nullptr ? table->digest.load(std::memory_order_relaxed) : 0;
}

void ComputedStyle::cache_digest(std::uint64_t digest) const {
    if (properties_ == nullptr) {
        return;
    }
    Derived* table = properties_->derived.load(std::memory_order_acquire);
    if (table == nullptr) {
        auto* fresh = new Derived;
        if (properties_->derived.compare_exchange_strong(table, fresh, std::memory_order_acq_rel)) {
            table = fresh;
        } else {
            delete fresh;
        }
    }
    table->digest.store(digest == 0 ? 1 : digest, std::memory_order_relaxed);
}

const void* ComputedStyle::derived_get(DerivedSlot slot) const noexcept {
    const Derived* table = properties_->derived.load(std::memory_order_acquire);
    return table != nullptr
               ? table->slots[static_cast<std::size_t>(slot)].value.load(std::memory_order_acquire)
               : nullptr;
}

const void* ComputedStyle::derived_publish(DerivedSlot slot, void* value,
                                           void (*release)(void*)) const {
    Derived* table = properties_->derived.load(std::memory_order_acquire);
    if (table == nullptr) {
        auto* fresh = new Derived;
        if (properties_->derived.compare_exchange_strong(table, fresh, std::memory_order_acq_rel)) {
            table = fresh;
        } else {
            delete fresh; // lost the race: `table` now holds the winner
        }
    }
    Derived::Slot& target = table->slots[static_cast<std::size_t>(slot)];
    void* expected = nullptr;
    if (target.value.compare_exchange_strong(expected, value, std::memory_order_acq_rel)) {
        target.release = release;
        return value;
    }
    release(value);
    return expected;
}

ComputedStyle::Entries& ComputedStyle::mutable_entries() {
    if (properties_ == nullptr) {
        properties_ = std::make_shared<Storage>();
    } else if (properties_.use_count() > 1) {
        properties_ = clone_storage(*properties_, 0);
    } else {
        delete properties_->derived.exchange(nullptr, std::memory_order_acq_rel); // digest too
    }
    return properties_->entries;
}

std::shared_ptr<ComputedStyle::Storage> ComputedStyle::clone_storage(const Storage& from,
                                                                     std::size_t extra) {
    // The clone is a delta over the same defaults: they are immutable and shared, so the copy keeps
    // the pointer rather than dropping it. The custom block is shared too, not copied: it is
    // immutable while shared, and `mutable_custom` clones it only when a custom property changes.
    auto fresh = std::make_shared<Storage>();
    fresh->entries.reserve(from.entries.size() + extra);
    fresh->entries.assign(from.entries.begin(), from.entries.end());
    fresh->custom = from.custom;
    fresh->defaults = from.defaults;
    return fresh;
}

ComputedStyle::Entries& ComputedStyle::mutable_custom() {
    (void)mutable_entries(); // unique storage, digest dropped
    std::shared_ptr<CustomBlock>& block = properties_->custom;
    if (block == nullptr) {
        block = std::make_shared<CustomBlock>();
    } else if (block.use_count() > 1) {
        block = std::make_shared<CustomBlock>(block->entries);
    } else {
        block->hash.store(0, std::memory_order_relaxed);
        block->resolved.store(false, std::memory_order_relaxed);
    }
    return block->entries;
}

void ComputedStyle::adopt_custom_properties(const ComputedStyle& from) {
    const std::shared_ptr<CustomBlock>* held =
        from.properties_ != nullptr ? &from.properties_->custom : nullptr;
    if (held == nullptr || *held == nullptr) {
        return;
    }
    (void)mutable_entries();
    properties_->custom = *held;
}

bool ComputedStyle::custom_properties_resolved() const noexcept {
    const CustomBlock* block = custom_block();
    return block == nullptr || block->resolved.load(std::memory_order_relaxed);
}

void ComputedStyle::mark_custom_properties_resolved() const noexcept {
    if (const CustomBlock* block = custom_block()) {
        block->resolved.store(true, std::memory_order_relaxed);
    }
}

bool ComputedStyle::custom_entries_equal(const ComputedStyle& other) const {
    return custom_block() == other.custom_block() || custom_entries() == other.custom_entries();
}

void ComputedStyle::reserve_for_set(std::size_t count) {
    if (count == 0) {
        return;
    }
    if (properties_ != nullptr && properties_.use_count() > 1) {
        properties_ = clone_storage(*properties_, count);
        return;
    }
    Entries& own = mutable_entries();
    own.reserve(own.size() + count);
}

void ComputedStyle::attach_defaults(std::shared_ptr<const StyleDefaults> defaults) {
    if (properties_ == nullptr) {
        if (defaults == nullptr) {
            return;
        }
        properties_ = std::make_shared<Storage>();
    } else if (properties_.use_count() > 1) {
        properties_ = clone_storage(*properties_, 0);
    }
    properties_->defaults = std::move(defaults);
    // The effective style changed even though the delta did not, so a digest folded from the old
    // defaults is stale.
    delete properties_->derived.exchange(nullptr, std::memory_order_acq_rel);
}

void ComputedStyle::erase(std::string_view property) {
    const std::string normalized = normalize_property(property);
    if (is_custom_name(normalized)) {
        const Entries& block = custom_entries();
        const auto at = lower_bound_in(block, normalized);
        if (at != block.end() && at->first == normalized) {
            const auto index = at - block.cbegin();
            Entries& mutable_values = mutable_custom();
            mutable_values.erase(mutable_values.begin() + index);
        }
        return;
    }
    const auto found = lower_bound(normalized);
    if (found != entries().end() && found->first == normalized) {
        const auto index = found - entries().cbegin();
        Entries& mutable_values = mutable_entries();
        mutable_values.erase(mutable_values.begin() + index);
    }
}

namespace {

using Entries = ComputedStyle::Entries;

Entries::const_iterator lower_bound_in(const Entries& values, std::string_view normalized) {
    // Names mostly differ in their first byte, so decide on it before calling into a full compare.
    const auto less = [](std::string_view left, std::string_view right) {
        if (!left.empty() && !right.empty() && left.front() != right.front()) {
            return static_cast<unsigned char>(left.front()) <
                   static_cast<unsigned char>(right.front());
        }
        return left < right;
    };
    auto first = values.begin();
    auto count = values.end() - first;
    while (count > 0) {
        const auto half = count / 2;
        const auto middle = first + half;
        if (less(middle->first, normalized)) {
            first = middle + 1;
            count -= half + 1;
        } else {
            count = half;
        }
    }
    return first;
}

} // namespace

ComputedStyle::Entries::const_iterator
ComputedStyle::lower_bound(std::string_view normalized) const {
    return lower_bound_in(entries(), normalized);
}

const std::string* ComputedStyle::find(std::string_view property) const {
    // Property names are almost always already lower case; only materialise a copy when not.
    const bool lower = std::none_of(property.begin(), property.end(),
                                    [](unsigned char c) { return c >= 'A' && c <= 'Z'; });
    if (lower) {
        return find_normalized(property);
    }
    return find_normalized(normalize_property(property));
}

bool ComputedStyle::contains(std::string_view property) const {
    // The delta only: `initial`/`unset` leave a property to its default, and a caller asking
    // whether this style *holds* the entry must not see the default as one.
    return contains_normalized(normalize_property(property));
}

const std::string* ComputedStyle::find_normalized(std::string_view normalized) const {
    if (is_custom_name(normalized)) {
        const Entries& block = custom_entries();
        const auto at = lower_bound_in(block, normalized);
        return at != block.end() && at->first == normalized ? &at->second : nullptr;
    }
    const auto found = lower_bound(normalized);
    if (found != entries().end() && found->first == normalized) {
        return &found->second;
    }
    // Not held: the registry default it was computed against, if any.
    return properties_ != nullptr && properties_->defaults != nullptr
               ? properties_->defaults->find(normalized)
               : nullptr;
}

bool ComputedStyle::contains_normalized(std::string_view normalized) const {
    if (is_custom_name(normalized)) {
        const Entries& block = custom_entries();
        const auto at = lower_bound_in(block, normalized);
        return at != block.end() && at->first == normalized;
    }
    const auto found = lower_bound(normalized);
    return found != entries().end() && found->first == normalized;
}

void ComputedStyle::set_normalized(std::string_view normalized, std::string value) {
    if (is_custom_name(normalized)) {
        // No registry default exists for a custom property, so nothing is redundant; but writing
        // the value it already has must not clone a block that is shared with the whole subtree.
        const Entries& block = custom_entries();
        const auto at = lower_bound_in(block, normalized);
        const bool held = at != block.end() && at->first == normalized;
        if (held && at->second == value) {
            return;
        }
        const auto index = at - block.cbegin();
        Entries& mutable_values = mutable_custom();
        if (held) {
            mutable_values[static_cast<std::size_t>(index)].second = std::move(value);
        } else {
            mutable_values.emplace(mutable_values.begin() + index, std::string(normalized),
                                   std::move(value));
        }
        return;
    }
    // The delta never stores a value equal to its default: the effective style is the same either
    // way, and this is what keeps a node's style a handful of entries instead of ~100 (slice F).
    const std::string* fallback = properties_ != nullptr && properties_->defaults != nullptr
                                      ? properties_->defaults->find(normalized)
                                      : nullptr;
    const bool redundant = fallback != nullptr && *fallback == value;
    // Computed styles are mostly built in name order (inherited properties, then the initial
    // values), so appending is the common case.
    const Entries& current = entries();
    if (current.empty() || std::string_view(current.back().first) < normalized) {
        if (!redundant) {
            mutable_entries().emplace_back(std::string(normalized), std::move(value));
        }
        return;
    }
    const auto found = lower_bound(normalized);
    const auto index = found - current.cbegin();
    const bool exists = found != current.end() && found->first == normalized;
    if (redundant) {
        if (exists) {
            Entries& mutable_values = mutable_entries();
            mutable_values.erase(mutable_values.begin() + index);
        }
        return;
    }
    Entries& mutable_values = mutable_entries();
    if (exists) {
        mutable_values[static_cast<std::size_t>(index)].second = std::move(value);
        return;
    }
    mutable_values.emplace(mutable_values.begin() + index, std::string(normalized),
                           std::move(value));
}

void ComputedStyle::merge_missing(const Entries& defaults) {
    // Entries may be shared with another style: move strings out only when this style owns them.
    const bool owned = properties_ != nullptr && properties_.use_count() == 1;
    const Entries& mine_entries = entries();
    Entries merged;
    merged.reserve(mine_entries.size() + defaults.size());
    auto mine = mine_entries.begin();
    const auto take = [&](const Entries::value_type& entry) {
        if (owned) {
            merged.push_back(std::move(const_cast<Entries::value_type&>(entry)));
        } else {
            merged.push_back(entry);
        }
    };
    std::vector<const Entries::value_type*> custom_defaults;
    for (const auto& entry : defaults) {
        if (is_custom_name(entry.first)) {
            custom_defaults.push_back(&entry);
            continue;
        }
        while (mine != mine_entries.end() && mine->first < entry.first) {
            take(*mine++);
        }
        if (mine != mine_entries.end() && mine->first == entry.first) {
            take(*mine++);
        } else {
            merged.push_back(entry);
        }
    }
    for (; mine != mine_entries.end(); ++mine) {
        take(*mine);
    }
    std::shared_ptr<const StyleDefaults> defaults_table =
        properties_ != nullptr ? properties_->defaults : nullptr;
    std::shared_ptr<CustomBlock> custom = properties_ != nullptr ? properties_->custom : nullptr;
    properties_ = std::make_shared<Storage>(std::move(merged));
    properties_->defaults = std::move(defaults_table);
    properties_->custom = std::move(custom);
    for (const Entries::value_type* entry : custom_defaults) {
        if (!contains_normalized(entry->first)) {
            set_normalized(entry->first, entry->second);
        }
    }
}

ComputedStyle compute_style(const ComputedStyle* parent, const CascadeTable& cascade,
                            std::vector<StyleDiagnostic>* diagnostics,
                            const StyleEnvironment* environment) {
    ComputedStyle style;
    if (parent != nullptr) {
        // The parent's delta is enough: an inherited property the parent left at its default is
        // not in its delta, and the child, computed against the same defaults, starts at that same
        // default - copying it into the child's delta only grew every node's style by the dozen
        // inherited names. Walking the merged effective view instead (about 100 entries, a string
        // compare per entry to merge and again to classify) was a quarter of a cold style pass. A
        // parent with no defaults attached holds everything itself, so its delta is its whole
        // style.
        for (const auto& [property, value] : parent->delta()) {
            if (is_inherited_property(property)) {
                style.set_normalized(property, value);
            }
        }
        // Custom properties always inherit, and a theme declares a hundred of them on the root:
        // share the parent's block instead of copying every entry into every node.
        style.adopt_custom_properties(*parent);
    }

    for (const CascadeDeclaration& declaration : cascade.winners()) {
        apply_keyword(style, declaration.property, declaration.value, parent);
    }
    // The engine's direction signal: `--tessera-dir-sign` is -1 where the computed `direction` is
    // rtl and absent otherwise, so a stylesheet can mirror by `var(--tessera-dir-sign,1)` without a
    // direction selector. It is a custom property, hence inherited, and recomputed per node so an
    // ltr island inside an rtl root drops it again. Set only for rtl to cost ltr styles nothing.
    {
        const std::string* direction = style.find("direction");
        const bool rtl = direction != nullptr && *direction == "rtl";
        const std::string* sign = style.find(kDirectionSign);
        if (rtl) {
            if (sign == nullptr || *sign != "-1") {
                style.set(std::string(kDirectionSign), "-1");
            }
        } else if (sign != nullptr) {
            style.erase(kDirectionSign);
        }
    }
    // var() is resolved at computed-value time (stylesheet-v1 section 9), after inheritance and
    // the cascade so custom properties from both are visible to every dependent declaration.
    resolve_variables(style, parent, diagnostics, environment);
    resolve_font_size(style, parent);
    return style;
}

} // namespace tessera::ui::style
