// SPDX-License-Identifier: MIT

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/boxed_optional.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <optional>
#include <string>

namespace {

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "boxed_optional: FAIL: " << message << "\n";
    }
    return condition;
}

} // namespace

int main() {
    using tessera::ui::BoxedOptional;

    BoxedOptional<std::string> empty;
    if (!expect(!empty.has_value() && !empty && empty == BoxedOptional<std::string>(std::nullopt),
                "a default box is empty") ||
        !expect(sizeof(BoxedOptional<std::string>) == sizeof(void*), "a box is one pointer")) {
        return 1;
    }

    BoxedOptional<std::string> box = std::string("abc");
    const BoxedOptional<std::string> copy = box;
    box->append("d");
    if (!expect(*box == "abcd" && *copy == "abc", "a copy is deep") ||
        !expect(!(box == copy), "equality compares the values") ||
        !expect(box.value_or("x") == "abcd" && empty.value_or("x") == "x", "value_or")) {
        return 2;
    }

    const std::string* before = &*box;
    box = std::string("wxyz"); // assigning to a present box reuses its storage
    if (!expect(&*box == before && *box == "wxyz", "assignment reuses the allocation")) {
        return 3;
    }
    box = std::nullopt;
    if (!expect(!box.has_value(), "assigning nullopt empties the box")) {
        return 4;
    }
    bool threw = false;
    try {
        (void)box.value();
    } catch (const std::bad_optional_access&) {
        threw = true;
    }
    if (!expect(threw, "value() on an empty box throws like std::optional")) {
        return 5;
    }

    // The payload the box exists for: a text node's PaintData no longer carries a gradient inline.
    tessera::ui::PaintData data;
    data.gradient_mut() = tessera::ui::LinearGradient{};
    tessera::ui::PaintData other = data;
    if (!expect(data == other && other.gradient().has_value(), "PaintData copies and compares") ||
        !expect(sizeof(tessera::ui::PaintData) < 300, "PaintData stays small")) {
        return 6;
    }
    other.gradient_mut()->stop_count = 2;
    if (!expect(!(data == other) && data.gradient()->stop_count == 0,
                "PaintData copies are independent")) {
        return 7;
    }

    // A responsive image (#1299) may carry only a candidate list: the paint pass selects from
    // `sources`, so the payload has content even with no `asset` in it.
    tessera::ui::PaintData responsive;
    responsive.kind = tessera::ui::PaintKind::Image;
    if (!expect(responsive.empty(), "an image with neither asset nor sources is empty")) {
        return 8;
    }
    tessera::ui::paint::ResponseSources sources;
    sources.candidates[0] = tessera::ui::paint::ImageSourceCandidate{"a@2x.png", 2.0f, 0, "", true};
    sources.count = 1;
    responsive.image_mut().sources = sources;
    if (!expect(!responsive.empty(), "a srcSet-only image is not empty") ||
        !expect(!responsive.image().sources->empty() && responsive.image().sources->count == 1,
                "the candidate list round-trips through the box")) {
        return 9;
    }

    tessera::testing::out() << "boxed_optional: ok\n";
    return 0;
}
