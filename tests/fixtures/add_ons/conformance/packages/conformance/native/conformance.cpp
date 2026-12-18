// SPDX-License-Identifier: MIT

#include "acme/conformance_service.hpp"

namespace acme {

void ConformanceServiceImpl::pulse() {
    ++pulses_;
}

std::uint64_t ConformanceServiceImpl::pulses() const {
    return pulses_;
}

} // namespace acme
