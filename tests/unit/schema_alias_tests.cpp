// SPDX-License-Identifier: MIT

// Lowercase-tag alias and library-lowering schema checks (split from schema_tests.cpp).

#include "tessera/compiler/html_approximations.hpp"
#include "tessera/schema/intrinsics.hpp"
#include "tessera/schema/style.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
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

const schema::AliasAttr* find_attr(const schema::AliasRow& alias, std::string_view name) {
    for (const schema::AliasAttr& attr : alias.attrs) {
        if (attr.name == name) {
            return &attr;
        }
    }
    return nullptr;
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
    check(input != nullptr && input->type_map.size() == 12 && input->type_map_closed,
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
    const schema::AliasRow* group = schema::find_alias("optgroup");
    check(select != nullptr && select->status == schema::AliasStatus::Mapped &&
              schema::find_library_lowering("select", "") != nullptr,
          "select is mapped and lowers onto the library HtmlSelect (#1132)");
    check(group != nullptr && group->status == schema::AliasStatus::Planned &&
              group->issue == 1132 && !group->alternative.empty(),
          "optgroup has no mapping and an alternative");
    check(schema::find_library_lowering("input", "date") != nullptr &&
              schema::find_library_lowering("input", "time") != nullptr &&
              schema::find_library_lowering("input", "file") != nullptr,
          "date, time and file lower onto library components (#1133)");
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
    check(schema::library_lowerings().size() == 12, "twelve library lowerings");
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

    // Issues #1159/#1299: the svg family, `<text>` and defs/use are mapped rewrite rows with
    // typed attributes; picture/source are approximated rows onto Image.
    for (const char* tag : {"svg", "g", "path", "rect", "circle", "ellipse", "line", "polyline",
                            "polygon", "defs", "use", "text"}) {
        const std::string_view view(tag);
        const schema::AliasRow* row = schema::find_alias(tag);
        const schema::AliasRewrite* rewrite = schema::find_alias_rewrite(tag);
        const schema::AliasKind kind =
            view == "svg" ? schema::AliasKind::RewriteRoot : schema::AliasKind::Rewrite;
        check(row != nullptr && row->status == schema::AliasStatus::Mapped &&
                  row->target == (view == "text" ? "Text" : "Path") && rewrite != nullptr &&
                  rewrite->kind == kind && !rewrite->props.empty(),
              "an svg rewrite tag is a mapped row with typed attributes");
    }
    for (const char* tag : {"picture", "source"}) {
        const schema::AliasRow* row = schema::find_alias(tag);
        const schema::AliasRewrite* rewrite = schema::find_alias_rewrite(tag);
        check(row != nullptr && row->status == schema::AliasStatus::Partial &&
                  row->target == "Image" && rewrite != nullptr &&
                  rewrite->kind == schema::AliasKind::Rewrite && !rewrite->props.empty(),
              "a picture rewrite tag is a partial row with typed attributes");
    }
    const schema::AliasRewrite* circle = schema::find_alias_rewrite("circle");
    const auto is_radius = [](const schema::AliasRewriteProp& prop) {
        return prop.name == "r" && prop.required;
    };
    check(circle != nullptr && std::any_of(circle->props.begin(), circle->props.end(), is_radius),
          "a circle requires its radius");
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
    check(schema::find_alias_rewrite("div") == nullptr && schema::alias_rewrites().size() == 15,
          "only the rewrite tags have rewrite typings");

    // Issue #1212: the front end names each approximated tag's deviation from this list.
    std::size_t partial = 0;
    for (const schema::AliasRow& alias : schema::aliases()) {
        if (alias.status == schema::AliasStatus::Partial) {
            ++partial;
            check(std::any_of(tessera::compiler::kHtmlApproximations.begin(),
                              tessera::compiler::kHtmlApproximations.end(),
                              [&alias](const tessera::compiler::HtmlApproximation& row) {
                                  return row.tag == alias.tag && !row.deviation.empty();
                              }),
                  "a partial row names its deviation");
        }
    }
    check(partial == tessera::compiler::kHtmlApproximations.size(),
          "only partial rows are listed as approximated");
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
    test_aliases();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "schema alias tests passed\n";
    return 0;
}
