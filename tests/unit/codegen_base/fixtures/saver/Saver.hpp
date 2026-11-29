// SPDX-License-Identifier: MIT
//
// Developer-owned class of the behavior callback fixture (ADR-040, issue #1145). Never regenerated:
// the generated base is rewritten wholesale, this file is scaffolded once.

#pragma once

#include "Saver.g.hpp"

#include <string>

namespace saver {

class Saver final : public gen::SaverBase<Saver> {
public:
    // The `bind::save` handler a fired `ctrl+s` reaches through the behavior's callback option. It
    // takes the callback's payload (#1169): the chord that fired.
    void on_save(const std::string& chord) {
        ++saves;
        last_chord = chord;
    }

    int saves = 0;
    std::string last_chord;

private:
    friend struct gen::SaverBase<Saver>;
};

} // namespace saver
