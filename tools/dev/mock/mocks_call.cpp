// SPDX-License-Identifier: MIT

// Running a mock's handlers: methods, observables, limits and delayed replies.

#include "mock/mocks.hpp"

#include <algorithm>
#include <array>

namespace tessera::dev::mock {
namespace {

// CPU caps as step budgets, so the same mock stops at the same place on every machine (spec
// section 4.5 gives 50 ms a call and 10 s a session).
constexpr std::size_t kCallSteps = 500'000;
constexpr std::uint64_t kSessionSteps = 50'000'000;
constexpr std::uint32_t kMaxCalls = 1000;
constexpr std::size_t kMaxArgsBytes = 8 * 1024;
constexpr std::size_t kMaxResponseBytes = 64 * 1024;
constexpr std::size_t kMaxSessionBytes = 1024 * 1024;
constexpr std::size_t kMaxPending = 64;
constexpr std::size_t kMaxTraceEntries = 10'000;
constexpr std::size_t kMaxTraceBytes = 4 * 1024 * 1024;

bool error_code(std::string_view code) {
    return !code.empty() && code.size() <= 64 && std::ranges::all_of(code, [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    });
}

struct Result {
    Json response; // `{value}` or `{error}`, without `delayMs`
    std::uint32_t delay_ms = 0;
};

std::expected<Result, Failure> validate(const Json& result) {
    const auto bad = [](std::string message) {
        return std::unexpected(Failure{"TESSERA_MOCK_SYNTAX", std::move(message), 0});
    };
    const Json::Object* members = result.as_object();
    const Json* value = result.find("value");
    const Json* error = result.find("error");
    if (members == nullptr || (value == nullptr) == (error == nullptr)) {
        return bad("a handler returns `{ value }` or `{ error: { code, message } }`");
    }
    Result out;
    for (const auto& [key, member] : *members) {
        if (key == "delayMs") {
            const auto delay = member.as_integer();
            if (!delay || *delay < 0 || *delay > 60'000) {
                return bad("`delayMs` is an integer from 0 to 60000");
            }
            out.delay_ms = static_cast<std::uint32_t>(*delay);
        } else if (key != "value" && key != "error") {
            return bad("a response has no `" + key + "` field");
        }
    }
    if (error != nullptr) {
        const Json* code = error->find("code");
        const Json* message = error->find("message");
        const auto code_text = code != nullptr ? code->as_string() : std::nullopt;
        const auto message_text = message != nullptr ? message->as_string() : std::nullopt;
        if (!code_text || !error_code(*code_text) || !message_text || message_text->size() > 1024) {
            return bad("an error is `{ code: [A-Z0-9_]{1,64}, message: at most 1 KiB }`");
        }
        out.response = Json::object({{"error", *error}});
        return out;
    }
    if (canonical_json(*value).size() > kMaxResponseBytes) {
        return std::unexpected(
            Failure{"TESSERA_MOCK_RESPONSE_TOO_LARGE", "the response is larger than 64 KiB", 0});
    }
    out.response = Json::object({{"value", *value}});
    return out;
}

std::uint32_t seed_of(std::string_view text) {
    std::uint32_t hash = 2166136261U;
    for (const char c : text) {
        hash = (hash ^ static_cast<unsigned char>(c)) * 16777619U;
    }
    return hash;
}

} // namespace

std::expected<Json, Failure> Mocks::run(Slot& slot, const Value& function,
                                        const std::string& method, const Json& args,
                                        std::uint32_t call_index, Session& session, Random& random,
                                        const Json* real) {
    auto ctx = make_object();
    ctx->set("interfaceId", Value(slot.interface));
    ctx->set("method", Value(method));
    ctx->set("callIndex", Value(static_cast<double>(call_index)));
    ctx->set("nowMs", Value(static_cast<double>(now_ms_)));
    ctx->set("random", Value(Builtin{"ctx.random"}));
    ctx->set("session", from_json(session.data));
    if (real != nullptr) {
        ctx->set("real", from_json(*real));
    }
    Interpreter& interpreter = slot.module->interpreter();
    interpreter.set_random(&random);
    interpreter.begin(kCallSteps);
    std::expected<Json, Failure> out = std::unexpected(Failure{});
    try {
        const std::array<Value, 2> passed{from_json(args), Value(ctx)};
        const Value result = interpreter.call(function, passed);
        if (auto json = to_json(result)) {
            out = std::move(*json);
        } else {
            out = std::unexpected(Failure{"TESSERA_MOCK_SYNTAX", json.error(), 0});
        }
    } catch (const Failure& failure) {
        out = std::unexpected(failure);
    }
    session.steps += interpreter.steps();
    // What the handler wrote stays even when it then threw, as in JavaScript.
    auto data = to_json(ctx->get("session"));
    if (!data || !data->is_object() || canonical_json(*data).size() > kMaxSessionBytes) {
        out = std::unexpected(
            Failure{"TESSERA_MOCK_SYNTAX", "`ctx.session` is a JSON object of at most 1 MiB", 0});
    } else {
        session.data = std::move(*data);
    }
    try {
        interpreter.end();
    } catch (const Failure& failure) {
        out = std::unexpected(failure);
    }
    interpreter.set_random(nullptr);
    return out;
}

std::optional<eval::Value> Mocks::observe(const ir::Service& service,
                                          const ir::Observable& observable,
                                          const std::optional<eval::Value>& real) {
    Slot* slot = slot_for(manifest_of(service));
    if (slot == nullptr) {
        return std::nullopt;
    }
    const Value function = slot->module->observables().get(observable.member);
    if (function.function() == nullptr) {
        return std::nullopt;
    }
    const std::string id = slot->interface + "\n" + observable.member + "\n" + observable.key;
    const services::ManifestObservable* declared =
        slot->service->find_observable(observable.member);
    // A view of the session: its writes are dropped, and its randomness is the same every time it
    // is read, so how often the screen is built changes nothing.
    Session view = sessions_[slot->interface];
    Random random{seed_of(id)};
    const Json args =
        observable.keyed ? Json::array({Json::string(observable.key)}) : Json::array();
    const Json app_value = real ? value_json(*real) : Json();
    auto result =
        run(*slot, function, observable.member, args, 0, view, random, real ? &app_value : nullptr);
    std::expected<eval::Value, std::string> value = std::unexpected(std::string());
    if (!result) {
        note(*slot, slot->module->problem(result.error()));
    } else if (const Json* member = result->find("value");
               member == nullptr || result->size() != 1) {
        note(*slot, {"TESSERA_MOCK_SYNTAX",
                     "the observable `" + observable.member + "` returns `{ value }`", 0, 0});
    } else if (canonical_json(*member).size() > kMaxResponseBytes) {
        note(*slot, {"TESSERA_MOCK_RESPONSE_TOO_LARGE",
                     "the observable `" + observable.member + "` is larger than 64 KiB", 0, 0});
    } else if (!(value = typed(*member, declared->type))) {
        note(*slot, {"TESSERA_MOCK_SYNTAX",
                     "the observable `" + observable.member + "` is not a `" + declared->type +
                         "`: " + value.error(),
                     0, 0});
    }
    if (!value) {
        value = typed(default_of(declared->type, 0), declared->type);
    }
    return value ? std::move(*value) : eval::Value::null();
}

std::optional<Mocks::Answer> Mocks::answer(const ir::Service& service, std::string_view method,
                                           const std::vector<eval::Value>& args) {
    const services::ManifestService* manifest = manifest_of(service);
    const services::ManifestMethod* declared =
        manifest != nullptr ? manifest->find_method(method) : nullptr;
    if (slots_.empty() || declared == nullptr) {
        return std::nullopt;
    }
    Slot* slot = slot_for(manifest);
    const Value function =
        slot != nullptr ? slot->module->methods().get(std::string(method)) : Value();
    Json::Array list;
    for (const eval::Value& value : args) {
        list.push_back(value_json(value));
    }
    const Json json = Json::array(std::move(list));
    const Json shown = withhold(service, method, args, json); // what the trace keeps
    if (function.function() == nullptr && settings_.app) {
        if (slot != nullptr) {
            record(slot->interface, method, Json::array(), Json(), true);
        }
        return std::nullopt; // the real service
    }
    changed_ = true;
    const auto fallback = [&]() {
        auto value = typed(default_of(declared->returns, 0), declared->returns);
        return value ? std::move(*value) : eval::Value::null();
    };
    if (function.function() == nullptr) {
        record(manifest->id, method, shown, Json(), true);
        return Answer{Json(), fallback(), 0};
    }
    const auto failed = [&](const Failure& failure, bool stop) {
        note(*slot, failure.offset != 0 ? slot->module->problem(failure)
                                        : Problem{failure.code, failure.message, 0, 0});
        slot->disabled = slot->disabled || stop;
        Json response =
            Json::object({{"error", Json::object({{"code", Json::string(failure.code)},
                                                  {"message", Json::string(failure.message)}})}});
        record(slot->interface, method, shown, response, false);
        return Answer{std::move(response), std::unexpected(failure.message), 0};
    };
    if (canonical_json(json).size() > kMaxArgsBytes) {
        note(*slot, {"TESSERA_MOCK_LIMIT", "the arguments of a call exceed 8 KiB", 0, 0});
        record(slot->interface, method, Json::array(), Json(), true);
        return Answer{Json(), fallback(), 0};
    }
    Session& session = sessions_[slot->interface];
    if (session.calls >= kMaxCalls) {
        return failed({"TESSERA_MOCK_CALL_LIMIT", "the mock reached 1000 calls this session", 0},
                      true);
    }
    ++session.calls;
    const std::uint32_t call_index = session.counts[std::string(method)]++;
    auto result =
        run(*slot, function, std::string(method), json, call_index, session, session.random);
    if (!result) {
        return failed(result.error(), result.error().code == "TESSERA_MOCK_TIMEOUT");
    }
    if (session.steps > kSessionSteps) {
        return failed({"TESSERA_MOCK_TIMEOUT", "the mock used its CPU budget of this session", 0},
                      true);
    }
    auto checked = validate(*result);
    if (!checked) {
        return failed(checked.error(), false);
    }
    Answer out{checked->response, std::unexpected(std::string()), checked->delay_ms};
    if (const Json* error = checked->response.find("error")) {
        out.result = std::unexpected(std::string(*error->find("message")->as_string()));
    } else if (declared->returns == "void") {
        out.result = eval::Value::null();
    } else if (auto value = typed(*checked->response.find("value"), declared->returns)) {
        out.result = std::move(*value);
    } else {
        return failed(
            {"TESSERA_MOCK_SYNTAX",
             "`" + std::string(method) + "` returns `" + declared->returns + "`: " + value.error(),
             0},
            false);
    }
    record(slot->interface, method, shown, checked->response, false);
    return out;
}

void Mocks::record(const std::string& interface, std::string_view method, Json args, Json response,
                   bool unmocked) {
    if (trace_stopped_) {
        return;
    }
    response = scrubbed(std::move(response), "<secret>");
    const std::size_t bytes =
        128 + interface.size() + canonical_json(args).size() + canonical_json(response).size();
    if (entries_.size() >= kMaxTraceEntries || trace_bytes_ + bytes > kMaxTraceBytes) {
        trace_stopped_ = true;
        return;
    }
    trace_bytes_ += bytes;
    entries_.push_back(
        {interface, std::string(method), std::move(args), std::move(response), now_ms_, unmocked});
}

std::optional<std::string> Mocks::call(const ir::Service& service, std::string_view method,
                                       const std::vector<eval::Value>& args) {
    // Nothing waits for this call, so `delayMs` has nothing to delay.
    const auto found = answer(service, method, args);
    if (!found) {
        return std::nullopt;
    }
    return found->result ? std::string() : found->result.error();
}

std::optional<cli::PreviewServiceReply> Mocks::request(const ir::Service& service,
                                                       std::string_view method,
                                                       const std::vector<eval::Value>& args) {
    auto found = answer(service, method, args);
    if (!found) {
        return std::nullopt;
    }
    cli::PreviewServiceReply reply{std::move(found->result), 0};
    if (found->delay_ms != 0) {
        if (pending_.size() >= kMaxPending) {
            reply.value = std::unexpected(std::string("too many calls are in flight"));
            return reply;
        }
        reply.pending = kTicket | next_ticket_++;
        pending_.emplace(reply.pending, Pending{now_ms_ + found->delay_ms, std::move(reply.value)});
        reply.value = eval::Value::null();
    }
    return reply;
}

std::optional<std::expected<eval::Value, std::string>> Mocks::poll(std::uint64_t ticket) {
    const auto found = pending_.find(ticket);
    if (found == pending_.end() || found->second.due_ms > now_ms_) {
        return std::nullopt;
    }
    std::expected<eval::Value, std::string> result = std::move(found->second.result);
    pending_.erase(found);
    changed_ = true;
    return result;
}

void Mocks::advance(std::uint64_t milliseconds) {
    if (milliseconds == 0 || slots_.empty()) {
        return;
    }
    now_ms_ += milliseconds;
    // An observable may read the time.
    changed_ = changed_ || std::ranges::any_of(slots_, [this](const Slot& slot) {
                   return active(slot) && !slot.module->observables().members.empty();
               });
}

} // namespace tessera::dev::mock
