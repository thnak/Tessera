// SPDX-License-Identifier: MIT
//
// ADR-120: the code generator checks hash collisions with its own copy of the content hash because
// the codegen library cannot link the engine. The two must agree bit for bit, or a collision the
// engine would hit goes unreported (or one it would not hit is reported). Deterministic.

#include "plan/emit_static_names.hpp"
#include "tessera/foundation/value/static_names.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace {

int failures = 0;

template<tessera::ui::style::detail::FixedText Text> void pin() {
    namespace style = tessera::ui::style;
    namespace cg = tessera::compiler::codegen::internal;
    const std::string_view text = Text.view();
    if (static_cast<std::uint32_t>(style::kSymbol<Text>) != cg::static_symbol_hash(text)) {
        tessera::testing::err() << "symbol hash differs for \"" << text << "\"\n";
        ++failures;
    }
    if (static_cast<std::uint32_t>(style::kClassList<Text>) != cg::static_class_hash(text)) {
        tessera::testing::err() << "class hash differs for \"" << text << "\"\n";
        ++failures;
    }
}

} // namespace

int main() {
    pin<"a">();
    pin<"panel">();
    pin<"card primary">();
    pin<"x-y_z0">();
    pin<"Button.large">();
    return failures == 0 ? 0 : 1;
}
