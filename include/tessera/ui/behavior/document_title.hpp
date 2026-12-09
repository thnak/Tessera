// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/behavior/behavior.hpp"

#include <string>

// `document_title` (ADR-110, issue #1527): `useDocumentTitle(title)` sets the window title while
// the component is mounted and restores the title it replaced at unmount.
//
// **Why restore.** A page component that sets the title must not leave it behind when a route
// change unmounts it, so attach remembers the title it found and detach puts it back.
// **Why only on change.** An update with the same text does not call the host, so a component that
// re-renders every frame costs the platform nothing. A missing sink is a no-op, not an error.
namespace tessera::ui::behavior {

class DocumentTitle final : public Behavior {
public:
    DocumentTitle() = default;
    ~DocumentTitle() override;

    void attach(const Targets& targets, const Services& services, const ArgsView& args) override;
    void update(const ArgsView& args) override;
    void detach() override;
    [[nodiscard]] std::span<const OutputValue> outputs() const override;

private:
    void apply(const ArgsView& args);

    WindowTitleSink* sink_ = nullptr;
    bool attached_ = false;
    bool applied_ = false;
    std::string previous_;
    std::string current_;
};

} // namespace tessera::ui::behavior
