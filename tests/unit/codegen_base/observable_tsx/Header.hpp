// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_observable_tsx` fixture (ADR-050 open question 6). The TSX
// only has the `sync` effect member (a run counter), so the class is mostly the `Self` the
// generated base is instantiated with.

#pragma once

#include "Header.g.hpp"

namespace demo {

class Header final : public gen::HeaderBase<Header> {
public:
    // The effect over `title` (#1057): it runs at mount and whenever the observable's value
    // changes.
    void sync() {
        ++effect_runs_;
    }
    [[nodiscard]] int effect_runs() const {
        return effect_runs_;
    }
    // The effect over `me.age` (#1228): a field dependency of a record observable.
    void track() {
        ++track_runs_;
    }
    [[nodiscard]] int track_runs() const {
        return track_runs_;
    }

private:
    int effect_runs_ = 0;
    int track_runs_ = 0;
    friend struct gen::HeaderBase<Header>;
};

} // namespace demo
