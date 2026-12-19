// SPDX-License-Identifier: MIT
//
// StyleInterner (docs/design/performance-findings.md 3.4c): equal computed styles share storage,
// different ones do not, a shared style stays copy-on-write, and the table does not grow with
// styles nobody holds any more.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/properties/style_interner.hpp"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::ui::style::ComputedStyle;
using tessera::ui::style::StyleInterner;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "style_interner: " << message << "\n";
    }
    return condition;
}

ComputedStyle make(const char* color, const char* width) {
    ComputedStyle style;
    style.set_normalized("color", color);
    style.set_normalized("width", width);
    return style;
}

} // namespace

int main() {
    bool ok = true;
    StyleInterner interner;

    {
        ComputedStyle first = interner.intern(make("red", "10px"));
        ComputedStyle second = interner.intern(make("red", "10px"));
        ComputedStyle other = interner.intern(make("red", "12px"));
        ok &= expect(first.same_entries(second), "equal styles share storage");
        ok &= expect(!first.same_entries(other), "different styles do not");
        ok &= expect(interner.size() == 2, "one table entry per distinct style");
        ok &= expect(interner.intern(first).same_entries(first),
                     "interning a canonical style is a no-op");

        // Copy-on-write: mutating one holder must not move the other.
        second.set_normalized("color", "blue");
        const auto kept = first.find_normalized("color");
        ok &= expect(kept != nullptr && *kept == "rgb(255, 0, 0)",
                     "a mutation clones and leaves the sharer alone");
        ok &= expect(!first.same_entries(second), "the mutated style left the shared storage");

        // The mutated style is a new content: it must not be handed out as the old canonical one.
        ComputedStyle again = interner.intern(make("red", "10px"));
        ok &=
            expect(again.same_entries(first), "the original content still resolves to its storage");
    }

    {
        // A sole holder may mutate in place after interning; a later equal-to-the-old style must
        // miss (the stored content changed), never alias the mutated storage.
        StyleInterner local;
        ComputedStyle held = local.intern(make("red", "10px"));
        held.set_normalized("width", "99px");
        ComputedStyle probe = local.intern(make("red", "10px"));
        const auto width = probe.find_normalized("width");
        ok &= expect(width != nullptr && *width == "10px",
                     "an in-place mutated style is never matched");
    }

    {
        // Styles nobody holds are swept, so the table follows live styles instead of growing.
        StyleInterner local;
        for (int i = 0; i < 5000; ++i) {
            (void)local.intern(make("red", (std::to_string(i) + "px").c_str()));
        }
        ok &= expect(local.size() < 3000, "expired entries are swept");
    }

    {
        ComputedStyle empty;
        ComputedStyle same = interner.intern(empty);
        ok &= expect(same.same_entries(empty), "a style with no storage passes through");
    }

    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "style_interner: ok\n";
    return 0;
}
