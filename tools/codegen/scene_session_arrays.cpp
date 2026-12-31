// SPDX-License-Identifier: MIT

#include "scene_session.hpp"
#include "scene_session_arrays.hpp"
#include "scene_session_slots.hpp"

#include <algorithm>
#include <utility>

namespace tessera::compiler::codegen::cli {
namespace {

constexpr std::size_t kMaxRows = 64; // `FieldArray`'s default cap

eval::Value* cell_of(std::vector<SceneInstanceFrame>& frames, std::size_t frame,
                     const std::string& state) {
    if (frame >= frames.size() || frames[frame].scope == nullptr) {
        return nullptr;
    }
    const auto found = frames[frame].scope->find("state::" + state);
    return found != frames[frame].scope->end() ? &found->second : nullptr;
}

} // namespace

PreviewFieldArrays::State& PreviewFieldArrays::state_of(const SceneFormArray& array) {
    State& state = states_[array.owner + "/" + array.name];
    if (state.next_key == 0) {
        state.next_key = static_cast<std::int32_t>(array.seed.size()) + 1;
    }
    return state;
}

void PreviewFieldArrays::seed(SceneFormBinding& row) const {
    for (const SceneFormArray& array : arrays_) {
        if (array.owner != row.row_owner || array.name != row.row_array) {
            continue;
        }
        const std::vector<std::string>* values = nullptr;
        if (const auto state = states_.find(array.owner + "/" + array.name);
            state != states_.end()) {
            if (const auto found = state->second.values.find(row.row_key);
                found != state->second.values.end()) {
                values = &found->second;
            }
        }
        const auto index = static_cast<std::size_t>(row.row_key - 1);
        if (values == nullptr && row.row_key > 0 && index < array.seed.size()) {
            values = &array.seed[index];
        }
        row.seeds.clear();
        for (std::size_t i = 0; i < array.columns.size(); ++i) {
            row.seeds.emplace_back(array.columns[i], values != nullptr && i < values->size()
                                                         ? (*values)[i]
                                                         : std::string());
        }
    }
}

void PreviewFieldArrays::queue(std::size_t frame, const std::string& target,
                               const std::string& method, const std::vector<eval::Value>& args) {
    ops_.push_back({frame, target.substr(std::string_view("array::").size()), method, args});
}

void PreviewFieldArrays::apply(std::vector<SceneInstanceFrame>& frames) {
    for (const Op& op : std::exchange(ops_, {})) {
        // A row's handler runs in the row's frame: the array is the nearest one up the chain.
        const SceneFormArray* array = nullptr;
        for (std::size_t frame = op.frame; array == nullptr && frame < frames.size();
             frame = frames[frame].parent) {
            const auto found = std::ranges::find_if(arrays_, [&](const SceneFormArray& entry) {
                return entry.frame == frame && entry.name == op.name;
            });
            array = found != arrays_.end() ? &*found : nullptr;
            if (frame == 0) {
                break;
            }
        }
        eval::Value* cell =
            array != nullptr ? cell_of(frames, array->frame, array->rows_state) : nullptr;
        if (cell == nullptr || cell->as_list() == nullptr) {
            continue;
        }
        eval::List rows = *cell->as_list();
        std::size_t at = rows.size();
        std::size_t first = 0;
        if (op.method != "append") {
            const std::int32_t* index = op.args.empty() ? nullptr : op.args.front().as_int();
            if (index == nullptr || *index < 0 || static_cast<std::size_t>(*index) > rows.size()) {
                continue;
            }
            at = static_cast<std::size_t>(*index);
            first = 1;
        }
        if (op.method == "remove") {
            if (at < rows.size()) {
                rows.erase(rows.begin() + static_cast<std::ptrdiff_t>(at));
            }
        } else if (rows.size() < kMaxRows) {
            State& state = state_of(*array);
            std::vector<std::string>& values = state.values[state.next_key];
            values.assign(array->columns.size(), std::string());
            for (std::size_t i = first; i < op.args.size() && i - first < values.size(); ++i) {
                if (const std::string* text = op.args[i].as_string()) {
                    values[i - first] = *text;
                }
            }
            rows.insert(rows.begin() + static_cast<std::ptrdiff_t>(at),
                        eval::Value::of_int(state.next_key++));
        }
        *cell = eval::Value::of_list(std::move(rows));
    }
}

std::vector<std::size_t> PreviewFieldArrays::rows_of(const PreviewForms& forms, std::size_t owner) {
    std::vector<std::size_t> rows;
    for (std::size_t i = 0; i < forms.size(); ++i) {
        const SceneFormBinding& row = forms[i]->binding;
        if (!row.row_array.empty() && forms[i]->controller &&
            row.row_owner == forms[owner]->binding.key) {
            rows.push_back(i);
        }
    }
    return rows;
}

std::size_t PreviewFieldArrays::owner_of(const PreviewForms& forms, std::size_t index) {
    if (index < forms.size() && !forms[index]->binding.row_array.empty()) {
        for (std::size_t i = 0; i < forms.size(); ++i) {
            if (forms[i]->binding.key == forms[index]->binding.row_owner) {
                return i;
            }
        }
    }
    return index;
}

void PreviewFieldArrays::fill_data(const PreviewForms& forms, std::size_t owner,
                                   std::vector<SceneInstanceFrame>& frames, bool clear) const {
    const std::string& key = forms[owner]->binding.key;
    for (const SceneFormArray& array : arrays_) {
        eval::Value* cell = array.owner == key && !array.data_state.empty()
                                ? cell_of(frames, array.frame, array.data_state)
                                : nullptr;
        if (cell == nullptr) {
            continue;
        }
        // The record type is the state's element type (`Name[]`).
        std::string record;
        for (const ir::State& state : frames[array.frame].component->state) {
            if (state.name == array.data_state && state.type.ends_with("[]")) {
                record = state.type.substr(0, state.type.size() - 2);
            }
        }
        const bool plain = array.columns.size() == 1 && array.columns.front() == "value";
        eval::List rows;
        for (const auto& form : forms) {
            const SceneFormBinding& row = form->binding;
            if (clear || row.row_owner != key || row.row_array != array.name || !form->controller) {
                continue;
            }
            const auto text = [&](const std::string& column) {
                const tessera::ui::forms::FieldState* field = form->controller->field(column);
                return eval::Value::of_string(field != nullptr ? field->value.text : std::string());
            };
            if (plain) {
                rows.push_back(text(array.columns.front()));
                continue;
            }
            eval::Record entry;
            entry.type = record;
            for (const std::string& column : array.columns) {
                entry.fields.push_back({column, text(column)});
            }
            rows.push_back(eval::Value::of_record(std::move(entry)));
        }
        *cell = eval::Value::of_list(std::move(rows));
    }
}

void PreviewFieldArrays::reset(const std::string& owner, std::vector<SceneInstanceFrame>& frames) {
    for (const SceneFormArray& array : arrays_) {
        eval::Value* cell =
            array.owner == owner ? cell_of(frames, array.frame, array.rows_state) : nullptr;
        if (cell == nullptr) {
            continue;
        }
        State& state = state_of(array);
        eval::List rows;
        for (const std::vector<std::string>& seed : array.seed) {
            state.values[state.next_key] = seed;
            rows.push_back(eval::Value::of_int(state.next_key++));
        }
        *cell = eval::Value::of_list(std::move(rows));
    }
}

} // namespace tessera::compiler::codegen::cli
