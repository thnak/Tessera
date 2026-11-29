// SPDX-License-Identifier: MIT
//
// Developer-owned class of the behavior callback fixture (ADR-040, issue #1145). Never regenerated:
// the generated base is rewritten wholesale, this file is scaffolded once.

#pragma once

#include "Saver.g.hpp"

namespace saver {

class Saver final : public gen::SaverBase<Saver> {
public:
    // The `bind::save` handler a fired `ctrl+s` reaches through the behavior's callback option.
    void on_save(const tessera::ui::Event& /*event*/) {
        ++saves;
    }

    int saves = 0;

private:
    friend struct gen::SaverBase<Saver>;
};

} // namespace saver
