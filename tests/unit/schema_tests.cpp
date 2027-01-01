// SPDX-License-Identifier: MIT

// Integrity and content checks of the shared schema table (docs/specs/jsx-intrinsics-v1): unique
// names, referential integrity between elements/props/events/types/aliases, the closed vocabularies
// and a few rows of every spec table.

#include "tessera/schema/intrinsics.hpp"
#include "tessera/schema/style.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace schema = tessera::schema;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void check_eq(std::string_view actual, std::string_view expected, std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected: " << expected
                                << "\n  actual:   " << actual << "\n";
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

void test_schema_version_and_counts() {
    check_eq(std::to_string(schema::kSchemaVersion), "1", "the schema version");
    check(schema::elements().size() == 20,
          "20 intrinsic elements (README section 3; Canvas added "
          "by P18, Video/AudioPlayer by #1793, Markdown by #1615, Lottie by #1323)");
    check(schema::type_records().size() == 21,
          "21 payload records (section 2 plus ImageLoadEvent #1358, ContextMenuEvent #1327, "
          "LongPressEvent #1328, GestureEvent #1861 and MediaEvent #1301)");
    check(schema::aliases().size() == 101, "68 mapped/partial and 33 unmapped aliases");
    check(schema::dom_types().size() == 14, "14 DOM types (html-aliases.md section 4)");
    // 128 since ADR-068 slice 4 added `clip-path` (issue #672); 130 with `list-style-type` and
    // `list-style-position` (issue #541); 147 with the `-webkit-mask*` longhand aliases (#617).
    // 215 since the counters slice added `counter-reset`, `counter-set`, `counter-increment` and
    // `content` (#1005; their schema rows landed with the follow-up).
    // 216 with `mix-blend-mode`; 217 with `animation-timeline` (#1721); 218 with
    // `layout-animation` (#1809); 221 with `background-position`/`-repeat`/`-size` (#1883);
    // 224 with the element-transitions view-transition properties (#1811); 228 with the SVG paint
    // longhands the registry already carries (#1883 slice 6); 229 with `overflow-anchor` (#1861);
    // 232 with the SVG animation longhands (#1322: `d`, `stroke-dasharray`, `stroke-dashoffset`);
    // 233 with `interpolate-size` (#1313), 235 with `background-clip` and its `-webkit-` alias;
    // 236 with `animation-range` (#1721).
    check(schema::style_properties().size() == 236, "236 style longhands");
    check(schema::role_tokens().size() == 41, "41 role tokens (common-and-events.md 1.1)");
    // 26 since ADR-066 item 1 added `aria-labelledby`, `aria-describedby` and `aria-controls`, the
    // id-reference attributes `useId` exists to fill.
    // 29 with `aria-start`, `aria-reversed` and `aria-value`, the targets of `ol start`,
    // `ol reversed` and `li value` (issue #912).
    // 31 `aria-href`/`aria-for` (#542), 33 `aria-colspan`/`aria-rowspan` (#543).
    // 44 with the data grid table state: `aria-sort`, `aria-multiselectable`, `aria-rowcount`,
    // `aria-colcount`, `aria-rowindex` and `aria-colindex` (ADR-109).
    check(schema::common_props().size() == 45, "45 common attributes (aria-orientation, #1077)");
}

void test_element_rows() {
    constexpr std::string_view kExpectedTags[] = {
        "View",        "Text",          "Button",      "TextInput", "TextArea",
        "Image",       "Path",          "Scroll",      "Spacer",    "VirtualList",
        "VirtualGrid", "ErrorBoundary", "Suspense",    "Overlay",   "CustomElement",
        "Canvas",      "Video",         "AudioPlayer", "Markdown",  "Lottie",
    };
    check(schema::elements().size() == std::size(kExpectedTags), "one row per element");
    for (std::size_t i = 0; i < schema::elements().size() && i < std::size(kExpectedTags); ++i) {
        check_eq(schema::elements()[i].tag, kExpectedTags[i],
                 "the element order of the README table");
    }
    for (const schema::ElementRow& element : schema::elements()) {
        check(schema::find_element(element.tag) == &element, "find_element returns the row");
        check_eq(element.ir_kind, element.tag, "irKind equals the tag");
        for (const schema::PropRow& prop : element.props) {
            check(!prop.name.empty(), "a prop has a name");
            check(!prop.lowers_to.empty(), "a prop names its lowering target");
            check(prop.lowers_to.rfind("props.", 0) == 0 ||
                      prop.lowers_to.rfind("style.", 0) == 0 || prop.lowers_to == "key" ||
                      prop.lowers_to == "refs" || prop.lowers_to.rfind("events.", 0) == 0 ||
                      prop.lowers_to == "automationId" || prop.lowers_to == "children" ||
                      prop.lowers_to.rfind("node.", 0) == 0,
                  "the lowersTo vocabulary of machine-readable.md section 3");
            for (const std::string_view tag : prop.only_on) {
                check(schema::find_element(tag) != nullptr, "onlyOn names an intrinsic");
            }
            for (const std::string_view tag : prop.not_on) {
                check(schema::find_element(tag) != nullptr, "notOn names an intrinsic");
            }
        }
        for (const schema::EventRow& event : element.events) {
            if (!event.payload.empty() && event.payload != "string") {
                check(schema::find_type_record(event.payload) != nullptr,
                      "an event payload type exists");
            }
        }
        for (const schema::ConstraintRow& constraint : element.constraints) {
            check(!constraint.code.empty(), "a constraint names its diagnostic code");
            for (const std::string_view prop : constraint.props) {
                const bool declared = find_prop(element.props, prop) != nullptr ||
                                      find_event(element, prop) != nullptr ||
                                      find_prop(schema::common_props(), prop) != nullptr;
                check(declared, "a constraint names a declared prop or event");
            }
        }
    }
}

void test_element_details() {
    const schema::ElementRow* view = schema::find_element("View");
    const schema::ElementRow* text = schema::find_element("Text");
    const schema::ElementRow* button = schema::find_element("Button");
    const schema::ElementRow* input = schema::find_element("TextInput");
    const schema::ElementRow* area = schema::find_element("TextArea");
    const schema::ElementRow* image = schema::find_element("Image");
    const schema::ElementRow* spacer = schema::find_element("Spacer");
    const schema::ElementRow* boundary = schema::find_element("ErrorBoundary");
    const schema::ElementRow* custom = schema::find_element("CustomElement");
    check(view != nullptr && text != nullptr && button != nullptr && input != nullptr &&
              area != nullptr && image != nullptr && spacer != nullptr && boundary != nullptr &&
              custom != nullptr,
          "the elements used by the checks exist");
    if (view == nullptr || text == nullptr || button == nullptr || input == nullptr ||
        area == nullptr || image == nullptr || spacer == nullptr || boundary == nullptr ||
        custom == nullptr) {
        return;
    }
    check(view->children == schema::ChildrenKind::TextAndNodes, "View children");
    check(text->children == schema::ChildrenKind::InlineText,
          "Text children (text or inline spans)");
    check_eq(schema::to_string(schema::ChildrenKind::InlineText), "inline-text",
             "inline-text children name");
    check(button->children == schema::ChildrenKind::TextAndNodes, "Button children");
    check(input->children == schema::ChildrenKind::None, "TextInput children");
    check(image->children == schema::ChildrenKind::None, "Image children");
    check(spacer->ref_type.empty(), "Spacer rejects ref");
    check(boundary->ref_type.empty(), "ErrorBoundary rejects ref");
    check(!spacer->accepts_class_name && !spacer->accepts_style,
          "Spacer accepts no className/style");
    check(!boundary->accepts_class_name && !boundary->accepts_style,
          "ErrorBoundary accepts no className/style");
    check_eq(input->implied_role, "textbox", "TextInput implied role");
    check_eq(text->implied_role, "text", "Text implied role");
    check_eq(schema::to_string(schema::find_element("VirtualList")->children), "template",
             "VirtualList children");
    check_eq(schema::to_string(boundary->children), "one", "ErrorBoundary children");

    const schema::PropRow* label = find_prop(button->props, "label");
    check(label != nullptr && label->lowers_to == "props.label",
          "Button label lowers to props.label");
    const schema::PropRow* secure = find_prop(input->props, "secure");
    check(secure != nullptr && secure->only_on.size() == 1 && secure->only_on[0] == "TextInput",
          "secure is restricted to TextInput");
    const schema::PropRow* rows = find_prop(area->props, "rows");
    check(rows != nullptr && rows->only_on.size() == 1 && rows->only_on[0] == "TextArea",
          "rows is restricted to TextArea");
    const schema::PropRow* fallback = find_prop(boundary->props, "fallback");
    check(fallback != nullptr && fallback->value == schema::ValueKind::Element &&
              fallback->required && fallback->lowers_to == "node.fallback",
          "fallback is a required element value lowering to node.fallback");
    const schema::PropRow* element = find_prop(custom->props, "element");
    check(element != nullptr && element->required && element->lowers_to == "node.element",
          "CustomElement element");
    check(find_event(*input, "onChange") != nullptr &&
              find_event(*input, "onChange")->payload == "TextChangeEvent",
          "onChange payload");
    check(find_event(*boundary, "onError") != nullptr, "ErrorBoundary onError is an event");
    check(find_event(*custom, "onPointer") != nullptr, "CustomElement onPointer");
    check(schema::find_element("TextInput")->events.size() == 22,
          "TextInput event rows (22 since the key capture handlers)");
    check(schema::find_element("Image")->events.size() == 11 &&
              find_event(*schema::find_element("Image"), "onSizeChange") != nullptr,
          "Image observes size, load outcome and the eight animation events");
    check(find_event(*schema::find_element("Image"), "onLoad") != nullptr &&
              find_event(*schema::find_element("Image"), "onLoad")->payload == "ImageLoadEvent" &&
              find_event(*schema::find_element("Image"), "onError") != nullptr &&
              find_event(*schema::find_element("Image"), "onError")->payload.empty(),
          "Image onLoad takes the ImageLoadEvent, onError no payload (#1358)");
    check(find_event(*schema::find_element("Spacer"), "onSizeChange") == nullptr &&
              find_event(*boundary, "onSizeChange") == nullptr,
          "box-less kinds reject onSizeChange");
    // A click inside the scrollport bubbles to the Scroll as a View's does, but a Scroll is not
    // focusable, so it stays pointer-only (issue #1244).
    check(find_event(*schema::find_element("Scroll"), "onClick") != nullptr,
          "Scroll carries onClick (issue #1244)");

    bool saw_conflict = false;
    for (const schema::ConstraintRow& constraint : button->constraints) {
        if (constraint.kind == schema::ConstraintKind::ContentOneOf) {
            saw_conflict =
                constraint.or_children && constraint.code == "TESSERA_JSX_BUTTON_CONTENT_CONFLICT";
        }
    }
    check(saw_conflict, "Button contentOneOf constraint");
    bool saw_value_both = false;
    for (const schema::ConstraintRow& constraint : input->constraints) {
        if (constraint.kind == schema::ConstraintKind::Exclusive) {
            saw_value_both = constraint.code == "TESSERA_JSX_INPUT_VALUE_BOTH";
        }
    }
    check(saw_value_both, "TextInput value/defaultValue exclusive constraint");
}

void test_common_props_and_roles() {
    const schema::PropRow* key = find_prop(schema::common_props(), "key");
    check(key != nullptr && key->lowers_to == "key" && key->value == schema::ValueKind::Expression,
          "key lowers to the node key");
    const schema::PropRow* ref = find_prop(schema::common_props(), "ref");
    check(ref != nullptr && ref->value == schema::ValueKind::Name && ref->lowers_to == "refs",
          "ref is a name lowering to refs");
    check(ref != nullptr && ref->not_on.size() == 4,
          "ref is rejected on Spacer, ErrorBoundary, Suspense and Overlay");
    const schema::PropRow* automation = find_prop(schema::common_props(), "automationId");
    check(automation != nullptr && automation->lowers_to == "automationId",
          "automationId lowers to the node automationId");
    const schema::PropRow* aria_checked = find_prop(schema::common_props(), "aria-checked");
    check(aria_checked != nullptr && aria_checked->lowers_to == "props.aria-checked",
          "aria-checked keeps its hyphens");
    for (const std::string_view token : schema::role_tokens()) {
        check(!token.empty(), "a role token is not empty");
    }
    check(std::find(schema::role_tokens().begin(), schema::role_tokens().end(), "button") !=
              schema::role_tokens().end(),
          "the role token list includes button");
}

} // namespace

int main() {
    test_schema_version_and_counts();
    test_element_rows();
    test_element_details();
    test_common_props_and_roles();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "schema tests passed\n";
    return 0;
}
