// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Media` in the `codegen_media_query` fixture: no `bind::` member.

#pragma once

#include "Media.g.hpp"

namespace demo {

class Media final : public gen::MediaBase<Media> {
private:
    friend struct gen::MediaBase<Media>;
};

} // namespace demo
