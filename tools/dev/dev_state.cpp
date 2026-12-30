// SPDX-License-Identifier: MIT

// Named snapshots of a whole session: every state cell of the root and of each component instance,
// the route stack and the `useStorage` entries. Cells are restored by the edit rule of
// scene_state.hpp (component id, cell id, type); what no longer matches starts at its initializer
// and is reported by `PreviewSession::dropped_cells()`.

#include "dev_session.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/harness/json_write.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>

namespace tessera::dev {
namespace {

namespace fs = std::filesystem;
namespace ui = tessera::ui;
using Json = tessera::harness::JsonValue;

constexpr std::int64_t kStateVersion = 1;
constexpr std::uintmax_t kMaxStateBytes = 4U * 1024U * 1024U;

// A name that is one file name on every platform.
bool valid_name(std::string_view name) {
    return !name.empty() && name.size() <= 64 && name.front() != '.' &&
           std::all_of(name.begin(), name.end(), [](char c) {
               return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '_' ||
                      c == '.';
           });
}

constexpr std::string_view kBadName = "a state name is 1 to 64 letters, digits, '-', '_' or '.'";

fs::path state_file(const DevOptions& options, std::string_view name) {
    return options.state_dir / "snapshots" / (std::string(name) + ".json");
}

Json scalar_json(const ui::StateScalar& scalar) {
    if (const bool* flag = std::get_if<bool>(&scalar)) {
        return Json::boolean(*flag);
    }
    if (const int* whole = std::get_if<int>(&scalar)) {
        return Json::integer(*whole);
    }
    if (const double* number = std::get_if<double>(&scalar)) {
        return Json::number(*number);
    }
    return Json::string(std::get<std::string>(scalar));
}

// The scalar a JSON value holds for a cell of IR type `type` (the element type for a list).
std::optional<ui::StateScalar> scalar_of(const Json& value, std::string_view type) {
    if (type == "bool") {
        const auto flag = value.as_bool();
        return flag ? std::optional<ui::StateScalar>(*flag) : std::nullopt;
    }
    if (type == "int") {
        const auto whole = value.as_integer();
        return whole ? std::optional<ui::StateScalar>(static_cast<int>(*whole)) : std::nullopt;
    }
    if (type == "float" || type == "length") {
        const auto number = value.as_number();
        return number ? std::optional<ui::StateScalar>(*number) : std::nullopt;
    }
    const auto text = value.as_string();
    return text ? std::optional<ui::StateScalar>(std::string(*text)) : std::nullopt;
}

Json component_json(const std::string& path, const cli::CarriedState& state) {
    Json::Array cells;
    std::string component_id;
    for (const cli::CarriedCell& cell : state.cells) {
        component_id = cell.key.component_id;
        Json value;
        if (cell.value.is_list) {
            Json::Array items;
            for (const ui::StateScalar& item : cell.value.items) {
                items.push_back(scalar_json(item));
            }
            value = Json::array(std::move(items));
        } else {
            value = scalar_json(cell.value.value);
        }
        cells.push_back(Json::object({{"id", Json::string(cell.key.cell_id)},
                                      {"type", Json::string(cell.key.ir_type)},
                                      {"value", std::move(value)}}));
    }
    return Json::object({{"path", Json::string(path)},
                         {"componentId", Json::string(component_id)},
                         {"cells", Json::array(std::move(cells))}});
}

std::string string_member(const Json& object, std::string_view name) {
    const Json* node = object.is_object() ? object.find(name) : nullptr;
    const auto text = node != nullptr ? node->as_string() : std::nullopt;
    return text ? std::string(*text) : std::string();
}

const Json::Array* array_member(const Json& object, std::string_view name) {
    const Json* node = object.is_object() ? object.find(name) : nullptr;
    return node != nullptr ? node->as_array() : nullptr;
}

cli::CarriedState state_of(const Json& component) {
    cli::CarriedState state;
    const std::string id = string_member(component, "componentId");
    const Json::Array* cells = array_member(component, "cells");
    if (cells == nullptr) {
        return state;
    }
    for (const Json& entry : *cells) {
        cli::CarriedCell cell;
        cell.key = {id, string_member(entry, "id"), string_member(entry, "type")};
        cell.value.name = cell.key.cell_id;
        const Json* value = entry.is_object() ? entry.find("value") : nullptr;
        if (value == nullptr) {
            continue;
        }
        std::string_view type = cell.key.ir_type;
        if (const Json::Array* items = value->as_array()) {
            cell.value.is_list = true;
            if (type.starts_with("list<") && type.ends_with(">")) {
                type = type.substr(5, type.size() - 6);
            }
            for (const Json& item : *items) {
                if (auto scalar = scalar_of(item, type)) {
                    cell.value.items.push_back(std::move(*scalar));
                }
            }
        } else if (auto scalar = scalar_of(*value, type)) {
            cell.value.value = std::move(*scalar);
        } else {
            continue;
        }
        state.cells.push_back(std::move(cell));
    }
    return state;
}

} // namespace

tessera::harness::JsonValue DevSession::state_document() {
    Json::Array route;
    for (const std::string& path : host_.router().history()) {
        if (!host_.mocks().holds_secret(path)) {
            route.push_back(Json::string(path));
        }
    }
    Json::Object storage;
    // A key a secret cell persists under is left out (ADR-164): the entry stays in the app's own
    // storage, and loading the snapshot reads the cell's initial value.
    const auto& secret_keys = host_.mocks().secrets().storage_keys;
    for (auto& [key, text] : host_.storage().entries()) {
        if (!secret_keys.contains(key) && !host_.mocks().holds_secret(text)) {
            storage.emplace_back(key, Json::string(std::move(text)));
        }
    }
    Json::Array components;
    if (running()) {
        components.push_back(component_json("", canvas_->preview()->capture()));
        for (const cli::CarriedInstance& instance : canvas_->preview()->capture_instances()) {
            components.push_back(component_json(instance.path, instance.state));
        }
    }
    Json::Object out;
    out.reserve(5);
    out.emplace_back("version", Json::integer(kStateVersion));
    out.emplace_back("route", Json::array(std::move(route)));
    out.emplace_back("storage", Json::object(std::move(storage)));
    out.emplace_back("components", Json::array(std::move(components)));
    if (host_.mocks().present()) {
        out.emplace_back("mocks", host_.mocks().state()); // `ctx.session` and the counters
    }
    return Json::object(std::move(out));
}

std::string DevSession::save_state(std::string_view name) {
    if (!valid_name(name)) {
        return std::string(kBadName);
    }
    if (!running()) {
        return "no tree is running";
    }
    const auto text = tessera::harness::to_json(state_document());
    if (!text) {
        return "the state holds a value with no JSON form";
    }
    const fs::path path = state_file(options_, name);
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << *text << '\n';
    return out ? std::string() : "cannot write `" + path.generic_string() + "`";
}

std::string DevSession::load_state(std::string_view name) {
    if (!valid_name(name)) {
        return std::string(kBadName);
    }
    const fs::path path = state_file(options_, name);
    std::error_code error;
    if (fs::file_size(path, error) > kMaxStateBytes || error) {
        return "no saved state `" + std::string(name) + "` in " +
               path.parent_path().generic_string();
    }
    std::ifstream in(path, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
        text.pop_back();
    }
    const auto parsed = tessera::harness::parse_json(text);
    const Json* version = parsed && parsed->is_object() ? parsed->find("version") : nullptr;
    if (version == nullptr || version->as_integer() != kStateVersion) {
        return "`" + std::string(name) + "` is not a saved state of this version";
    }
    std::vector<std::string> route;
    if (const Json::Array* list = array_member(*parsed, "route")) {
        for (const Json& item : *list) {
            if (const auto entry = item.as_string()) {
                route.emplace_back(*entry);
            }
        }
    }
    cli::CarriedState root;
    std::vector<cli::CarriedInstance> instances;
    if (const Json::Array* list = array_member(*parsed, "components")) {
        for (const Json& component : *list) {
            std::string instance = string_member(component, "path");
            if (instance.empty()) {
                root = state_of(component);
            } else {
                instances.push_back({std::move(instance), state_of(component)});
            }
        }
    }
    // The stored entries first: the tree reads them while it is built. They replace the current
    // ones, so a key the snapshot does not hold reads its default again.
    host_.storage().clear();
    if (const Json* storage = parsed->find("storage");
        storage != nullptr && storage->as_object() != nullptr) {
        for (const auto& [key, value] : *storage->as_object()) {
            if (const auto entry = value.as_string()) {
                host_.storage().save(key, std::string(*entry));
            }
        }
    }
    // A snapshot is the whole session: one without mock state starts the mocks over.
    const Json* mocked = parsed->find("mocks");
    host_.mocks().restore(mocked != nullptr ? *mocked : Json::object());
    host_.router().reset(std::move(route));
    restore_app_route();
    canvas_->stage_state(std::move(root), std::move(instances));
    return reload() ? std::string() : "the project does not compile; the state is staged";
}

std::string DevSession::delete_state(std::string_view name) {
    if (!valid_name(name)) {
        return std::string(kBadName);
    }
    std::error_code error;
    return fs::remove(state_file(options_, name), error)
               ? std::string()
               : "no saved state `" + std::string(name) + "`";
}

bool DevSession::clear_state() {
    canvas_ = std::make_unique<cli::CanvasSceneSession>();
    host_.storage().clear();
    host_.mocks().reset();
    host_.router().reset({options_.route});
    restore_app_route();
    return reload();
}

std::vector<std::string> DevSession::saved_states() const {
    std::vector<std::string> names;
    std::error_code error;
    for (fs::directory_iterator it(options_.state_dir / "snapshots", error), end;
         !error && it != end; it.increment(error)) {
        if (it->path().extension() == ".json") {
            names.push_back(it->path().stem().generic_string());
        }
    }
    std::sort(names.begin(), names.end());
    return names;
}

} // namespace tessera::dev
