// SPDX-License-Identifier: MIT
//
// A deterministic dataset for the capture lane and for `notes --seed N`: notebooks (one nested),
// tags, pinned notes, a few notes in the trash and N notes in all, newest first. The first notes
// are written by hand (markdown included), the rest are generated from a fixed word list, so the
// same N always gives the same library.
#pragma once

#include "model.hpp"

namespace notes {

[[nodiscard]] Library seed_library(int count);

} // namespace notes
