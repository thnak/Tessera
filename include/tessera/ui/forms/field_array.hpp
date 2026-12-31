// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/forms/form_model.hpp"
#include "tessera/ui/forms/schema_import.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::forms {

// useFieldArray equivalent (ADR-107): a bounded list of rows, each row a small Form built from the
// same column set. Rows carry a stable key that survives insert/remove/move, so per-row state
// (value, touched, issues) follows the row instead of its index (spec section 8.1: "arrays use
// stable keys"). The array is a model: it performs no I/O and owns no widgets.
using RowKey = std::uint64_t;
inline constexpr RowKey kInvalidRowKey = 0;

struct FieldArrayConfig {
    std::string name = "items";
    std::size_t min_rows = 0;
    std::size_t max_rows = 64; // hard cap; a schema max can only lower it
    FormConfig row_config{};   // per-row Form caps and submit policy
};

enum class ArrayIssue : std::uint8_t { None, TooFew, TooMany };

class FieldArray {
public:
    FieldArray(FieldArrayConfig config, std::vector<SchemaField> columns,
               std::vector<SchemaEquality> equalities = {});
    // Builds from an imported z.array(...): name, min/max rows and columns come from the schema.
    FieldArray(const SchemaArray& schema, FormConfig row_config = {});

    // append/insert/prepend create a row seeded with the columns' initial values (or `values`,
    // one per column in column order). They return the new row's key, or nullopt at the row cap
    // or when `values` has the wrong arity / an oversized value.
    std::optional<RowKey> append(std::span<const FormValue> values = {});
    std::optional<RowKey> prepend(std::span<const FormValue> values = {});
    std::optional<RowKey> insert(std::size_t index, std::span<const FormValue> values = {});
    // Removing below min_rows is allowed (the array then reports TooFew); callers gate in UI.
    bool remove(std::size_t index);
    bool remove_key(RowKey key);
    bool move(std::size_t from, std::size_t to);
    bool swap(std::size_t a, std::size_t b);
    // Called after the row list changes (insert, remove, move, swap, replace), so an owner that
    // mirrors the keys can follow. The context must outlive the array or clear the hook.
    using ChangeHook = void (*)(void* context);
    void set_change_hook(ChangeHook hook, void* context) {
        change_hook_ = hook;
        change_context_ = context;
    }

    // Writes one row's values in column order. The row keeps its key and touched state; false
    // (with no change) for a bad index, arity or an oversized value.
    bool update(std::size_t index, std::span<const FormValue> values);
    // Replaces all rows with new ones (fresh keys). The baseline stays, so reset() still returns
    // to it. False (with no change) past the row cap or for a bad value list.
    bool replace(std::span<const std::vector<FormValue>> rows);

    [[nodiscard]] std::size_t size() const {
        return rows_.size();
    }
    [[nodiscard]] RowKey key_at(std::size_t index) const;
    [[nodiscard]] std::optional<std::size_t> index_of(RowKey key) const;
    [[nodiscard]] Form* row(std::size_t index);
    [[nodiscard]] const Form* row(std::size_t index) const;
    [[nodiscard]] Form* row_by_key(RowKey key);
    [[nodiscard]] const std::vector<SchemaField>& columns() const {
        return columns_;
    }
    // react-hook-form style path of a cell at the current position, e.g. "items[2].sku".
    [[nodiscard]] std::string path(std::size_t index, std::string_view column) const;

    // Values/validation over the rows. set_value touches nothing else; validate_all validates every
    // row (sync) and returns true when no row has a blocking issue and the row count is in range.
    bool set_value(std::size_t index, std::string_view column, FormValue value);
    bool validate_all();
    [[nodiscard]] bool valid() const;
    [[nodiscard]] ArrayIssue array_issue() const;
    // True when the row count or order differs from the committed baseline or any row is dirty.
    [[nodiscard]] bool dirty() const;

    // reset(values): replaces all rows with `rows` (each a full value list) as the new baseline and
    // assigns fresh keys. reset() restores the committed baseline row order/values, also under
    // fresh keys: the rows are new `Form`s, so nothing bound to an old key may keep its pointer.
    bool reset_to(std::span<const std::vector<FormValue>> rows);
    void reset();

private:
    struct Row {
        RowKey key = kInvalidRowKey;
        std::unique_ptr<Form> form;
    };
    std::unique_ptr<Form> make_row(std::span<const FormValue> values) const;
    void commit_baseline();
    void changed() const {
        if (change_hook_ != nullptr) {
            change_hook_(change_context_);
        }
    }

    FieldArrayConfig config_;
    std::vector<SchemaField> columns_;
    std::vector<SchemaEquality> equalities_;
    std::vector<Row> rows_;
    std::vector<std::vector<FormValue>> baseline_values_;
    std::vector<RowKey> baseline_keys_;
    RowKey next_key_ = 1;
    ChangeHook change_hook_ = nullptr;
    void* change_context_ = nullptr;
};

} // namespace tessera::ui::forms
