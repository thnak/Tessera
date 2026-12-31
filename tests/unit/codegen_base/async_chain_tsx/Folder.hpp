// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Folder` component of the `codegen_async_chain_tsx` fixture
// (ADR-124 decision 1.7).

#pragma once

#include "Folder.g.hpp"

namespace demo {

class Folder final : public gen::FolderBase<Folder> {
private:
    friend struct gen::FolderBase<Folder>;
};

} // namespace demo
