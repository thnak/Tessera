// SPDX-License-Identifier: MIT

#pragma once

#include "mock/value.hpp"
#include "tessera/compiler/jsx/script.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Runs one mock script over the front end's AST. Pure and bounded: no clock, no I/O, no global the
// script did not get, and every evaluation is charged to a step budget, so a runaway handler is a
// named error and the same run gives the same answer on every machine.
namespace tessera::dev::mock {

namespace jsx = tessera::compiler::jsx;

// Why a script stopped. `offset` is a byte offset into the module's source.
struct Failure {
    std::string code;
    std::string message;
    std::uint32_t offset = 0;
};

// The seeded PRNG of `ctx.random()` and `Math.random()` (mulberry32, as the studio's sandbox).
struct Random {
    std::uint32_t state = 1;
    [[nodiscard]] double next();
};

struct Binding {
    Value value;
    bool assignable = false;
};

struct Scope {
    std::map<std::string, Binding, std::less<>> names;
    std::shared_ptr<Scope> parent;
};

class Interpreter {
public:
    static constexpr std::size_t kMaxItems = 100'000;
    static constexpr std::size_t kMaxText = 1024 * 1024;
    static constexpr std::size_t kMaxCallDepth = 64;

    Interpreter();
    ~Interpreter(); // breaks the module's closure cycles
    Interpreter(const Interpreter&) = delete;
    Interpreter& operator=(const Interpreter&) = delete;

    // Starts one entry into the script with `budget` steps.
    void begin(std::size_t budget);
    [[nodiscard]] std::size_t steps() const noexcept {
        return steps_;
    }
    void set_random(Random* random) noexcept {
        random_ = random;
    }

    // Each throws `Failure`.
    [[nodiscard]] Value run_module(const jsx::ScriptModule& module);
    [[nodiscard]] Value call(const Value& function, std::span<const Value> args);
    // Drops the locals of the finished entry, and refuses a function the module kept from it.
    void end();

private:
    enum class Flow : std::uint8_t { Next, Break, Continue, Return };
    struct Completion {
        Flow flow = Flow::Next;
        Value value;
    };
    using Env = std::shared_ptr<Scope>;

    [[noreturn]] void fail(const jsx::Expr& at, std::string message) const;
    void charge(const jsx::Expr& at, std::size_t steps = 1);
    [[nodiscard]] Env child(const Env& parent);
    [[nodiscard]] Value text_value(const jsx::Expr& at, std::string text);

    // interpreter.cpp
    Value eval(const jsx::Expr& expr, const Env& env);
    Completion statement(const jsx::Expr& expr, const Env& env);
    Completion block(std::span<const jsx::ExprPtr> statements, const Env& env);
    Completion for_of(const jsx::Expr& expr, const Env& env);
    Completion loop(const jsx::Expr& expr, const Env& env);
    Completion try_statement(const jsx::Expr& expr, const Env& env);
    Value unary(const jsx::Expr& expr, const Env& env);
    Value binary(const jsx::Expr& expr, const Env& env);
    Value arithmetic(const jsx::Expr& at, std::string_view op, const Value& left,
                     const Value& right);
    Value assign(const jsx::Expr& target, const Value& value, const Env& env);
    Value object_literal(const jsx::Expr& expr, const Env& env);
    Value identifier(const jsx::Expr& expr, const Env& env);
    Value invoke(const jsx::Expr& at, const Value& function, std::span<const Value> args);
    std::string key_of(const jsx::Expr& at, const Value& value);
    double to_number(const jsx::Expr& at, const Value& value);
    std::string to_text(const jsx::Expr& at, const Value& value);
    Value bind_path(const jsx::Expr& at, Value value, const std::vector<jsx::PatternStep>& path);

    // builtins.cpp: members and methods of the values, and the global functions.
    Value member(const jsx::Expr& at, const Value& object, const std::string& name);
    Value method(const jsx::Expr& at, const Value& object, const std::string& name,
                 std::span<const Value> args);
    Value array_method(const jsx::Expr& at, const std::shared_ptr<Array>& array,
                       const std::string& name, std::span<const Value> args);
    Value string_method(const jsx::Expr& at, const std::string& text, const std::string& name,
                        std::span<const Value> args);
    Value builtin(const jsx::Expr& at, const std::string& name, std::span<const Value> args);

    Env globals_;
    Env module_;
    std::vector<std::weak_ptr<Scope>> locals_;
    Random* random_ = nullptr;
    std::size_t budget_ = 0;
    std::size_t steps_ = 0;
    std::size_t depth_ = 0;
    bool loading_ = false;
};

// The global names a script may use (check.cpp refuses every other free name).
[[nodiscard]] bool is_mock_global(std::string_view name) noexcept;

} // namespace tessera::dev::mock
