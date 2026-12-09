// SPDX-License-Identifier: MIT
//
// The service interface of the `codegen_async_service_tsx` fixture (issue #1524): what
// `ui/services.json` points at for `Catalog`. An `async` manifest method is a coroutine that takes
// the run's `TaskContext` first, so the request it starts is created in the effect's cancellation
// unit and ends when the effect's run does.

#pragma once

#include "tessera/appfw/service_id.hpp"
#include "tessera/runtime/task.hpp"
#include "tessera/runtime/task_context.hpp"

#include <cstdint>
#include <string>

namespace demo {

class Catalog {
public:
    static constexpr tessera::appfw::ServiceId kServiceId =
        tessera::appfw::service_id("demo.catalog");
    virtual ~Catalog() = default;
    virtual tessera::runtime::Task<std::string> load(tessera::runtime::TaskContext context,
                                                     std::int64_t id) = 0;
    virtual tessera::runtime::Task<void> ping(tessera::runtime::TaskContext context) = 0;
};

} // namespace demo
