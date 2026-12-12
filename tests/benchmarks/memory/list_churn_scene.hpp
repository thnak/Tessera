// SPDX-License-Identifier: MIT
//
// The keyed-list harness of list_churn_probe.cpp, split out so each file stays under the size
// limit: the list itself (the `apply_list_<n>` instantiation over `ui::ListKeyIndex`,
// `ui::ListKeySet` and `ui::ParkedRows`) lives here; the probe owns the counting allocator,
// the measured-sync wrapper and the shape runners. See the probe header for the modelled code.

#pragma once

#include "tessera/ui/scene/component_lifecycle.hpp"
#include "tessera/ui/scene/list_reconcile.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace list_churn {

using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;

// One list row: the node the generated build_item returns, plus what the item table keeps of it.
struct Row {
    Node* root = nullptr; // owned by the list parent while live, by the parked entry while parked
    Node* label = nullptr;
    std::uint64_t hash = 0;
    bool set = false;
    std::size_t id_slot = 0;
};

// A parked row (the generated `Parked_<n>` record): node subtree + item record + content hash.
struct ParkedRow {
    std::unique_ptr<Node> node;
    Row item;
    std::uint64_t hash = 0;
    bool set = false;
};

struct Item {
    std::string key;
    std::string text;
};

std::uint64_t content_hash(const std::string& text) {
    return tessera::ui::effect_hash(tessera::ui::kEffectHashSeed, text);
}

// The keyed list, in the generated component's shape: live table + order hash + parked rows.
class KeyedList {
public:
    explicit KeyedList(std::size_t capacity_hint)
        : items_(capacity_hint),
          hashes_(capacity_hint),
          set_(capacity_hint),
          keys_(capacity_hint) {}

    [[nodiscard]] std::size_t count() const {
        return count_;
    }
    [[nodiscard]] std::size_t parked_count() const {
        return parked_.size();
    }
    [[nodiscard]] const std::vector<Row>& rows() const {
        return items_;
    }

    // `apply_list_<n>`, instantiated for this probe's row shape.
    void sync(Node& parent, const std::vector<Item>& source) {
        // Key/order hash first: an unchanged key list allocates nothing and touches no node.
        std::uint64_t order = tessera::ui::kEffectHashSeed;
        for (const Item& item : source) {
            order = tessera::ui::effect_hash(order, item.key);
        }
        order = tessera::ui::effect_hash(order, static_cast<int>(source.size()));
        if (!order_set_ || order != order_hash_) {
            order_set_ = true;
            order_hash_ = order;
            reconcile(parent, source);
        }
        // Content pass: outside the order-hash gate in the generated code too, so a content-only
        // change under unchanged keys still applies (and an unchanged item marks nothing dirty).
        for (std::size_t slot = 0; slot < count_; ++slot) {
            apply_item(slot, source[slot]);
        }
    }

    // The reconcile half of `apply_list_<n>`: detach, claim by key, revive-or-build, park the rest.
    void reconcile(Node& parent, const std::vector<Item>& source) {
        // Detach the current items, keeping their subtrees and per-item content state.
        const std::size_t old_count = count_;
        std::vector<std::unique_ptr<Node>> old_nodes(old_count);
        std::vector<Row> old_items = std::move(items_);
        std::vector<std::uint64_t> old_hashes = std::move(hashes_);
        std::vector<bool> old_set = std::move(set_);
        std::vector<std::string> old_keys = std::move(keys_);
        // Detached from the back: removing the first child of a vector shifts every other one.
        for (std::size_t slot = old_count; slot-- > 0;) {
            old_nodes[slot] = parent.remove_child(*old_items[slot].root);
        }

        // Key lookups by hash: a reorder or a filter must not scan the whole previous table.
        tessera::ui::ListKeyIndex old_index(old_keys);
        tessera::ui::ListKeySet seen_keys(source.size());
        // The new table is sized to the source: there is no item cap.
        std::vector<bool> reused(old_count);
        std::vector<std::string> next_keys(source.size());
        std::vector<Row> next_items(source.size());
        std::vector<std::uint64_t> next_hashes(source.size());
        std::vector<bool> next_set(source.size());
        std::size_t next = 0;
        // Id slots held by any live or parked item; a new item takes a free one.
        std::size_t id_bound = old_count + parked_.size() + source.size() + 1;
        for (std::size_t slot = 0; slot < old_count; ++slot) {
            if (old_items[slot].id_slot >= id_bound) {
                id_bound = old_items[slot].id_slot + 1;
            }
        }
        parked_.for_each([&](const ParkedRow& row) {
            if (row.item.id_slot >= id_bound) {
                id_bound = row.item.id_slot + 1;
            }
        });
        std::vector<bool> id_used(id_bound);
        for (std::size_t slot = 0; slot < old_count; ++slot) {
            id_used[old_items[slot].id_slot] = true;
        }
        parked_.for_each([&](const ParkedRow& row) { id_used[row.item.id_slot] = true; });
        ParkedRow revived;
        std::size_t id_cursor = 0;
        for (const Item& item : source) {
            std::string key = item.key;
            std::size_t match = old_count;
            if (const std::size_t claimed = old_index.take(key);
                claimed != tessera::ui::ListKeyIndex::kNone) {
                reused[claimed] = true;
                match = claimed;
            }
            if (seen_keys.contains(key)) {
                key += "#" + std::to_string(next);
            }
            if (match != old_count) {
                next_items[next] = std::move(old_items[match]);
                next_items[next].root = old_nodes[match].get();
                next_hashes[next] = old_hashes[match];
                next_set[next] = old_set[match];
                parent.insert_child(next, std::move(old_nodes[match]));
            } else if (parked_.take(key, revived)) {
                // Revive: the row the filter removed returns with its subtree and content hashes.
                next_items[next] = std::move(revived.item);
                next_hashes[next] = revived.hash;
                next_set[next] = revived.set;
                parent.insert_child(next, std::move(revived.node));
                ++revived_rows;
            } else {
                std::size_t id_slot = id_cursor;
                while (id_used[id_slot]) {
                    ++id_slot;
                }
                id_used[id_slot] = true;
                id_cursor = id_slot + 1;
                std::unique_ptr<Node> built = build_row(item, id_slot, next_items[next]);
                next_items[next].root = built.get();
                next_hashes[next] = 0;
                next_set[next] = false;
                parent.insert_child(next, std::move(built));
            }
            if (match != old_count) {
                ++reused_rows;
            }
            next_keys[next] = std::move(key);
            seen_keys.add(next_keys[next]);
            ++next;
        }
        // (kopt: no per-item component instances in this shape, so teardown is a no-op.)
        parked_.begin_pass(old_count, next);
        // A removed row is kept, already unmounted, for its key's return.
        for (std::size_t slot = 0; slot < old_count; ++slot) {
            if (reused[slot]) {
                continue;
            }
            ParkedRow entry;
            entry.node = std::move(old_nodes[slot]);
            entry.item = std::move(old_items[slot]);
            entry.hash = old_hashes[slot];
            entry.set = old_set[slot];
            parked_.park(std::move(old_keys[slot]), std::move(entry));
            ++parked_rows;
        }
        items_ = std::move(next_items);
        hashes_ = std::move(next_hashes);
        set_ = std::move(next_set);
        keys_ = std::move(next_keys);
        count_ = next;
    }

    // How many rows the last sync rebuilt (neither reused nor revived). Probe bookkeeping, not
    // generated code; it makes the park-floor eviction at N > 512 visible in the output.
    std::size_t rebuilt_rows = 0;
    std::size_t reused_rows = 0;
    std::size_t parked_rows = 0;
    std::size_t revived_rows = 0;
    std::size_t content_changes = 0;

private:
    std::uint64_t next_node_id_ = 100;

    std::unique_ptr<Node> build_row(const Item& item, std::size_t id_slot, Row& out) {
        auto row = std::make_unique<Node>(next_node_id_++);
        row->set_element_kind("View");
        row->set_class_name("row");
        auto label = std::make_unique<Node>(next_node_id_++);
        label->set_element_kind("Text");
        PaintData data;
        data.kind = PaintKind::Text;
        data.text = item.text;
        label->set_paint_data(data);
        Node& label_ref = row->add_child(std::move(label));
        out.root = row.get();
        out.label = &label_ref;
        out.id_slot = id_slot;
        ++rebuilt_rows;
        return row;
    }

    void apply_item(std::size_t slot, const Item& item) {
        const std::uint64_t hash = content_hash(item.text);
        Row& row = items_[slot];
        if (row.set && hashes_[slot] == hash) {
            return;
        }
        hashes_[slot] = hash;
        row.set = true;
        set_[slot] = true;
        PaintData data;
        data.kind = PaintKind::Text;
        data.text = item.text;
        row.label->set_paint_data(data);
        ++content_changes;
    }

    std::vector<Row> items_;
    std::vector<std::uint64_t> hashes_;
    std::vector<bool> set_;
    std::vector<std::string> keys_;
    std::size_t count_ = 0;
    bool order_set_ = false;
    std::uint64_t order_hash_ = 0;
    tessera::ui::ParkedRows<ParkedRow> parked_;
};

} // namespace list_churn
