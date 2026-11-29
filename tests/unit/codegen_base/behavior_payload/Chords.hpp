// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Chords` component of the `codegen_behavior_payload` fixture
// (#1178): the `onTrigger` arrow is an inline handler of the generated base, so nothing is added.

#pragma once

#include "Chords.g.hpp"

namespace behavior_payload {

class Chords final : public gen::ChordsBase<Chords> {
private:
    friend struct gen::ChordsBase<Chords>;
};

} // namespace behavior_payload
