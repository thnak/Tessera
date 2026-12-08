// SPDX-License-Identifier: MIT
//
// Developer-owned half of the synthesized `TesseraNavigateReplace` component the `<Navigate
// replace>` shim emits (ADR-105).

#pragma once

#include "TesseraNavigateReplace.g.hpp"

namespace demo {

class TesseraNavigateReplace final
    : public gen::TesseraNavigateReplaceBase<TesseraNavigateReplace> {
private:
    friend struct gen::TesseraNavigateReplaceBase<TesseraNavigateReplace>;
};

} // namespace demo
