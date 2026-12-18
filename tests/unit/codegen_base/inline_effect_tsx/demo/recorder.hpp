// SPDX-License-Identifier: MIT
//
// The service interface of the `codegen_inline_effect_tsx` fixture (#1235): an ordered log of the
// effect body's `enter(label)` and cleanup's `leave(label)` calls.

#pragma once

#include "tessera/appfw/service_id.hpp"

#include <string>
#include <utility>
#include <vector>

namespace demo {

class Recorder {
public:
    static constexpr tessera::appfw::ServiceId kServiceId =
        tessera::appfw::service_id("demo.recorder");
    virtual ~Recorder() = default;
    virtual void enter(std::string label) = 0;
    virtual void leave(std::string label) = 0;
};

class RecorderImpl final : public Recorder {
public:
    void enter(std::string label) override {
        events_.push_back("enter:" + label);
    }
    void leave(std::string label) override {
        events_.push_back("leave:" + label);
    }
    [[nodiscard]] const std::vector<std::string>& events() const {
        return events_;
    }

private:
    std::vector<std::string> events_;
};

} // namespace demo
