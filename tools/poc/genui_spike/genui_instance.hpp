// SPDX-License-Identifier: MIT

#pragma once

#include "genui_compile.hpp"
#include "genui_types.hpp"
#include "scene_build.hpp"
#include "scene_layout.hpp"
#include "scene_stylesheet.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/ui/automation/snapshot.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"

#include <cstddef>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::genui_spike {

namespace cli = tessera::compiler::codegen::cli;
namespace eval = tessera::compiler::eval;
namespace ui = tessera::ui;

// The host-level stylesheet every sandbox shares (ADR-122 decision 9: compiled once, resolved once
// per viewport, never per message). Empty `sheets` is the preview's built-in sheet.
class HostStyle {
public:
    [[nodiscard]] static std::shared_ptr<const HostStyle>
    create(std::span<const cli::SheetUse> sheets, float width, float height);
    [[nodiscard]] const ui::style::CompiledStyleSheet& sheet() const {
        return *sheet_;
    }
    [[nodiscard]] float width() const noexcept {
        return width_;
    }
    [[nodiscard]] float height() const noexcept {
        return height_;
    }

private:
    HostStyle() = default;
    cli::PreparedPreviewSheets prepared_;
    std::optional<ui::style::CompiledStyleSheet> sheet_;
    float width_ = 0.0f;
    float height_ = 0.0f;
};

class Instance;

// What the host installs to model services (ADR-122 decision 5). `on_call` is the evaluator's
// `callService` sink, `sync` runs at a frame boundary and may publish plain values into the
// instance.
class ServiceChannel {
public:
    virtual ~ServiceChannel() = default;
    virtual void on_call(Instance& instance, const std::string& target, const std::string& method,
                         const std::vector<eval::Value>& args) = 0;
    virtual void sync(Instance& instance) = 0;
};

// The state of one instance: the root scope and the scopes of the component instances (tessera-ui
// components keep their own cells). It is the state cache's value (ADR-122 decision 9).
struct State {
    eval::Scope scope;
    cli::InstanceScopes instances;

    [[nodiscard]] std::size_t bytes() const;
    [[nodiscard]] bool operator==(const State& other) const;
};

[[nodiscard]] std::size_t value_bytes(const eval::Value& value);

struct ClickResult {
    bool found = false;
    std::vector<std::string> ran;
    std::vector<std::string> unrun;
    std::optional<Diagnostic> error;
};

// One live sandbox: a scope, a scene tree built from the shared IR, and the handlers that mutate
// the scope. Single-threaded, like every scene object. The tree is replaced whole on a rebuild and
// is kept on failure.
class Instance {
public:
    struct Options {
        SandboxLimits limits;
        Clock clock;
        ServiceChannel* channel = nullptr;
    };
    Instance(std::shared_ptr<const CompiledUnit> unit, std::shared_ptr<const HostStyle> style,
             Options options);
    ~Instance();
    Instance(const Instance&) = delete;
    Instance& operator=(const Instance&) = delete;

    // Builds (or rebuilds) the tree from the current scope. A failure keeps the previous tree.
    [[nodiscard]] std::optional<Diagnostic> build();
    // Rebuilds only when a published value or a handler changed the scope.
    [[nodiscard]] std::optional<Diagnostic> flush();

    // The service channel (ADR-122 decision 5): a plain value stored under its reference id
    // (`obs::orders`) at a frame boundary. True when it differs from what the scope holds.
    bool publish(const std::string& id, eval::Value value);
    [[nodiscard]] const eval::Scope& scope() const noexcept {
        return scope_;
    }
    [[nodiscard]] const compiler::ir::Component& component() const {
        return unit_->selected();
    }

    // The state cache: copy out, and put back before the first build of a woken instance.
    [[nodiscard]] State capture() const;
    void restore(const State& state);

    // Runs the `onClick` handlers of the nth node named or reading `label` (the scripted click of
    // the parity runner: no hit test). Rebuilds when state changed.
    [[nodiscard]] ClickResult click(std::string_view label, std::size_t nth = 0);

    [[nodiscard]] bool built() const noexcept {
        return root_ != nullptr;
    }
    [[nodiscard]] const ui::Node& root() const {
        return *root_;
    }
    [[nodiscard]] ui::automation::UiSnapshot snapshot() const;
    [[nodiscard]] std::string snapshot_json() const;
    [[nodiscard]] std::size_t node_count() const noexcept {
        return nodes_;
    }
    [[nodiscard]] std::size_t rebuilds() const noexcept {
        return rebuilds_;
    }
    // sizeof the nodes plus the evaluated metadata strings: an estimate of the scene's own bytes.
    [[nodiscard]] std::size_t scene_bytes_estimate() const;
    [[nodiscard]] const StageTimes& times() const noexcept {
        return times_;
    }
    [[nodiscard]] const std::shared_ptr<const CompiledUnit>& unit() const noexcept {
        return unit_;
    }

private:
    struct CallContext;
    [[nodiscard]] bool run_actions(std::size_t frame,
                                   const std::vector<compiler::ir::Action>& actions,
                                   eval::Scope* scope = nullptr);
    static void on_prop_call(void* context, const std::string& target, bool has_payload);
    static void on_prop_payload(void* context, const std::string& target,
                                const eval::Value& payload);
    static void on_service_call(void* context, const std::string& target, const std::string& method,
                                const std::vector<eval::Value>& args);

    std::shared_ptr<const CompiledUnit> unit_;
    std::shared_ptr<const HostStyle> style_;
    Options options_;
    eval::Scope scope_;
    cli::InstanceScopes instances_;
    eval::Evaluator evaluator_;
    std::unique_ptr<ui::Node> root_;
    std::deque<std::string> strings_;
    std::vector<cli::SceneInstanceFrame> frames_;
    std::vector<cli::SceneBuildResult::SceneEventHandler> handlers_;
    std::size_t nodes_ = 0;
    std::size_t rebuilds_ = 0;
    bool dirty_ = false;
    StageTimes times_;
    CallContext* active_call_ = nullptr;
    // The payload of the `callProp` in flight (the evaluator reports it just before the call).
    std::optional<eval::Value> payload_;
    std::vector<std::string> ran_;
    std::vector<std::string> unrun_;
};

} // namespace tessera::genui_spike
