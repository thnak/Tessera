// SPDX-License-Identifier: MIT

#pragma once

#include "mock/module.hpp"
#include "scene_host.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/ir/secret_state.hpp"
#include "tessera/compiler/services/manifest_types.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// The project's mock services inside a dev session: the `*.mock.ts` files, their binding to the
// service manifest, the calls and observables they serve, the sessions they keep and the trace
// (docs/specs/studio-mock-services-v1.md; docs/guides/dev-tool.md, "Mock services").
namespace tessera::dev::mock {

namespace cli = tessera::compiler::codegen::cli;
namespace eval = tessera::compiler::eval;
namespace ir = tessera::compiler::ir;
namespace services = tessera::compiler::services;
using Json = tessera::harness::JsonValue;

struct Settings {
    std::filesystem::path project;
    bool enabled = true;
    // The app's dev binary has real services: a mock then answers only the interfaces named in
    // `overrides`, and every member it lacks stays real C++.
    bool app = false;
    std::set<std::string> overrides;
};

struct Diagnostic {
    std::string severity;
    std::string code;
    std::string message;
};

class Mocks {
public:
    // Tickets of delayed replies carry this bit, so they never meet the app's own.
    static constexpr std::uint64_t kTicket = std::uint64_t{1} << 62U;

    void configure(Settings settings);
    // Reads the files again. A file that did not change keeps its module; sessions always stay.
    void load();
    // The record types a response is checked against, and which arguments are secret.
    void loaded(const ir::IrModule& module) {
        types_ = module.types;
        secrets_ = ir::annotate_secrets(module);
    }
    // What a secure field fills (ADR-164, mocks_secrets.cpp). The trace and the saved state leave
    // those values out.
    [[nodiscard]] const ir::SecretReport& secrets() const noexcept {
        return secrets_;
    }
    // Remembers the secret arguments of a call, and returns `args` with them replaced.
    Json withhold(const ir::Service& service, std::string_view method,
                  const std::vector<eval::Value>& args, Json json);
    // True when `text` holds a remembered secret.
    [[nodiscard]] bool holds_secret(std::string_view text) const;

    // Each is nullopt when no mock answers it, so the app (or the default) does. `real` is the
    // app's own value of the observable, which the mock reads as `ctx.real`.
    [[nodiscard]] std::optional<eval::Value> observe(const ir::Service& service,
                                                     const ir::Observable& observable,
                                                     const std::optional<eval::Value>& real);
    // Takes a fire-and-forget call: the error text of its answer, or empty when it succeeded.
    [[nodiscard]] std::optional<std::string>
    call(const ir::Service& service, std::string_view method, const std::vector<eval::Value>& args);
    [[nodiscard]] std::optional<cli::PreviewServiceReply>
    request(const ir::Service& service, std::string_view method,
            const std::vector<eval::Value>& args);
    [[nodiscard]] std::optional<std::expected<eval::Value, std::string>> poll(std::uint64_t ticket);

    // Moves the mock clock (`ctx.nowMs`) and lets delayed replies come due.
    void advance(std::uint64_t milliseconds);
    // True once after something an observable reads may have changed.
    [[nodiscard]] bool take_changed() noexcept {
        return std::exchange(changed_, false);
    }
    [[nodiscard]] bool busy() const noexcept {
        return !pending_.empty();
    }
    [[nodiscard]] bool present() const noexcept {
        return !slots_.empty();
    }

    // Forgets sessions, counters, the trace and pending replies, and starts the modules again.
    void reset();
    [[nodiscard]] Json state() const;
    void restore(const Json& state);
    [[nodiscard]] Json list() const;
    [[nodiscard]] Json trace() const;
    [[nodiscard]] std::vector<Diagnostic> diagnostics() const;

private:
    struct Session {
        Json data = Json::object();
        std::map<std::string, std::uint32_t> counts;
        std::uint32_t calls = 0;
        std::uint64_t steps = 0;
        Random random;
    };
    struct Slot {
        std::string path;
        std::string sha256;
        std::uint32_t version = 1;
        std::unique_ptr<Module> module;
        std::string interface;
        std::string status = "error"; // bound, unbound or error
        std::string reason;
        const services::ManifestService* service = nullptr;
        std::vector<Problem> problems; // of the file and of the calls it served
        bool disabled = false;
    };
    struct Pending {
        std::uint64_t due_ms = 0;
        std::expected<eval::Value, std::string> result;
    };
    struct Entry {
        std::string interface;
        std::string method;
        Json args;
        Json response; // null when unmocked
        std::uint64_t time_ms = 0;
        bool unmocked = false;
    };
    // One validated `MockResult`.
    struct Answer {
        Json response;
        std::expected<eval::Value, std::string> result;
        std::uint32_t delay_ms = 0;
    };

    // mocks.cpp
    void read_files();
    void bind();
    void start(Slot& slot, std::string text);
    [[nodiscard]] const services::ManifestService* manifest_of(const ir::Service& service) const;
    [[nodiscard]] Slot* slot_for(const services::ManifestService* service);
    [[nodiscard]] bool active(const Slot& slot) const;
    void note(Slot& slot, Problem problem);
    // mocks_call.cpp
    [[nodiscard]] std::expected<Json, Failure> run(Slot& slot, const Value& function,
                                                   const std::string& method, const Json& args,
                                                   std::uint32_t call_index, Session& session,
                                                   Random& random, const Json* real = nullptr);
    // The answer of a call a mock takes or must record; nullopt when the app answers it.
    [[nodiscard]] std::optional<Answer> answer(const ir::Service& service, std::string_view method,
                                               const std::vector<eval::Value>& args);
    void record(const std::string& interface, std::string_view method, Json args, Json response,
                bool unmocked);
    // mocks_types.cpp
    [[nodiscard]] std::expected<eval::Value, std::string> typed(const Json& json,
                                                                const std::string& type) const;
    [[nodiscard]] Json default_of(std::string_view type, int depth) const;

    // `json` with every string that holds a remembered secret replaced by `with`.
    [[nodiscard]] Json scrubbed(Json json, std::string_view with) const;

    Settings settings_;
    ir::SecretReport secrets_;
    std::vector<std::string> secret_values_; // seen as secret arguments, bounded
    std::optional<services::ServicesManifest> manifest_;
    std::vector<Diagnostic> file_problems_; // limits, paths, the manifest
    std::vector<Slot> slots_;
    std::map<std::string, std::pair<std::string, std::uint32_t>> versions_; // path: digest, count
    std::map<std::string, Session> sessions_;                               // by interface id
    std::vector<ir::RecordType> types_;
    std::map<std::uint64_t, Pending> pending_;
    std::uint64_t next_ticket_ = 1;
    std::vector<Entry> entries_;
    std::size_t trace_bytes_ = 0;
    bool trace_stopped_ = false;
    std::uint64_t now_ms_ = 0;
    bool changed_ = false;
};

[[nodiscard]] Json value_json(const eval::Value& value);

} // namespace tessera::dev::mock
