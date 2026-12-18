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

const schema::AliasAttr* find_attr(const schema::AliasRow& alias, std::string_view name) {
    for (const schema::AliasAttr& attr : alias.attrs) {
        if (attr.name == name) {
            return &attr;
        }
    }
    return nullptr;
}

void test_schema_version_and_counts() {
    check_eq(std::to_string(schema::kSchemaVersion), "1", "the schema version");
    check(schema::elements().size() == 18, "18 intrinsic elements (README section 3; Canvas added "
                                           "by P18, Video/AudioPlayer by #1793)");
    check(schema::type_records().size() == 18,
          "18 payload records (section 2 plus ImageLoadEvent #1358, ContextMenuEvent #1327 "
          "and LongPressEvent #1328)");
    check(schema::aliases().size() == 101, "67 mapped/partial and 34 unmapped aliases");
    check(schema::dom_types().size() == 14, "14 DOM types (html-aliases.md section 4)");
    // 128 since ADR-068 slice 4 added `clip-path` (issue #672); 130 with `list-style-type` and
    // `list-style-position` (issue #541); 147 with the `-webkit-mask*` longhand aliases (#617).
    // 215 since the counters slice added `counter-reset`, `counter-set`, `counter-increment` and
    // `content` (#1005; their schema rows landed with the follow-up).
    // 216 with `mix-blend-mode`; 217 with `animation-timeline` (#1721); 218 with
    // `layout-animation` (#1809); 221 with `background-position`/`-repeat`/`-size` (#1883);
    // 224 with the element-transitions view-transition properties (#1811); 228 with the SVG paint
    // longhands the registry already carries (#1883 slice 6).
    check(schema::style_properties().size() == 228, "228 style longhands");
    check(schema::role_tokens().size() == 39, "39 role tokens (common-and-events.md 1.1)");
    // 26 since ADR-066 item 1 added `aria-labelledby`, `aria-describedby` and `aria-controls`, the
    // id-reference attributes `useId` exists to fill.
    // 29 with `aria-start`, `aria-reversed`
    // and `aria-value`, the targets of `ol start`, `ol reversed` and `li value` (issue #912).
    // 29 with `aria-start`, `aria-reversed` and `aria-value`, the targets of `ol start`,
    // `ol reversed` and `li value` (issue #912).
    // 31 with `aria-href` and `aria-for`, the targets of `a href` and `label htmlFor` (issue #542);
    // 33 with `aria-colspan` and `aria-rowspan` (issue #543).
    // 44 with the data grid table state: `aria-sort`, `aria-multiselectable`, `aria-rowcount`,
    // `aria-colcount`, `aria-rowindex` and `aria-colindex` (ADR-109).
    check(schema::common_props().size() == 45, "45 common attributes (aria-orientation, #1077)");
}

void test_element_rows() {
    constexpr std::string_view kExpectedTags[] = {
        "View",     "Text",    "Button",        "TextInput",   "TextArea",    "Image",
        "Path",     "Scroll",  "Spacer",        "VirtualList", "VirtualGrid", "ErrorBoundary",
        "Suspense", "Overlay", "CustomElement", "Canvas",      "Video",       "AudioPlayer",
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
            if (!event.payload.empty()) {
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
    check(schema::find_element("TextInput")->events.size() == 20,
          "TextInput event rows (20 since onContextMenu, #1327)");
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

void test_aliases() {
    const schema::AliasRow* div = schema::find_alias("div");
    check(div != nullptr && div->status == schema::AliasStatus::Mapped && div->target == "View",
          "div maps to View");
    const schema::AliasRow* ul = schema::find_alias("ul");
    check(ul != nullptr && ul->inject.size() == 1 && ul->inject[0].name == "role" &&
              ul->inject[0].value == "list",
          "ul injects role=list");
    const schema::AliasRow* h1 = schema::find_alias("h1");
    check(h1 != nullptr && h1->inject.size() == 2 && h1->inject[0].value == "heading" &&
              h1->inject[1].name == "aria-level" && h1->inject[1].value == "1",
          "h1 injects role=heading");
    const schema::AliasRow* anchor = schema::find_alias("a");
    check(anchor != nullptr && anchor->status == schema::AliasStatus::Mapped &&
              anchor->target == "Text",
          "a is a mapped alias of Text (href lowers to aria-href, issue #542)");
    // Inline emphasis aliases (issue #229): mapped to Text with injected default run styles.
    const schema::AliasRow* bold = schema::find_alias("b");
    check(bold != nullptr && bold->status == schema::AliasStatus::Mapped && bold->target == "Text",
          "b is a mapped alias of Text");
    const auto bold_style = schema::alias_style_defaults("b");
    check(bold_style.size() == 1 && bold_style[0].property == "font-weight" &&
              bold_style[0].value == "700",
          "b injects font-weight: 700");
    const auto italic_style = schema::alias_style_defaults("em");
    check(italic_style.size() == 1 && italic_style[0].property == "font-style" &&
              italic_style[0].value == "italic",
          "em injects font-style: italic");
    const auto code_style = schema::alias_style_defaults("code");
    check(code_style.size() == 1 && code_style[0].property == "font-family" &&
              code_style[0].value == "monospace",
          "code injects font-family: monospace");
    check(schema::alias_style_defaults("span").empty(), "span injects no style");
    check(schema::alias_style_defaults("div").empty(), "a non-emphasis alias injects no style");
    const schema::AliasRow* input = schema::find_alias("input");
    check(input != nullptr && input->type_map.size() == 9 && input->type_map_closed,
          "input has a closed type map");
    bool password_secure = false;
    for (const schema::AliasTypeMap& entry : input->type_map) {
        if (entry.type == "password" && entry.inject.size() == 1 &&
            entry.inject[0].name == "secure" && entry.inject[0].value == "true") {
            password_secure = true;
        }
    }
    check(password_secure, "input type=password injects secure");
    const schema::AliasAttr* autocomplete = find_attr(*input, "autoComplete");
    check(autocomplete != nullptr && autocomplete->kind == schema::AliasAttrKind::Rename &&
              autocomplete->rename == "autofill",
          "input autoComplete renames to autofill");
    const schema::AliasRow* textarea = schema::find_alias("textarea");
    const schema::AliasAttr* wrap = textarea != nullptr ? find_attr(*textarea, "wrap") : nullptr;
    check(wrap != nullptr && wrap->values.size() == 3, "textarea wrap value map");
    const schema::AliasRow* img = schema::find_alias("img");
    const schema::AliasAttr* width = img != nullptr ? find_attr(*img, "width") : nullptr;
    check(width != nullptr && width->kind == schema::AliasAttrKind::ToStyle &&
              width->rename == "width",
          "img width becomes style.width");
    const schema::AliasRow* button = schema::find_alias("button");
    const schema::AliasAttr* type = button != nullptr ? find_attr(*button, "type") : nullptr;
    check(type != nullptr && type->kind == schema::AliasAttrKind::ValueMap &&
              type->values.size() == 3,
          "button type value map");
    const schema::AliasRow* table = schema::find_alias("table");
    check(table != nullptr && table->status == schema::AliasStatus::Mapped &&
              table->target == "View" && table->inject.size() == 1 &&
              table->inject[0].value == "table",
          "table maps to a View with role table");
    const schema::AliasRow* cell = schema::find_alias("td");
    check(cell != nullptr && find_attr(*cell, "colSpan") != nullptr &&
              find_attr(*cell, "colSpan")->rename == "aria-colspan" &&
              find_attr(*cell, "rowSpan")->rename == "aria-rowspan",
          "td spans are renamed to aria-colspan and aria-rowspan");
    const schema::AliasRow* select = schema::find_alias("select");
    check(select != nullptr && select->status == schema::AliasStatus::Planned &&
              select->issue == 1132 && !select->alternative.empty(),
          "select has no mapping and an alternative");
    const schema::AliasRow* form = schema::find_alias("form");
    check(form != nullptr && form->status == schema::AliasStatus::Mapped &&
              schema::find_library_lowering("form", "") != nullptr,
          "form is mapped and lowers onto the library Form (#1134)");
    // #1210: `<menu>` is the browser's inline list of commands (`View` + `role="menu"`), never the
    // library `Menu` button; there is no `<popover>` element at all.
    const schema::AliasRow* menu = schema::find_alias("menu");
    check(menu != nullptr && menu->status == schema::AliasStatus::Mapped &&
              menu->target == "View" && menu->inject.size() == 1 &&
              menu->inject[0].name == "role" && menu->inject[0].value == "menu" &&
              schema::find_library_lowering("menu", "") == nullptr,
          "menu maps to a View with role menu (#1210)");
    const schema::AliasRow* popover = schema::find_alias("popover");
    check(popover != nullptr && popover->status == schema::AliasStatus::Rejected &&
              popover->issue == 0 && !popover->note.empty(),
          "there is no popover element (#1210)");
    bool popover_family_rejected = true;
    for (const char* name : {"popover", "popovertarget", "popovertargetaction", "showPopover",
                             "hidePopover", "togglePopover"}) {
        bool found = false;
        for (const schema::AliasAttr& attr : schema::common_alias_attrs()) {
            found = found || (attr.name == name && attr.kind == schema::AliasAttrKind::Reject &&
                              attr.suggestion.find("Popover") != std::string_view::npos);
        }
        popover_family_rejected = popover_family_rejected && found;
    }
    check(popover_family_rejected,
          "the browser popover attribute family is rejected with the library suggestion (#1210)");
    check(schema::find_alias("nosuchtag") == nullptr, "an unknown lowercase tag is not found");

    // Issue #1041: tags that lower onto a library component resolve through their own table.
    const schema::LibraryLowering* checkbox = schema::find_library_lowering("input", "checkbox");
    check(checkbox != nullptr && checkbox->component == "Checkbox" &&
              checkbox->import_path == "tessera-ui/Checkbox",
          "input type=checkbox lowers onto Checkbox");
    check(schema::find_library_lowering("input", "text") == nullptr &&
              schema::find_library_lowering("input", "") == nullptr,
          "a text input stays a TextInput");
    check(schema::find_library_lowering("progress", "") != nullptr &&
              schema::find_library_lowering("meter", "") != nullptr &&
              schema::find_library_lowering("details", "") != nullptr &&
              schema::find_library_lowering("input", "range") != nullptr &&
              schema::find_library_lowering("input", "radio") != nullptr,
          "progress, meter, details, range and radio lower onto library components");
    check(schema::library_lowerings().size() == 7, "seven library lowerings");
    for (const schema::LibraryLowering& lowering : schema::library_lowerings()) {
        const schema::AliasRow* row = schema::find_alias(lowering.tag);
        check(row != nullptr && row->status == schema::AliasStatus::Mapped,
              "a library lowering has a mapped alias row");
        if (row != nullptr && !lowering.type.empty()) {
            bool known_type = false;
            for (const schema::AliasTypeMap& entry : row->type_map) {
                known_type = known_type || entry.type == lowering.type;
            }
            check(known_type, "a lowered input type is in the type map");
        }
        for (const schema::LibraryAttr& attr : lowering.attrs) {
            check(!attr.rename.empty() || !attr.suggestion.empty(),
                  "a rejected library attribute has a suggestion");
            check(attr.rename.empty() || !attr.ts_type.empty(),
                  "a kept library attribute is typed");
        }
    }
    check(schema::find_alias("summary") != nullptr &&
              schema::find_alias("summary")->status == schema::AliasStatus::Mapped,
          "summary is mapped (as a child of details)");

    // Issues #1159/#1299: the svg family and defs/use are rewrite rows with typed attributes,
    // and picture/source are approximated rows onto Image.
    for (const char* tag : {"svg", "g", "path", "rect", "circle", "ellipse", "line", "polyline",
                            "polygon", "defs", "use", "picture", "source"}) {
        const std::string_view view(tag);
        const schema::AliasRow* row = schema::find_alias(tag);
        const schema::AliasRewrite* rewrite = schema::find_alias_rewrite(tag);
        const bool picture = view == "picture" || view == "source";
        const schema::AliasKind kind =
            view == "svg" ? schema::AliasKind::RewriteRoot : schema::AliasKind::Rewrite;
        check(row != nullptr && row->status == schema::AliasStatus::Partial &&
                  row->target == (picture ? "Image" : "Path") && rewrite != nullptr &&
                  rewrite->kind == kind && !rewrite->props.empty(),
              "a rewrite tag is a partial row with typed attributes");
    }
    const schema::AliasRewrite* circle = schema::find_alias_rewrite("circle");
    const auto is_radius = [](const schema::AliasRewriteProp& prop) {
        return prop.name == "r" && prop.required;
    };
    check(circle != nullptr && std::any_of(circle->props.begin(), circle->props.end(), is_radius),
          "a circle requires its radius");
    check(schema::find_alias("text")->status == schema::AliasStatus::Planned,
          "svg text stays planned");
    check(schema::find_alias("iframe")->status == schema::AliasStatus::Rejected,
          "iframe is rejected, not planned");
    const schema::AliasRow* video = schema::find_alias("video");
    check(video != nullptr && video->status == schema::AliasStatus::Mapped &&
              video->target == "Video",
          "video is mapped onto Video (#1793)");
    const schema::AliasRow* audio = schema::find_alias("audio");
    check(audio != nullptr && audio->status == schema::AliasStatus::Mapped &&
              audio->target == "AudioPlayer",
          "audio is mapped onto AudioPlayer (#1793)");
    check(schema::find_alias_rewrite("div") == nullptr && schema::alias_rewrites().size() == 13,
          "only the rewrite tags have rewrite typings");

    for (const schema::AliasRow& alias : schema::aliases()) {
        if (alias.status == schema::AliasStatus::Ignored) {
            check(alias.target.empty() && !alias.note.empty(),
                  "an ignored alias has no target and a note");
            continue;
        }
        if (alias.status == schema::AliasStatus::Planned ||
            alias.status == schema::AliasStatus::Rejected) {
            check(alias.target.empty() && !alias.alternative.empty(),
                  "a planned or rejected alias has no target and an alternative");
            continue;
        }
        const schema::ElementRow* target = schema::find_element(alias.target);
        check(target != nullptr, "a mapped alias targets an intrinsic");
        if (target == nullptr) {
            continue;
        }
        for (const schema::AliasInject& inject : alias.inject) {
            check(find_prop(target->props, inject.name) != nullptr ||
                      find_prop(schema::common_props(), inject.name) != nullptr ||
                      find_event(*target, inject.name) != nullptr,
                  "an injected alias prop exists on the target");
        }
        for (const schema::AliasAttr& attr : alias.attrs) {
            if (attr.kind == schema::AliasAttrKind::Rename) {
                check(find_prop(target->props, attr.rename) != nullptr ||
                          find_prop(schema::common_props(), attr.rename) != nullptr,
                      "a renamed alias attribute names a target prop");
            }
            if (attr.kind == schema::AliasAttrKind::ToStyle) {
                check(schema::find_style_property(attr.rename) != nullptr,
                      "a toStyle alias attribute names a style property");
            }
            if (attr.kind == schema::AliasAttrKind::ValueMap) {
                check(!attr.values.empty(), "a valueMap attribute has values");
            }
        }
        for (const schema::AliasTypeMap& entry : alias.type_map) {
            for (const schema::AliasInject& inject : entry.inject) {
                check(find_prop(target->props, inject.name) != nullptr ||
                          find_prop(schema::common_props(), inject.name) != nullptr,
                      "a typeMap injects a declared prop");
            }
        }
    }
}

} // namespace

int main() {
    test_schema_version_and_counts();
    test_element_rows();
    test_element_details();
    test_common_props_and_roles();
    test_aliases();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "schema tests passed\n";
    return 0;
}
