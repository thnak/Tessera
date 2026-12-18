// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_async_service_tsx` fixture (issue #1524): the TSX uses
// `const pending = api.load(id); await pending`, so the class exists to be the `Self` the
// generated base is instantiated with.

#pragma once

#include "TaskLocal.g.hpp"

namespace demo {

class TaskLocal final : public gen::TaskLocalBase<TaskLocal> {
private:
    friend struct gen::TaskLocalBase<TaskLocal>;
};

} // namespace demo
