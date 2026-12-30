// SPDX-License-Identifier: MIT

#pragma once

#include "mock/interpreter.hpp"

#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// One `*.mock.ts` file, checked and started (docs/specs/studio-mock-services-v1.md section 3).
namespace tessera::dev::mock {

struct Problem {
    std::string code;
    std::string message;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
};

// Static rejections the parser does not make: unsupported expressions and free names.
[[nodiscard]] std::vector<Failure> check_script(const jsx::ScriptModule& module);

class Module {
public:
    // The problems of a file that cannot run; there is at least one when it fails.
    [[nodiscard]] static std::expected<std::unique_ptr<Module>, std::vector<Problem>>
    load(std::string source, Random& random);

    [[nodiscard]] const std::string& interface() const noexcept {
        return interface_;
    }
    [[nodiscard]] Object& methods() noexcept {
        return *methods_;
    }
    [[nodiscard]] Object& observables() noexcept {
        return *observables_;
    }
    [[nodiscard]] Interpreter& interpreter() noexcept {
        return *interpreter_;
    }
    // `line` and `column` of a failure of this file.
    [[nodiscard]] Problem problem(const Failure& failure) const;

private:
    Module() = default;

    std::string source_;
    jsx::ScriptModule script_; // outlives the closures that point into it
    std::unique_ptr<Interpreter> interpreter_;
    std::shared_ptr<Object> methods_;
    std::shared_ptr<Object> observables_;
    std::string interface_;
};

} // namespace tessera::dev::mock
