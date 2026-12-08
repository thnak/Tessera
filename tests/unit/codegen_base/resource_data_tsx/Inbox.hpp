// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_resource_data_tsx` fixture (#1525, ADR-108). The only
// `bind::` member is the effect over `mail.data`: a run counter, so the test can see the effect
// re-run when the resource publishes a new list.

#pragma once

#include "Inbox.g.hpp"

namespace resdata {

class Inbox final : public gen::InboxBase<Inbox> {
public:
    void track() {
        ++track_runs_;
    }
    [[nodiscard]] int track_runs() const {
        return track_runs_;
    }

private:
    int track_runs_ = 0;
    friend struct gen::InboxBase<Inbox>;
};

} // namespace resdata
