// SPDX-License-Identifier: MIT
//
// Developer-owned class of the native-field fixture (never regenerated).

#pragma once

#include "NativeFieldPage.g.hpp"

namespace demo {

class NativeFieldPage final : public gen::NativeFieldPageBase<NativeFieldPage> {
public:
    void on_submit_native(const tessera::ui::Event&) {}

private:
    friend struct gen::NativeFieldPageBase<NativeFieldPage>;
};

} // namespace demo
