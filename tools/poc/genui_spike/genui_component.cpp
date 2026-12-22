// SPDX-License-Identifier: MIT

// The app-facing `GenUi` component (ADR-122, issue #1566): one sandbox instance, a stable host node
// the app's scene owns, and the scheduler/input plumbing that makes a source the app received at
// run time a live subtree. The pipeline is the spike's (`genui_compile.*`, `genui_instance.*`), not
// a second copy of it; this file is the host-side seam only.
//
// The host node is an accessible group named by `Options::label` and a polite live region, so a
// screen reader announces each accepted update. A rejected source is a diagnostic and leaves the
// previous subtree untouched.

#include "genui_compile.hpp"
#include "genui_instance.hpp"
#include "genui_types.hpp"
#include "tessera/genui/component.hpp"
#include "tessera/ui/scene/event.hpp"

#include <algorithm>
#include <deque>
#include <string>
#include <utility>
#include <vector>

namespace tessera::genui {
namespace {

namespace gs = tessera::genui_spike;
namespace ui = tessera::ui;
namespace eval = tessera::compiler::eval;

// A base used when the host never sets `node_id_base_`. It is far from the app's low ids and leaves
// room for the largest build the sandbox allows.
constexpr ui::NodeId kPrivateNodeBase = 0x0000'0001'0000'0000ull;

Diagnostic from_spike(const gs::Diagnostic& diagnostic) {
    return Diagnostic{diagnostic.code, diagnostic.stage, diagnostic.detail};
}

gs::SandboxLimits to_spike(const Limits& limits) {
    gs::SandboxLimits out;
    out.max_source_bytes = limits.max_source_bytes;
    out.max_tokens = limits.max_tokens;
    out.max_nesting_depth = limits.max_nesting_depth;
    out.max_components = limits.max_components;
    out.max_scene_nodes = limits.max_scene_nodes;
    out.max_scene_depth = limits.max_scene_depth;
    out.max_value_bytes = limits.max_value_bytes;
    out.max_handler_steps = limits.max_handler_steps;
    out.max_handler_depth = limits.max_handler_depth;
    out.max_effect_runs = limits.max_effect_runs;
    out.max_unit_files = limits.max_unit_files;
    out.max_unit_graph_bytes = limits.max_unit_graph_bytes;
    out.max_stylesheet_bytes = limits.max_stylesheet_bytes;
    out.max_stage_ns = limits.max_stage_ns;
    return out;
}

ui::Node* find_automation_id(ui::Node& node, std::uint64_t id) {
    if (node.automation_id() == id) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_automation_id(*child, id)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

struct GenUi::Impl {
    struct QueuedAction {
        std::string name;
        eval::Value payload;
    };
    struct ClickSlot {
        Impl* owner = nullptr;
        std::uint64_t automation_id = 0;
    };

    explicit Impl(Options value)
        : options(std::move(value)) {
        style = gs::HostStyle::create({}, 320.0f, 240.0f);
        // A source tree build stages the package TSX so the trusted profile can lower it (the
        // untrusted profile never reads it: its imports resolve through the compiled registry).
        // An installed app has no source tree, which is the empty set the registry path expects.
#ifdef TESSERA_GENUI_PACKAGE_DIR
        package = gs::PackageSources::from_directory(TESSERA_GENUI_PACKAGE_DIR);
#endif
    }

    [[nodiscard]] ui::NodeId host_id() const noexcept {
        return node_id_base != 0 ? node_id_base : kPrivateNodeBase;
    }
    [[nodiscard]] std::uint64_t first_node_id() const noexcept {
        return static_cast<std::uint64_t>(host_id()) + 1;
    }

    gs::CompileOptions compile_options() const {
        gs::CompileOptions out;
        out.limits = to_spike(options.limits);
        out.policy.modules = options.modules;
        out.policy.allow_package = true;
        out.policy.components = options.allow_components;
        out.profile = options.profile == Profile::Trusted ? gs::TrustProfile::Trusted
                                                          : gs::TrustProfile::Untrusted;
        out.salt = "genui-" + std::to_string(host_id());
        out.clock = options.clock;
        return out;
    }

    gs::Instance::Options instance_options() {
        gs::Instance::Options out;
        out.limits = to_spike(options.limits);
        out.clock = options.clock;
        out.first_node_id = first_node_id();
        out.max_scene_depth = options.limits.max_scene_depth;
        out.host_action = [this](std::string_view name, const eval::Value& payload) {
            actions.push_back(QueuedAction{std::string(name), payload});
            ticket.schedule();
        };
        return out;
    }

    bool check_rate() {
        if (options.max_updates_per_second == 0 || !options.clock) {
            return true;
        }
        const std::uint64_t now = options.clock();
        constexpr std::uint64_t kSecond = 1'000'000'000ull;
        if (window_start_ns == 0 || now - window_start_ns >= kSecond) {
            window_start_ns = now;
            window_updates = 0;
        }
        if (window_updates >= options.max_updates_per_second) {
            error = Diagnostic{"GENUI_LIMIT_UPDATE_RATE", "limits",
                               std::to_string(window_updates) +
                                   " updates already accepted this second (limit " +
                                   std::to_string(options.max_updates_per_second) + ")"};
            return false;
        }
        ++window_updates;
        return true;
    }

    // Compiles and builds `text` into a candidate, then commits it. On any failure the previous
    // instance (and therefore the previous tree) stays.
    bool apply_source(std::string_view text) {
        if (!label_ok) {
            error = Diagnostic{"GENUI_LABEL", "policy",
                               "a GenUi needs a non-empty accessible label (ADR-122 decision 3)"};
            return false;
        }
        if (text.empty()) {
            instance.reset();
            unit.reset();
            source.clear();
            if (host != nullptr) {
                while (!host->children().empty()) {
                    (void)host->remove_child(*host->children().front());
                }
            }
            error.reset();
            ++revision;
            return true;
        }
        if (instance != nullptr && text == source) {
            return true;
        }
        if (!check_rate()) {
            return false;
        }
        auto compiled = gs::compile(text, package, compile_options());
        if (!compiled) {
            error = from_spike(compiled.error());
            return false;
        }
        auto candidate = std::make_unique<gs::Instance>(*compiled, style, instance_options());
        if (auto failed = candidate->build()) {
            error = from_spike(*failed);
            return false;
        }
        unit = *compiled;
        instance = std::move(candidate);
        built_base = first_node_id();
        source.assign(text);
        error.reset();
        ++revision;
        if (host != nullptr) {
            instance->mount_into(*host);
            bind_clicks();
        }
        return true;
    }

    // Takes this component's click bindings off the live tree. A press that rebuilt nothing (a
    // handler over its budget, a rejected rebuild) keeps the old nodes, whose bindings still point
    // at `slots`: freeing the slots first would leave them dangling, and binding again would make
    // one click count twice. The nodes are found by id, never through a kept pointer, because a
    // rebuild destroys them.
    void unbind_clicks() {
        if (host != nullptr) {
            for (ClickSlot& slot : slots) {
                if (ui::Node* node = find_automation_id(*host, slot.automation_id)) {
                    (void)node->unbind_event(ui::EventType::Click, &slot);
                }
            }
        }
        slots.clear();
    }

    void bind_clicks() {
        unbind_clicks();
        if (instance == nullptr || host == nullptr) {
            return;
        }
        for (const auto& handler : instance->handlers()) {
            if (handler.event != "onClick") {
                continue;
            }
            ui::Node* node = find_automation_id(*host, handler.automation_id);
            if (node == nullptr) {
                continue;
            }
            slots.push_back(ClickSlot{this, handler.automation_id});
            (void)node->bind_event(ui::EventType::Click, &Impl::on_click, &slots.back());
        }
    }

    static void on_click(void* context, const ui::Event& event) {
        auto* slot = static_cast<ClickSlot*>(context);
        if (slot == nullptr || slot->owner == nullptr || event.type != ui::EventType::Click) {
            return;
        }
        slot->owner->presses.push_back(slot->automation_id);
        slot->owner->ticket.schedule();
    }

    void deliver_actions() {
        while (!actions.empty()) {
            QueuedAction action = std::move(actions.front());
            actions.pop_front();
            if (options.on_action) {
                options.on_action(action.name, action.payload);
            }
        }
    }

    // One scheduler tick: the handler a click reached, then the rebuild it caused, then the host
    // callbacks the rebuild raised. `on_action` may call `set_source`; that is deferred to the end
    // so the evaluator and this instance are never replaced mid-callback.
    void tick() {
        if (updating) {
            return;
        }
        updating = true;
        if (!presses.empty()) {
            std::vector<std::uint64_t> ids;
            ids.swap(presses);
            for (std::uint64_t id : ids) {
                if (instance == nullptr) {
                    break;
                }
                const gs::ClickResult result = instance->press(id);
                if (result.error) {
                    error = from_spike(*result.error);
                }
            }
        }
        if (instance != nullptr) {
            if (auto failed = instance->flush()) {
                error = from_spike(*failed);
            }
        }
        // After the flush: it can replace the nodes too.
        bind_clicks();
        deliver_actions();
        if (pending_source) {
            std::string next = std::move(*pending_source);
            pending_source.reset();
            (void)apply_source(next);
        }
        updating = false;
    }

    Options options;
    std::shared_ptr<const gs::HostStyle> style;
    gs::PackageSources package;
    std::shared_ptr<const gs::CompiledUnit> unit;
    std::unique_ptr<gs::Instance> instance;
    std::string source;
    std::optional<Diagnostic> error;
    std::size_t revision = 0;
    // The host node: owned until `build()` hands it to the app, borrowed afterwards.
    std::unique_ptr<ui::Node> owned_host;
    ui::Node* host = nullptr;
    // The app node the host was added under; the component removes it on destruction so no scene
    // binding outlives the click slots it points at.
    ui::Node* parent = nullptr;
    ui::NodeId node_id_base = 0;
    std::uint64_t built_base = 0;
    bool label_ok = false;
    bool mounted = false;
    bool updating = false;
    std::optional<std::string> pending_source;
    std::deque<QueuedAction> actions;
    std::vector<std::uint64_t> presses;
    std::deque<ClickSlot> slots;
    ui::UpdateTicket ticket;
    ui::UpdateScheduler* scheduler = nullptr;
    std::uint64_t window_start_ns = 0;
    std::uint32_t window_updates = 0;
};

GenUi::GenUi(Options options)
    : impl_(std::make_unique<Impl>(std::move(options))) {
    impl_->label_ok = !impl_->options.label.empty();
    if (!impl_->label_ok) {
        impl_->error = Diagnostic{"GENUI_LABEL", "policy",
                                  "a GenUi needs a non-empty accessible label (ADR-122 "
                                  "decision 3)"};
    }
    impl_->ticket.update = [](void* context) { static_cast<Impl*>(context)->tick(); };
    impl_->ticket.context = impl_.get();
}

GenUi::~GenUi() {
    detach_scheduler();
    if (impl_ != nullptr && impl_->parent != nullptr && impl_->host != nullptr) {
        // The app owns the host node now; removing it destroys the subtree (and every event
        // binding whose context is a click slot in this component).
        (void)impl_->parent->remove_child(*impl_->host);
        impl_->host = nullptr;
        impl_->parent = nullptr;
    }
}

GenUi::GenUi(GenUi&&) noexcept = default;
GenUi& GenUi::operator=(GenUi&&) noexcept = default;

void GenUi::build(ui::Node& parent) {
    if (impl_->mounted) {
        return;
    }
    impl_->node_id_base = node_id_base_;
    impl_->owned_host = std::make_unique<ui::Node>(impl_->host_id());
    ui::Node& host = *impl_->owned_host;
    host.set_element_kind("View");
    host.set_role("group");
    (void)host.set_aria("aria-label", impl_->options.label);
    // Where the platform supports it, the update after this one is announced (WAI-ARIA 1.2
    // section 6.6). It is set for the node's lifetime: a region that stops being live would drop
    // the next update from the announcement stream.
    (void)host.set_aria("aria-live", "polite");
    impl_->host = &parent.add_child(std::move(impl_->owned_host));
    impl_->parent = &parent;
    impl_->mounted = true;
    if (impl_->instance != nullptr) {
        // The id base is set by the host between construction and `build()`; a tree built before
        // that used the private base, so rebuild it for unique ids in the app.
        if (impl_->built_base != impl_->first_node_id()) {
            if (impl_->unit != nullptr) {
                auto candidate = std::make_unique<gs::Instance>(impl_->unit, impl_->style,
                                                                impl_->instance_options());
                if (auto failed = candidate->build()) {
                    impl_->error = from_spike(*failed);
                } else {
                    impl_->instance = std::move(candidate);
                    impl_->built_base = impl_->first_node_id();
                }
            }
        }
        impl_->instance->mount_into(*impl_->host);
        impl_->bind_clicks();
    }
}

void GenUi::attach_scheduler(ui::UpdateScheduler& scheduler) {
    impl_->ticket.context = impl_.get();
    impl_->ticket.update = [](void* context) { static_cast<Impl*>(context)->tick(); };
    impl_->scheduler = &scheduler;
    scheduler.attach(impl_->ticket);
}

void GenUi::detach_scheduler() {
    if (impl_ != nullptr && impl_->scheduler != nullptr) {
        // The component is created and destroyed on one thread with its window (TestApp and the
        // generated bases have the same rule); the scheduler outlives the ticket it owns.
        impl_->scheduler->detach(impl_->ticket);
        impl_->scheduler = nullptr;
    }
}

void GenUi::update() {
    if (impl_ != nullptr) {
        impl_->tick();
    }
}

bool GenUi::set_source(std::string_view source) {
    if (impl_ == nullptr) {
        return false;
    }
    if (impl_->updating) {
        // Called from `on_action`: queue it, and let `update()` apply it after the evaluator has
        // unwound. Re-entering the sandbox here would replace the instance mid-callback.
        impl_->pending_source = std::string(source);
        return true;
    }
    return impl_->apply_source(source);
}

const std::string& GenUi::source() const {
    static const std::string kEmpty;
    return impl_ != nullptr ? impl_->source : kEmpty;
}

ui::Node* GenUi::tree() noexcept {
    return impl_ != nullptr ? impl_->host : nullptr;
}

const ui::Node* GenUi::tree() const noexcept {
    return impl_ != nullptr ? impl_->host : nullptr;
}

ui::NodeId GenUi::host_id() const noexcept {
    return impl_ != nullptr ? impl_->host_id() : 0;
}

bool GenUi::built() const noexcept {
    return impl_ != nullptr && impl_->instance != nullptr && impl_->instance->built();
}

std::size_t GenUi::revision() const noexcept {
    return impl_ != nullptr ? impl_->revision : 0;
}

const std::optional<Diagnostic>& GenUi::last_error() const noexcept {
    static const std::optional<Diagnostic> kNone;
    return impl_ != nullptr ? impl_->error : kNone;
}

bool GenUi::press(std::uint64_t automation_id) {
    if (impl_ == nullptr || impl_->instance == nullptr) {
        return false;
    }
    const gs::ClickResult result = impl_->instance->press(automation_id);
    if (result.error) {
        impl_->error = from_spike(*result.error);
    }
    impl_->bind_clicks();
    impl_->deliver_actions();
    return result.found;
}

} // namespace tessera::genui
