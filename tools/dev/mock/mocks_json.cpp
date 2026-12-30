// SPDX-License-Identifier: MIT

// The mock runtime's JSON: interpreter values, typed responses, the list, the trace and the saved
// session state.

#include "mock/mocks.hpp"
#include "tessera/compiler/eval/evaluator.hpp"

#include <algorithm>

namespace tessera::dev::mock {
namespace {

constexpr int kMaxDepth = 16;

eval::Value eval_json(const Json& json) {
    eval::JsonValue out;
    if (const auto flag = json.as_bool()) {
        out.kind = eval::JsonValue::Kind::Bool;
        out.boolean = *flag;
    } else if (const auto number = json.as_number()) {
        out.kind = eval::JsonValue::Kind::Number;
        out.number = *number;
    } else if (const auto text = json.as_string()) {
        out.kind = eval::JsonValue::Kind::String;
        out.text = std::string(*text);
    } else if (const Json::Array* array = json.as_array()) {
        out.kind = eval::JsonValue::Kind::Array;
        for (const Json& item : *array) {
            out.items.push_back(eval_json(item));
        }
    } else if (const Json::Object* object = json.as_object()) {
        out.kind = eval::JsonValue::Kind::Object;
        for (const auto& [key, member] : *object) {
            out.members.emplace_back(key, eval_json(member));
        }
    }
    return eval::Value::of_json(std::move(out));
}

Json strings(const Object* members) {
    Json::Array out;
    if (members != nullptr) {
        for (const auto& [name, value] : members->members) {
            out.push_back(Json::string(name));
        }
    }
    return Json::array(std::move(out));
}

Json count(std::uint64_t value) {
    return Json::integer(static_cast<std::int64_t>(value));
}

} // namespace

Json value_json(const eval::Value& value) {
    if (const bool* flag = value.as_bool()) {
        return Json::boolean(*flag);
    }
    if (const std::int32_t* whole = value.as_int()) {
        return Json::integer(*whole);
    }
    if (const double* number = value.as_float()) {
        return Json::number(*number);
    }
    if (const std::string* text = value.as_string()) {
        return Json::string(*text);
    }
    const auto list = [](const std::vector<eval::Value>& items) {
        Json::Array out;
        for (const eval::Value& item : items) {
            out.push_back(value_json(item));
        }
        return Json::array(std::move(out));
    };
    if (const eval::List* items = value.as_list()) {
        return list(*items);
    }
    if (const eval::TupleValue* tuple = value.as_tuple()) {
        return list(tuple->elements);
    }
    Json::Object members;
    if (const eval::Record* record = value.as_record()) {
        for (const eval::RecordField& field : record->fields) {
            members.emplace_back(field.name, value_json(field.value));
        }
    } else if (const eval::MapValue* map = value.as_map()) {
        for (const auto& [key, item] : map->entries) {
            members.emplace_back(key, value_json(item));
        }
    } else if (const eval::JsonValue* json = value.as_json()) {
        switch (json->kind) {
        case eval::JsonValue::Kind::Bool:
            return Json::boolean(json->boolean);
        case eval::JsonValue::Kind::Number:
            return Json::number(json->number);
        case eval::JsonValue::Kind::String:
            return Json::string(json->text);
        case eval::JsonValue::Kind::Array:
            return list(json->items);
        case eval::JsonValue::Kind::Null:
            return Json();
        case eval::JsonValue::Kind::Object:
            for (const auto& [key, item] : json->members) {
                members.emplace_back(key, value_json(item));
            }
            break;
        }
    } else {
        return Json();
    }
    return Json::object(std::move(members));
}

std::expected<eval::Value, std::string> Mocks::typed(const Json& json,
                                                     const std::string& type) const {
    if (type == "void") {
        return eval::Value::null();
    }
    eval::Evaluator evaluator;
    evaluator.set_budget(eval::Evaluator::Budget::unlimited()); // the size is already bounded
    evaluator.set_record_types(&types_);
    const ir::ExprPtr cast = ir::make_check_cast(type, ir::make_ref("v"));
    const eval::Scope scope{{"v", eval_json(json)}};
    auto value = evaluator.evaluate(*cast, scope);
    if (!value) {
        return std::unexpected(value.error().message);
    }
    if (const eval::CastFailure* failure = value->as_cast_failure()) {
        return std::unexpected(failure->reason);
    }
    return std::move(*value);
}

Json Mocks::default_of(std::string_view type, int depth) const {
    if (type == "bool") {
        return Json::boolean(false);
    }
    if (type == "string") {
        return Json::string("");
    }
    if (type.starts_with("list<")) {
        return Json::array();
    }
    if (type.starts_with("map<")) {
        return Json::object();
    }
    if (type == "void" || type.starts_with("optional<") || depth > kMaxDepth) {
        return Json();
    }
    const auto record = std::ranges::find(types_, type, &ir::RecordType::name);
    if (record == types_.end()) {
        return Json::integer(0); // every other scalar is a number
    }
    Json::Object out;
    for (const ir::RecordMember& member : record->members) {
        out.emplace_back(member.name, default_of(member.type, depth + 1));
    }
    return Json::object(std::move(out));
}

Json Mocks::list() const {
    Json::Array out;
    for (const Slot& slot : slots_) {
        const auto session = sessions_.find(slot.interface);
        out.push_back(Json::object(
            {{"path", Json::string(slot.path)},
             {"interface", Json::string(slot.interface)},
             {"status", Json::string(slot.status)},
             {"reason", Json::string(slot.reason)},
             {"serving", Json::boolean(active(slot))},
             {"disabled", Json::boolean(slot.disabled)},
             {"methods", strings(slot.module ? &slot.module->methods() : nullptr)},
             {"observables", strings(slot.module ? &slot.module->observables() : nullptr)},
             {"calls", count(session != sessions_.end() ? session->second.calls : 0)},
             {"version", count(slot.version)},
             {"sha256", Json::string(slot.sha256)}}));
    }
    return Json::array(std::move(out));
}

Json Mocks::trace() const {
    Json::Array files;
    for (const Slot& slot : slots_) {
        files.push_back(Json::object({{"path", Json::string(slot.path)},
                                      {"version", count(slot.version)},
                                      {"sha256", Json::string(slot.sha256)}}));
    }
    Json::Array entries;
    for (std::size_t seq = 0; seq < entries_.size(); ++seq) {
        const Entry& entry = entries_[seq];
        Json::Object out{{"seq", count(seq)},
                         {"interface", Json::string(entry.interface)},
                         {"method", Json::string(entry.method)},
                         {"args", entry.args},
                         {"response", entry.response},
                         {"simTimeMs", count(entry.time_ms)}};
        if (entry.unmocked) {
            out.emplace_back("unmocked", Json::boolean(true));
        }
        entries.push_back(Json::object(std::move(out)));
    }
    return Json::object({{"schema", Json::integer(1)},
                         {"mockFiles", Json::array(std::move(files))},
                         {"entries", Json::array(std::move(entries))}});
}

Json Mocks::state() const {
    Json::Array out;
    for (const auto& [interface, session] : sessions_) {
        Json::Object counts;
        for (const auto& [method, calls] : session.counts) {
            counts.emplace_back(method, count(calls));
        }
        out.push_back(Json::object({{"interface", Json::string(interface)},
                                    {"session", session.data},
                                    {"callCounts", Json::object(std::move(counts))},
                                    {"calls", count(session.calls)},
                                    {"random", count(session.random.state)}}));
    }
    // A restored session starts without what a secure field gave it (ADR-164).
    return scrubbed(
        Json::object({{"nowMs", count(now_ms_)}, {"sessions", Json::array(std::move(out))}}), "");
}

void Mocks::restore(const Json& state) {
    const auto number = [](const Json* node) -> std::uint64_t {
        const auto value = node != nullptr ? node->as_integer() : std::nullopt;
        return value && *value >= 0 ? static_cast<std::uint64_t>(*value) : 0;
    };
    sessions_.clear();
    pending_.clear();
    changed_ = true;
    now_ms_ = number(state.find("nowMs"));
    const Json* list = state.find("sessions");
    const Json::Array* items = list != nullptr ? list->as_array() : nullptr;
    if (items == nullptr) {
        return;
    }
    for (const Json& item : *items) {
        const Json* interface = item.find("interface");
        const auto id = interface != nullptr ? interface->as_string() : std::nullopt;
        if (!id) {
            continue;
        }
        Session& session = sessions_[std::string(*id)];
        if (const Json* data = item.find("session"); data != nullptr && data->is_object()) {
            session.data = *data;
        }
        if (const Json* counts = item.find("callCounts")) {
            if (const Json::Object* members = counts->as_object()) {
                for (const auto& [method, calls] : *members) {
                    session.counts[method] = static_cast<std::uint32_t>(number(&calls));
                }
            }
        }
        session.calls = static_cast<std::uint32_t>(number(item.find("calls")));
        session.random.state = static_cast<std::uint32_t>(number(item.find("random")));
    }
}

} // namespace tessera::dev::mock
