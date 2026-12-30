// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/eval/value.hpp"
#include "tessera/compiler/ir/module.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What the program around an interpreted tree supplies. The preview has no developer C++, so by
// default every service observable reads the zero value of its type and every service call does
// nothing. A host (the dev session) may answer some of them, keeps the `useStorage` entries, and
// hears about everything that was not supplied. Installing a host also makes the build degrade:
// an expression that cannot be evaluated is reported and left empty instead of failing the tree.
namespace tessera::compiler::codegen::cli {

// The answer to an awaited service call: the value or error text, or a ticket `poll` answers.
struct PreviewServiceReply {
    std::expected<eval::Value, std::string> value;
    std::uint64_t pending = 0;
};

class PreviewHost {
public:
    PreviewHost() = default;
    PreviewHost(const PreviewHost&) = delete;
    PreviewHost& operator=(const PreviewHost&) = delete;
    virtual ~PreviewHost() = default;

    // The program that is about to be built, before any observable of it is read.
    virtual void loaded(const ir::IrModule& module) = 0;
    // The current value of `service.member`, or nullopt: the reader then gets the zero value.
    [[nodiscard]] virtual std::optional<eval::Value> observe(const ir::Service& service,
                                                             const ir::Observable& observable) = 0;
    // A fire-and-forget service call. True when it changed something the tree reads.
    virtual bool call(const ir::Service& service, std::string_view method,
                      const std::vector<eval::Value>& args) = 0;
    // An awaited service call, or nullopt: the session's `service_request` answers it.
    [[nodiscard]] virtual std::optional<PreviewServiceReply>
    request(const ir::Service& /*service*/, std::string_view /*method*/,
            const std::vector<eval::Value>& /*args*/) {
        return std::nullopt;
    }
    // The answer of a pending `request`, once; nullopt while it is still running.
    [[nodiscard]] virtual std::optional<std::expected<eval::Value, std::string>>
    poll(std::uint64_t /*ticket*/) {
        return std::nullopt;
    }
    // An event reached a `bind::` handler without a preview body: developer C++. True when the
    // host ran something for it.
    virtual bool native(std::string_view /*component*/, std::string_view /*binding*/,
                        const std::vector<eval::Value>& /*args*/) {
        return false;
    }
    // A press on an `<a href>` (`Link`, `NavLink`) that no handler stopped.
    virtual void open_link(std::string_view href) = 0;
    // An expression the build could not evaluate, in the evaluator's words.
    virtual void degraded(const std::string& message) = 0;
    // The stored text of a `useStorage` key, and the write of one.
    [[nodiscard]] virtual std::optional<std::string> stored(std::string_view key) = 0;
    virtual void store(std::string_view key, std::string text) = 0;
};

} // namespace tessera::compiler::codegen::cli
