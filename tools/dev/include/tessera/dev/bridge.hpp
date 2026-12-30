// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/compiler/eval/value.hpp"
#include "tessera/runtime/task.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

// The typed edge between the interpreter's values and an app's C++ services. `tessera_dev_bridge`
// writes one registration per service of `ui/services.json` and per store against this header;
// nothing here is written by hand. C++ types are deduced, so the generated code names none.
namespace tessera::dev::bridge {

using Value = compiler::eval::Value;
using Args = std::vector<Value>;

// --- C++ -> Value -----------------------------------------------------------------------------
inline constexpr auto to_bool = [](const auto& v) { return Value::of_bool(static_cast<bool>(v)); };
inline constexpr auto to_int = [](const auto& v) {
    return Value::of_int(static_cast<std::int32_t>(v));
};
inline constexpr auto to_float = [](const auto& v) {
    return Value::of_float(static_cast<double>(v));
};
inline constexpr auto to_string = [](const auto& v) {
    return Value::of_string(std::string(std::string_view(v)));
};

template<class Item> auto to_list(Item item) {
    return [item](const auto& values) {
        compiler::eval::List out;
        out.reserve(values.size());
        for (const auto& value : values) {
            out.push_back(item(value));
        }
        return Value::of_list(std::move(out));
    };
}
template<class Item> auto to_optional(Item item) {
    return [item](const auto& value) { return value ? item(*value) : Value::null(); };
}
template<class Item> auto to_map(Item item) { // `ui::StringMap`
    return [item](const auto& values) {
        compiler::eval::MapValue out;
        for (const std::string& key : values.keys()) {
            out.entries.emplace_back(key, item(values.get(key)));
        }
        return Value::of_map(std::move(out));
    };
}

// --- Value -> C++ -----------------------------------------------------------------------------
// A value of another type leaves `out` at its zero value.
inline constexpr auto from_bool = [](const Value& v, auto& out) {
    if (const bool* b = v.as_bool()) {
        out = *b;
    }
};
inline constexpr auto from_number = [](const Value& v, auto& out) {
    if (v.is_number()) {
        out = static_cast<std::remove_reference_t<decltype(out)>>(v.number());
    }
};
inline constexpr auto from_string = [](const Value& v, auto& out) {
    if (const std::string* s = v.as_string()) {
        out = *s;
    }
};

template<class Item> auto from_list(Item item) {
    return [item](const Value& v, auto& out) {
        const compiler::eval::List* list = v.as_list();
        if (list == nullptr) {
            return;
        }
        out.clear();
        for (const Value& element : *list) {
            typename std::remove_reference_t<decltype(out)>::value_type next{};
            item(element, next);
            out.push_back(std::move(next));
        }
    };
}
template<class Item> auto from_optional(Item item) {
    return [item](const Value& v, auto& out) {
        if (v.is_null()) {
            out.reset();
            return;
        }
        typename std::remove_reference_t<decltype(out)>::value_type next{};
        item(v, next);
        out = std::move(next);
    };
}
template<class Item> auto from_map(Item item) {
    return [item](const Value& v, auto& out) {
        const compiler::eval::MapValue* map = v.as_map();
        if (map == nullptr) {
            return;
        }
        for (const auto& [key, element] : map->entries) {
            std::remove_cvref_t<decltype(out.get(key))> next{};
            item(element, next);
            out = out.with(key, std::move(next));
        }
    };
}
inline void from_field(const Value& record, std::string_view name, auto& out, const auto& from) {
    if (const compiler::eval::Record* held = record.as_record()) {
        if (const Value* field = held->find(name)) {
            from(*field, out);
        }
    }
}

// --- Registration -----------------------------------------------------------------------------
// One subscription per observable the program has read; `take()` is true once after any changed.
class Watches {
public:
    template<class T> void add(appfw::Observable<T>& observable) {
        auto& held = held_[&observable];
        if (held != nullptr) {
            return;
        }
        held = std::make_shared<typename appfw::Observable<T>::Subscription>(observable.subscribe(
            [](void* context, const T&) { static_cast<Watches*>(context)->changed_ = true; },
            this));
    }
    [[nodiscard]] bool take() noexcept {
        return std::exchange(changed_, false);
    }
    void clear() {
        held_.clear();
    }

private:
    std::map<const void*, std::shared_ptr<void>> held_;
    bool changed_ = false;
};

// A call in flight: the driving coroutine fills `result` when the service's task ends.
struct Pending {
    std::optional<std::expected<Value, std::string>> result;
    runtime::Task<void> driver;
};

struct Reply {
    std::expected<Value, std::string> value = Value::null();
    std::shared_ptr<Pending> pending; // set for an async method: `value` is not it
};

namespace detail {

// Storage for one decoded argument: a view parameter needs an owner for the length of the call.
template<class P>
using Held = std::conditional_t<std::is_same_v<std::remove_cvref_t<P>, std::string_view>,
                                std::string, std::remove_cvref_t<P>>;

template<class T> struct is_expected : std::false_type {};
template<class T, class E> struct is_expected<std::expected<T, E>> : std::true_type {};

template<class R, class Encode>
std::expected<Value, std::string> answer(const R& result, const Encode& encode) {
    if constexpr (is_expected<R>::value) {
        if (!result) {
            if constexpr (requires { result.error().message; }) {
                return std::unexpected(std::string(result.error().message));
            } else {
                return std::unexpected(std::string("the service returned an error"));
            }
        }
        if constexpr (std::is_void_v<typename R::value_type>) {
            return Value::null();
        } else {
            return encode(*result);
        }
    } else {
        return encode(result);
    }
}

template<class T, class Encode>
runtime::Task<void> drive(runtime::TaskContext /*context*/, runtime::Task<T> task,
                          std::weak_ptr<Pending> slot, Encode encode) {
    std::expected<Value, std::string> result = Value::null();
    try {
        if constexpr (std::is_void_v<T>) {
            co_await std::move(task);
        } else {
            result = answer(co_await std::move(task), encode);
        }
    } catch (const std::exception& error) {
        result = std::unexpected(std::string(error.what()));
    }
    if (const auto pending = slot.lock()) {
        pending->result = std::move(result);
    }
}

template<class Tuple, class Decoders, std::size_t... I>
void decode_all(Tuple& values, const Args& args, const Decoders& decoders,
                std::index_sequence<I...>) {
    ((I < args.size() ? std::get<I>(decoders)(args[I], std::get<I>(values)) : void()), ...);
}

} // namespace detail

class Registry {
public:
    using Read = std::function<std::optional<Value>(const appfw::ServiceContext&, std::string_view,
                                                    Watches&)>;
    using Call = std::function<std::optional<Reply>(const appfw::ServiceContext&, const Args&,
                                                    const runtime::TaskContext&)>;

    // `type` is the C++ type the program names the service by; `get(service, key)` returns the
    // `Observable`.
    template<class S, class Get, class Encode>
    void observable(const std::string& type, const std::string& name, Get get, Encode encode) {
        reads_[type + "." + name] = [get, encode](const appfw::ServiceContext& context,
                                                  std::string_view key,
                                                  Watches& watches) -> std::optional<Value> {
            S* const service = context.find<S>();
            if (service == nullptr) {
                return std::nullopt;
            }
            auto& observed = get(*service, key);
            watches.add(observed);
            return encode(observed.get());
        };
    }

    template<class S, class C, class R, class... P, class Encode, class... Decode>
    void method(const std::string& type, const std::string& name, R (C::*function)(P...),
                Encode encode, Decode... decoders) {
        add_method<S, R, P...>(type, name, function, encode, decoders...);
    }
    template<class S, class C, class R, class... P, class Encode, class... Decode>
    void method(const std::string& type, const std::string& name, R (C::*function)(P...) const,
                Encode encode, Decode... decoders) {
        add_method<S, R, P...>(type, name, function, encode, decoders...);
    }

    // An `async` manifest method: `Task<T> name(TaskContext, ...)`.
    template<class S, class C, class T, class... P, class Encode, class... Decode>
    void async_method(const std::string& type, const std::string& name,
                      runtime::Task<T> (C::*function)(runtime::TaskContext, P...), Encode encode,
                      Decode... decoders) {
        static_assert(sizeof...(P) == sizeof...(Decode));
        calls_[type + "." + name] =
            [function, encode, decoders = std::make_tuple(decoders...)](
                const appfw::ServiceContext& context, const Args& args,
                const runtime::TaskContext& task_context) -> std::optional<Reply> {
            S* const service = context.find<S>();
            if (service == nullptr) {
                return std::nullopt;
            }
            std::tuple<detail::Held<P>...> values{};
            detail::decode_all(values, args, decoders, std::index_sequence_for<P...>{});
            Reply reply;
            try {
                auto task = std::apply(
                    [&](auto&... value) { return (service->*function)(task_context, value...); },
                    values);
                reply.pending = std::make_shared<Pending>();
                reply.pending->driver =
                    detail::drive<T>(task_context, std::move(task), reply.pending, encode);
                if (!reply.pending->driver.start()) {
                    reply.value = std::unexpected(std::string("the call could not be queued"));
                    reply.pending.reset();
                }
            } catch (const std::exception& error) {
                reply.value = std::unexpected(std::string(error.what()));
                reply.pending.reset();
            }
            return reply;
        };
    }

    [[nodiscard]] const Read* find_read(const std::string& member) const {
        const auto found = reads_.find(member);
        return found == reads_.end() ? nullptr : &found->second;
    }
    [[nodiscard]] const Call* find_call(const std::string& member) const {
        const auto found = calls_.find(member);
        return found == calls_.end() ? nullptr : &found->second;
    }

private:
    template<class S, class R, class... P, class Function, class Encode, class... Decode>
    void add_method(const std::string& type, const std::string& name, Function function,
                    Encode encode, Decode... decoders) {
        static_assert(sizeof...(P) == sizeof...(Decode));
        calls_[type + "." + name] = [function, encode, decoders = std::make_tuple(decoders...)](
                                        const appfw::ServiceContext& context, const Args& args,
                                        const runtime::TaskContext&) -> std::optional<Reply> {
            S* const service = context.find<S>();
            if (service == nullptr) {
                return std::nullopt;
            }
            std::tuple<detail::Held<P>...> values{};
            detail::decode_all(values, args, decoders, std::index_sequence_for<P...>{});
            const auto invoke = [&](auto&... value) -> decltype(auto) {
                return (service->*function)(value...);
            };
            Reply reply;
            try {
                if constexpr (std::is_void_v<R>) {
                    static_cast<void>(encode); // a void call has no answer to encode
                    std::apply(invoke, values);
                } else {
                    reply.value = detail::answer(std::apply(invoke, values), encode);
                }
            } catch (const std::exception& error) {
                reply.value = std::unexpected(std::string(error.what()));
            }
            return reply;
        };
    }

    std::map<std::string, Read> reads_;
    std::map<std::string, Call> calls_;
};

// The function `tessera_dev_bridge` writes.
using Register = void (*)(Registry& registry);

} // namespace tessera::dev::bridge
