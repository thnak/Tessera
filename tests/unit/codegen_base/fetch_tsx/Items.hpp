// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_fetch_tsx` fixture (ADR-075): the TSX has only inline
// handlers and an inline async effect, so the class exists to be the `Self` of the generated base.

#pragma once

#include "Items.g.hpp"

#include <string>
#include <utility>

namespace demo {

class Items final : public gen::ItemsBase<Items> {
public:
    // The test is the parent: it sets the prop before mounting.
    void set_folder(std::string folder) {
        prop_folder_ = std::move(folder);
    }

private:
    friend struct gen::ItemsBase<Items>;
};

} // namespace demo
