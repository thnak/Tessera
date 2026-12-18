// SPDX-License-Identifier: MIT

// Focused integrity checks for the Markdown schema row (#1615, docs/specs/components/Markdown.md).

#include "tessera/schema/intrinsics.hpp"
#include "tessera/testing/err_stream.hpp"

#include <span>
#include <string_view>

namespace {

namespace schema = tessera::schema;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

const schema::PropRow* find_prop(std::span<const schema::PropRow> props, std::string_view name) {
    for (const schema::PropRow& prop : props) {
        if (prop.name == name) {
            return &prop;
        }
    }
    return nullptr;
}

const schema::EventRow* find_event(const schema::ElementRow& element, std::string_view name) {
    for (const schema::EventRow& event : element.events) {
        if (event.name == name) {
            return &event;
        }
    }
    return nullptr;
}

void test_markdown_schema() {
    const schema::ElementRow* markdown = schema::find_element("Markdown");
    check(markdown != nullptr, "Markdown is a schema element");
    if (markdown == nullptr) {
        return;
    }
    check(markdown->children == schema::ChildrenKind::None,
          "Markdown is a leaf intrinsic (mixed blocks come from the runtime parser)");
    const schema::PropRow* source = find_prop(markdown->props, "source");
    check(source != nullptr && source->required, "Markdown source is required");
    const schema::PropRow* label = find_prop(markdown->props, "label");
    check(label != nullptr && label->default_value == "Document",
          "Markdown label defaults to Document");
    const schema::EventRow* on_link = find_event(*markdown, "onLink");
    check(on_link != nullptr && on_link->payload == "string",
          "Markdown onLink carries the destination string");
}

} // namespace

int main() {
    test_markdown_schema();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "schema markdown tests passed\n";
    return 0;
}
