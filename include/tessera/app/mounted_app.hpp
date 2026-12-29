// SPDX-License-Identifier: MIT

// Mount and teardown of a generated root component (issue #1238): `build`, `attach_scheduler`,
// `mount`, the first `update()`, and `unmount` on the way out. A step the component does not have
// is skipped, so one spelling serves every generated app.

#pragma once

namespace tessera::app {

template<class Component> class MountedApp final {
public:
    // `component`, `root` and `scheduler` are borrowed and must outlive this object.
    template<class Root, class Scheduler>
    MountedApp(Component& component, Root& root, Scheduler& scheduler)
        : component_(&component) {
        component.build(root);
        if constexpr (requires { component.attach_scheduler(scheduler); }) {
            component.attach_scheduler(scheduler);
        }
        if constexpr (requires { component.mount(); }) {
            component.mount();
        }
        update();
    }

    // As above for a component that resolves its services from `services`.
    template<class Root, class Scheduler, class Services>
    MountedApp(Component& component, Root& root, Scheduler& scheduler, const Services& services)
        : component_(&component) {
        component.build(root);
        if constexpr (requires { component.attach_scheduler(scheduler); }) {
            component.attach_scheduler(scheduler);
        }
        if constexpr (requires { component.mount(services); }) {
            component.mount(services);
        } else if constexpr (requires { component.mount(); }) {
            component.mount();
        }
        update();
    }

    ~MountedApp() {
        unmount();
    }

    MountedApp(const MountedApp&) = delete;
    MountedApp& operator=(const MountedApp&) = delete;
    MountedApp(MountedApp&&) = delete;
    MountedApp& operator=(MountedApp&&) = delete;

    // Unmounts once. Call it early when something the component uses dies before this object.
    void unmount() {
        if (component_ == nullptr) {
            return;
        }
        if constexpr (requires { component_->unmount(); }) {
            component_->unmount();
        }
        component_ = nullptr;
    }

private:
    void update() {
        if constexpr (requires { component_->update(); }) {
            component_->update();
        }
    }

    Component* component_;
};

} // namespace tessera::app
