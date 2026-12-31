// SPDX-License-Identifier: MIT

#include "tessera/ui/forms/field_array.hpp"

#include <algorithm>
#include <utility>

namespace tessera::ui::forms {

FieldArray::FieldArray(FieldArrayConfig config, std::vector<SchemaField> columns,
                       std::vector<SchemaEquality> equalities)
    : config_(std::move(config)),
      columns_(std::move(columns)),
      equalities_(std::move(equalities)) {
    commit_baseline();
}

FieldArray::FieldArray(const SchemaArray& schema, FormConfig row_config)
    : FieldArray(
          [&] {
              FieldArrayConfig config;
              config.name = schema.name;
              config.min_rows = schema.min_rows;
              if (schema.max_rows != 0) {
                  config.max_rows = std::min(config.max_rows, schema.max_rows);
              }
              config.row_config = row_config;
              return config;
          }(),
          schema.columns, schema.equalities) {}

std::unique_ptr<Form> FieldArray::make_row(std::span<const FormValue> values) const {
    if (!values.empty() && values.size() != columns_.size()) {
        return nullptr;
    }
    auto form = std::make_unique<Form>(config_.row_config);
    if (!apply_schema_fields(*form, columns_, equalities_)) {
        return nullptr;
    }
    for (std::size_t i = 0; i < values.size(); ++i) {
        FieldState* field = form->mutable_field(static_cast<FieldId>(i + 1));
        if (field == nullptr || (values[i].kind == FormValueKind::String &&
                                 values[i].text.size() > config_.row_config.max_value_bytes)) {
            return nullptr;
        }
        // Seeds are the row's baseline: initial == value, so a fresh row starts pristine.
        field->initial = values[i];
        field->value = values[i];
    }
    return form;
}

void FieldArray::commit_baseline() {
    baseline_keys_.clear();
    baseline_values_.clear();
    for (const Row& row : rows_) {
        baseline_keys_.push_back(row.key);
        std::vector<FormValue>& values = baseline_values_.emplace_back();
        for (const FieldState& field : row.form->fields()) {
            values.push_back(field.value);
        }
    }
}

std::optional<RowKey> FieldArray::insert(std::size_t index, std::span<const FormValue> values) {
    if (index > rows_.size() || rows_.size() >= config_.max_rows) {
        return std::nullopt;
    }
    std::unique_ptr<Form> form = make_row(values);
    if (form == nullptr) {
        return std::nullopt;
    }
    const RowKey key = next_key_++;
    rows_.insert(rows_.begin() + static_cast<std::ptrdiff_t>(index), Row{key, std::move(form)});
    changed();
    return key;
}

std::optional<RowKey> FieldArray::append(std::span<const FormValue> values) {
    return insert(rows_.size(), values);
}

std::optional<RowKey> FieldArray::prepend(std::span<const FormValue> values) {
    return insert(0, values);
}

bool FieldArray::remove(std::size_t index) {
    if (index >= rows_.size()) {
        return false;
    }
    rows_[index].form->cancel_all_async();
    rows_.erase(rows_.begin() + static_cast<std::ptrdiff_t>(index));
    changed();
    return true;
}

bool FieldArray::remove_key(RowKey key) {
    const auto index = index_of(key);
    return index.has_value() && remove(*index);
}

bool FieldArray::move(std::size_t from, std::size_t to) {
    if (from >= rows_.size() || to >= rows_.size()) {
        return false;
    }
    if (from == to) {
        return true;
    }
    Row moved = std::move(rows_[from]);
    rows_.erase(rows_.begin() + static_cast<std::ptrdiff_t>(from));
    rows_.insert(rows_.begin() + static_cast<std::ptrdiff_t>(to), std::move(moved));
    changed();
    return true;
}

bool FieldArray::swap(std::size_t a, std::size_t b) {
    if (a >= rows_.size() || b >= rows_.size()) {
        return false;
    }
    std::swap(rows_[a], rows_[b]);
    changed();
    return true;
}

bool FieldArray::update(std::size_t index, std::span<const FormValue> values) {
    Form* form = row(index);
    if (form == nullptr || values.size() != columns_.size() ||
        std::ranges::any_of(values, [this](const FormValue& value) {
            return value.kind == FormValueKind::String &&
                   value.text.size() > config_.row_config.max_value_bytes;
        })) {
        return false;
    }
    for (std::size_t i = 0; i < values.size(); ++i) {
        (void)form->set_value(static_cast<FieldId>(i + 1), values[i]);
    }
    return true;
}

RowKey FieldArray::key_at(std::size_t index) const {
    return index < rows_.size() ? rows_[index].key : kInvalidRowKey;
}

std::optional<std::size_t> FieldArray::index_of(RowKey key) const {
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (rows_[i].key == key) {
            return i;
        }
    }
    return std::nullopt;
}

Form* FieldArray::row(std::size_t index) {
    return index < rows_.size() ? rows_[index].form.get() : nullptr;
}

const Form* FieldArray::row(std::size_t index) const {
    return index < rows_.size() ? rows_[index].form.get() : nullptr;
}

Form* FieldArray::row_by_key(RowKey key) {
    const auto index = index_of(key);
    return index.has_value() ? rows_[*index].form.get() : nullptr;
}

std::string FieldArray::path(std::size_t index, std::string_view column) const {
    std::string out = config_.name;
    out += '[';
    out += std::to_string(index);
    out += "].";
    out.append(column.data(), column.size());
    return out;
}

bool FieldArray::set_value(std::size_t index, std::string_view column, FormValue value) {
    Form* form = row(index);
    if (form == nullptr) {
        return false;
    }
    const auto id = form->find_field(column);
    return id.has_value() && form->set_value(*id, std::move(value));
}

bool FieldArray::validate_all() {
    bool ok = array_issue() == ArrayIssue::None;
    for (Row& row : rows_) {
        ok = row.form->validate_all(false) && ok;
    }
    return ok;
}

bool FieldArray::valid() const {
    if (array_issue() != ArrayIssue::None) {
        return false;
    }
    return std::all_of(rows_.begin(), rows_.end(),
                       [](const Row& row) { return row.form->valid(); });
}

ArrayIssue FieldArray::array_issue() const {
    if (rows_.size() < config_.min_rows) {
        return ArrayIssue::TooFew;
    }
    if (rows_.size() > config_.max_rows) {
        return ArrayIssue::TooMany;
    }
    return ArrayIssue::None;
}

bool FieldArray::dirty() const {
    if (rows_.size() != baseline_keys_.size()) {
        return true;
    }
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (rows_[i].key != baseline_keys_[i]) {
            return true;
        }
        for (const FieldState& field : rows_[i].form->fields()) {
            if (field.dirty) {
                return true;
            }
        }
    }
    return false;
}

bool FieldArray::replace(std::span<const std::vector<FormValue>> rows) {
    if (rows.size() > config_.max_rows) {
        return false;
    }
    std::vector<Row> fresh;
    fresh.reserve(rows.size());
    RowKey key = next_key_;
    for (const std::vector<FormValue>& values : rows) {
        std::unique_ptr<Form> form = make_row(values);
        if (form == nullptr) {
            return false; // nothing was swapped in: the previous rows stay intact
        }
        fresh.push_back(Row{key++, std::move(form)});
    }
    for (Row& row : rows_) {
        row.form->cancel_all_async();
    }
    next_key_ = key;
    rows_ = std::move(fresh);
    changed();
    return true;
}

bool FieldArray::reset_to(std::span<const std::vector<FormValue>> rows) {
    if (!replace(rows)) {
        return false;
    }
    commit_baseline();
    return true;
}

void FieldArray::reset() {
    // A copy: replace() does not touch the baseline, but commit_baseline() rewrites it.
    const std::vector<std::vector<FormValue>> values = baseline_values_;
    (void)reset_to(values);
}

} // namespace tessera::ui::forms
