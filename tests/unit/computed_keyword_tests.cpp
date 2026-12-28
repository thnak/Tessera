// SPDX-License-Identifier: MIT
//
// The frame path compares keywords as ids: every listed spelling finds its own id, and
// `ComputedStyle::keyword` reads the same id from a typed, raw, inline or initial value.

#include "tessera/foundation/value/keyword.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"

#include <cstddef>
#include <iterator>

namespace {

using tessera::ui::style::ComputedStyle;
using tessera::ui::style::Keyword;
using tessera::ui::style::PropertyId;

static_assert(tessera::ui::style::keyword_of("flex-start") == Keyword::FlexStart);
static_assert(tessera::ui::style::keyword_of("flex-star") == Keyword::Other);

int g_failures = 0;

void expect(bool condition, const char* what) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << what << '\n';
        ++g_failures;
    }
}

} // namespace

int main() {
    // The table is searched by halves, so its order is part of its correctness.
    const auto& texts = tessera::ui::style::detail::kKeywordText;
    for (std::size_t i = 0; i < std::size(texts); ++i) {
        expect(tessera::ui::style::keyword_of(texts[i]) == static_cast<Keyword>(i + 1),
               "a listed spelling finds its own id");
    }

    const tessera::ui::style::PropertyRegistry registry;
    ComputedStyle style;
    style.attach_defaults(registry.defaults());
    style.set("display", "flex");
    expect(style.keyword(PropertyId::Display) == Keyword::Flex, "a declared keyword");
    expect(style.keyword(PropertyId::Position) == Keyword::Static, "an initial keyword");
    expect(style.keyword(PropertyId::Width) == Keyword::Auto, "an initial `auto`");

    style.set("display", "  Inline-FLEX ");
    expect(style.keyword(PropertyId::Display) == Keyword::InlineFlex,
           "case and surrounding space do not matter");

    style.set_typed(PropertyId::Display, tessera::ui::style::inline_keyword_value("table"));
    expect(style.keyword(PropertyId::Display) == Keyword::Table, "a keyword held as a symbol");

    style.set("width", "12px");
    expect(style.keyword(PropertyId::Width) == Keyword::Other, "a length is no keyword");

    return g_failures == 0 ? 0 : 1;
}
