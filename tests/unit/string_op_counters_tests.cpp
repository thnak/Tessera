// SPDX-License-Identifier: MIT
//
// Identifier string-operation counters (ADR-086 slice 86c): a new symbol, class-list or custom
// element-kind entry increments its intern row and the identifier-string construction row once, a
// repeated lookup increments nothing, reads of existing kinds increment nothing, and a reset clears
// every row. Without the counters compiled in (TESSERA_STRING_OP_COUNTERS=OFF) the reads are 0.

#include "tessera/foundation/value/class_list.hpp"
#include "tessera/foundation/value/string_op_counters.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/element_kind.hpp"

#include <cstdint>

namespace {

namespace style = tessera::ui::style;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "string_op_counters: " << message << "\n";
        ++failures;
    }
    return condition;
}

std::uint64_t count(style::StringOpKind kind) {
    return style::string_op_count(kind);
}

void reset() {
    style::reset_string_op_counts();
}

} // namespace

int main() {
    const std::uint64_t enabled = style::kStringOpCountersEnabled ? 1 : 0;

    reset();
    if (!expect(count(style::StringOpKind::InternSymbol) == 0 &&
                    count(style::StringOpKind::InternClassList) == 0 &&
                    count(style::StringOpKind::InternElementKind) == 0 &&
                    count(style::StringOpKind::IdentifierString) == 0,
                "starts at zero")) {
        return 1;
    }

    // A new symbol owns one std::string and is one intern; the same name again is a lookup.
    (void)style::symbols().intern("str-op-symbol-a");
    if (!expect(count(style::StringOpKind::InternSymbol) == enabled &&
                    count(style::StringOpKind::IdentifierString) == enabled,
                "a new symbol counts one intern and one identifier string")) {
        return 1;
    }
    reset();
    (void)style::symbols().intern("str-op-symbol-a");
    if (!expect(count(style::StringOpKind::InternSymbol) == 0 &&
                    count(style::StringOpKind::IdentifierString) == 0,
                "a known symbol counts nothing")) {
        return 1;
    }

    // A new one-token class list also interns its token as a new symbol: two owned strings.
    reset();
    (void)style::class_lists().intern("str-op-class-a");
    if (!expect(count(style::StringOpKind::InternClassList) == enabled &&
                    count(style::StringOpKind::InternSymbol) == enabled &&
                    count(style::StringOpKind::IdentifierString) == 2 * enabled,
                "a new class list interns the list and its token")) {
        return 1;
    }
    reset();
    (void)style::class_lists().intern("str-op-class-a");
    if (!expect(count(style::StringOpKind::InternClassList) == 0 &&
                    count(style::StringOpKind::IdentifierString) == 0,
                "a known class list counts nothing")) {
        return 1;
    }

    // A builtin element kind needs no entry; a custom one owns its name.
    reset();
    (void)tessera::ui::ElementKind::named("View");
    if (!expect(count(style::StringOpKind::InternElementKind) == 0 &&
                    count(style::StringOpKind::IdentifierString) == 0,
                "a builtin element kind counts nothing")) {
        return 1;
    }
    reset();
    (void)tessera::ui::ElementKind::named("str-op-kind-a");
    if (!expect(count(style::StringOpKind::InternElementKind) == enabled &&
                    count(style::StringOpKind::IdentifierString) == enabled,
                "a new custom element kind counts one intern and one identifier string")) {
        return 1;
    }
    reset();
    (void)tessera::ui::ElementKind::named("str-op-kind-a");
    if (!expect(count(style::StringOpKind::InternElementKind) == 0,
                "a known custom element kind counts nothing")) {
        return 1;
    }

    reset();
    if (!expect(count(style::StringOpKind::IdentifierString) == 0, "reset clears the rows")) {
        return 1;
    }
    return failures == 0 ? 0 : 1;
}
