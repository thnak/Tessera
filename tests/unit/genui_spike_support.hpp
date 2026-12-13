// SPDX-License-Identifier: MIT

#pragma once

#include "genui_cache.hpp"
#include "genui_compile.hpp"
#include "genui_fixtures.hpp"
#include "genui_instance.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdio>
#include <memory>
#include <string>
#include <string_view>

// Shared helpers of the generative-UI spike tests (ADR-122): a failure counter, a sandbox in one
// call, and readers over the scene snapshot. Deterministic: no clock, no network.
namespace genui_test {

namespace gs = tessera::genui_spike;

inline int failures = 0;

inline void check(bool condition, const std::string& what) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << what << '\n';
        ++failures;
    }
}

inline int finish(const char* name) {
    if (failures != 0) {
        tessera::testing::err() << name << ": " << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << name << " passed\n";
    return 0;
}

inline std::shared_ptr<const gs::HostStyle> style() {
    static const std::shared_ptr<const gs::HostStyle> shared =
        gs::HostStyle::create({}, 320.0f, 240.0f);
    return shared;
}

// A compiled and built instance, or the diagnostic that stopped it.
struct Sandbox {
    std::unique_ptr<gs::Instance> instance;
    gs::Diagnostic error;
    [[nodiscard]] bool ok() const {
        return instance != nullptr;
    }
};

inline Sandbox make(std::string_view source, const gs::CompileOptions& options = {},
                    const gs::Instance::Options& instance_options = {}) {
    Sandbox out;
    auto unit = gs::compile(source, gs::repository_package(), options);
    if (!unit) {
        out.error = unit.error();
        return out;
    }
    auto instance = std::make_unique<gs::Instance>(*unit, style(), instance_options);
    if (auto failed = instance->build()) {
        out.error = *failed;
        return out;
    }
    out.instance = std::move(instance);
    return out;
}

[[nodiscard]] inline bool has_text(const gs::Instance& instance, std::string_view text) {
    for (const auto& node : instance.snapshot().nodes) {
        if (node.text == text || node.name == text) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline std::size_t count_text(const gs::Instance& instance, std::string_view text) {
    std::size_t total = 0;
    for (const auto& node : instance.snapshot().nodes) {
        total += node.text == text ? 1 : 0;
    }
    return total;
}

[[nodiscard]] inline const tessera::compiler::eval::Value* cell(const gs::Instance& instance,
                                                                const std::string& id) {
    const auto found = instance.scope().find(id);
    return found == instance.scope().end() ? nullptr : &found->second;
}

} // namespace genui_test
