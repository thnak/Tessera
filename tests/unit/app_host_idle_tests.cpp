// SPDX-License-Identifier: MIT
//
// The window host's frame loop on a still screen. A size observation that is owed a first delivery,
// or was deferred by the settle loop, is served although nothing else changed the layout; a looping
// animation that shows nothing does not keep the loop awake. Deterministic: a manual clock, no GPU.

#include "tessera/app/host.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_observer.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <memory>
#include <string>

namespace {

using tessera::app::AppHost;
using tessera::app::HostConfig;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::Node;
using tessera::ui::UpdateScheduler;
using tessera::ui::UpdateTicket;
using tessera::ui::layout::LayoutObservation;
using tessera::ui::layout::SizeChange;

constexpr double kDt = 1.0 / 60.0;
constexpr const char* kCss = "@keyframes blink { from { opacity: 0; } to { opacity: 1; } }"
                             ".box { width: 40px; height: 20px; }"
                             ".spin { animation: blink 1s linear infinite; }"
                             ".cv { content-visibility: hidden; }"
                             ".unseen { visibility: hidden; }";

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "app_host_idle: " << message << "\n";
        ++failures;
    }
}

struct Seen {
    int count = 0;
    float width = -1.0f;

    static void deliver(void* context, const SizeChange& size) {
        auto& self = *static_cast<Seen*>(context);
        ++self.count;
        self.width = size.width;
    }
};

// root > { box a > box inner, box b }, laid out and idle.
class Fixture {
public:
    Fixture()
        : loop_(clock_),
          host_(root_, tessera::ui::style::prepare_stylesheet(kCss), loop_, config()) {
        host_.set_update_scheduler(&scheduler_);
        a_ = &add(root_, 2);
        inner_ = &add(*a_, 3);
        b_ = &add(root_, 4);
        for (int i = 0; i < 3; ++i) {
            (void)frame();
        }
    }

    // True when the loop asked for this frame; like a driver, only then is the host run.
    bool frame() {
        clock_.advance(kDt);
        if (!loop_.tick().should_render) {
            return false;
        }
        (void)host_.begin_frame(kDt);
        host_.end_frame();
        loop_.clear_render_dirty();
        return true;
    }

    // Runs the frames the loop asks for, bounded.
    bool settle() {
        for (int i = 0; i < 10; ++i) {
            if (!frame()) {
                return true;
            }
        }
        return false;
    }

    RuntimeLoop& loop() {
        return loop_;
    }
    AppHost& host() {
        return host_;
    }
    UpdateScheduler& scheduler() {
        return scheduler_;
    }
    Node& a() {
        return *a_;
    }
    Node& inner() {
        return *inner_;
    }
    Node& b() {
        return *b_;
    }

private:
    static HostConfig config() {
        HostConfig result;
        result.width = 200.0f;
        result.height = 120.0f;
        return result;
    }

    static Node& add(Node& parent, int id) {
        auto node = std::make_unique<Node>(id);
        node->set_class_name("box");
        return parent.add_child(std::move(node));
    }

    ManualClock clock_;
    RuntimeLoop loop_;
    Node root_{1};
    UpdateScheduler scheduler_;
    AppHost host_;
    Node* a_ = nullptr;
    Node* inner_ = nullptr;
    Node* b_ = nullptr;
};

void test_attach_after_layout() {
    Fixture fx;
    expect(fx.settle(), "the fixture idles before the attach");
    Seen seen;
    LayoutObservation observation(fx.a(), &Seen::deliver, &seen);
    fx.host().layout_observers().attach(observation);
    expect(fx.settle(), "the screen idles after the delivery");
    expect(seen.count == 1 && seen.width == 40.0f,
           "an observation attached after the layout hears its size");
}

// A callback that attaches another observation and changes no state.
void test_attach_from_callback() {
    Fixture fx;
    struct Chain {
        Fixture* fx;
        Seen second;
        LayoutObservation* next = nullptr;
    } chain{&fx, {}};
    LayoutObservation second(fx.b(), &Seen::deliver, &chain.second);
    chain.next = &second;
    LayoutObservation first(
        fx.a(),
        [](void* context, const SizeChange&) {
            auto& self = *static_cast<Chain*>(context);
            self.fx->host().layout_observers().attach(*self.next);
        },
        &chain);
    fx.host().layout_observers().attach(first);
    expect(fx.settle(), "the screen idles");
    expect(chain.second.count == 1, "an observation attached by a callback hears its size");
}

// The depth rule defers a shallower observation to a later tick, which has no layout work.
void test_deferred_observation() {
    Fixture fx;
    struct Chain {
        Fixture* fx;
        Seen shallow;
        LayoutObservation* next = nullptr;
        UpdateTicket ticket = {};
    } chain{&fx, {}, nullptr, {}};
    chain.ticket.update = [](void*) {};
    fx.scheduler().attach(chain.ticket);
    LayoutObservation shallow(fx.b(), &Seen::deliver, &chain.shallow);
    chain.next = &shallow;
    LayoutObservation deep(
        fx.inner(),
        [](void* context, const SizeChange&) {
            auto& self = *static_cast<Chain*>(context);
            self.fx->host().layout_observers().attach(*self.next);
            self.ticket.schedule();
        },
        &chain);
    fx.host().layout_observers().attach(deep);
    expect(fx.settle(), "the screen idles");
    expect(chain.shallow.count == 1, "a deferred observation is delivered on a later tick");
    fx.scheduler().detach(chain.ticket);
}

// The whole host path: the class change starts the animation, hiding its ancestor lets the loop
// idle, and showing it wakes the loop again.
void test_unseen_animation_idles() {
    for (const char* hide : {"box cv", "box unseen"}) {
        Fixture fx;
        const auto classes = [&fx](Node& node, const char* names) {
            node.set_class_name(names);
            node.mark_dirty(tessera::ui::Dirty::Style);
            fx.loop().request_frame();
        };
        classes(fx.inner(), "box spin");
        expect(!fx.settle(), "a visible looping animation keeps the loop awake");
        classes(fx.a(), hide);
        expect(fx.settle(), std::string(hide) + ": an unseen animation lets the loop idle");
        classes(fx.a(), "box");
        expect(!fx.settle(), std::string(hide) + ": shown again, it runs");
    }
}

} // namespace

int main() {
    test_attach_after_layout();
    test_attach_from_callback();
    test_deferred_observation();
    test_unseen_animation_idles();
    return failures == 0 ? 0 : 1;
}
