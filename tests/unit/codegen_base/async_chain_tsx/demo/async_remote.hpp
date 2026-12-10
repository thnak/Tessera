// SPDX-License-Identifier: MIT
//
// The service interface of the `codegen_async_chain_tsx` fixture (ADR-124): what `ui/services.json`
// points at for `Remote`. An `async` manifest method is a coroutine that takes the run's
// `TaskContext` first, so the request it starts lives in the handler's cancellation unit and ends
// with it. `load` and `count` are declared idempotent (reads), `save` is not.

#pragma once

#include "tessera/appfw/service_id.hpp"
#include "tessera/runtime/task.hpp"
#include "tessera/runtime/task_context.hpp"

#include <cstdint>
#include <string>

namespace demo {

class Remote {
public:
    static constexpr tessera::appfw::ServiceId kServiceId =
        tessera::appfw::service_id("demo.remote");
    virtual ~Remote() = default;
    virtual tessera::runtime::Task<std::string> load(tessera::runtime::TaskContext context,
                                                     std::int64_t id) = 0;
    virtual tessera::runtime::Task<std::int64_t> count(tessera::runtime::TaskContext context,
                                                       std::string text) = 0;
    virtual tessera::runtime::Task<std::string> save(tessera::runtime::TaskContext context,
                                                     std::int64_t id) = 0;
};

} // namespace demo
