// SPDX-License-Identifier: MIT

// Lowercase HTML tag aliases (docs/specs/jsx-intrinsics-v1/html-aliases.md): the tag table of
// section 2, the attribute rewrites of section 3 and the unmapped tags of section 5. Section 5
// groups are expanded here to one row per tag so consumers need no group lookup.

#include "aliases_attrs.hpp"
#include "tables.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <string_view>

namespace tessera::schema::internal {
namespace {

using namespace alias_data;

// --- injected props -------------------------------------------------------------------------

constexpr AliasInject kInjectRoleList[] = {{"role", "list"}};
constexpr AliasInject kInjectRoleListItem[] = {{"role", "listitem"}};
// `h1`-`h6` also carry their level as `aria-level`, which the user-agent sheet sizes by.
constexpr std::string_view kHeadingNote =
    "the level is `aria-level`; the user-agent sheet sizes it";
constexpr AliasInject kInjectHeading[6][2] = {
    {{"role", "heading"}, {"aria-level", "1"}}, {{"role", "heading"}, {"aria-level", "2"}},
    {{"role", "heading"}, {"aria-level", "3"}}, {{"role", "heading"}, {"aria-level", "4"}},
    {{"role", "heading"}, {"aria-level", "5"}}, {{"role", "heading"}, {"aria-level", "6"}}};
constexpr AliasInject kInjectRoleParagraph[] = {{"role", "paragraph"}};
constexpr AliasInject kInjectRoleTable[] = {{"role", "table"}};
constexpr AliasInject kInjectRoleRow[] = {{"role", "row"}};
constexpr AliasInject kInjectRoleCell[] = {{"role", "cell"}};
constexpr AliasInject kInjectRoleColumnHeader[] = {{"role", "columnheader"}};
constexpr AliasInject kInjectRoleRowGroup[] = {{"role", "rowgroup"}};
constexpr AliasInject kInjectRoleLink[] = {{"role", "link"}};
constexpr AliasInject kInjectRoleMenu[] = {{"role", "menu"}};

// `input type="password"` injects secure; the text-ish types inject inputMode.
constexpr AliasInject kInjectSecure[] = {{"secure", "true"}};
constexpr AliasInject kInjectModeEmail[] = {{"inputMode", "email"}};
constexpr AliasInject kInjectModeTel[] = {{"inputMode", "tel"}};
constexpr AliasInject kInjectModeUrl[] = {{"inputMode", "url"}};
constexpr AliasInject kInjectModeSearch[] = {{"inputMode", "search"}};
constexpr AliasInject kInjectModeNumeric[] = {{"inputMode", "numeric"}};

// `checkbox`, `radio` and `range` inject nothing on TextInput: the element lowers onto a library
// component instead (library_lowering.cpp), so the entries only make the types known.
constexpr AliasTypeMap kInputTypeMap[] = {
    {"checkbox", {}},
    {"radio", {}},
    {"range", {}},
    {"date", {}},
    {"time", {}},
    {"file", {}},
    {"password", rows(kInjectSecure)},
    {"email", rows(kInjectModeEmail)},
    {"tel", rows(kInjectModeTel)},
    {"url", rows(kInjectModeUrl)},
    {"search", rows(kInjectModeSearch)},
    {"number", rows(kInjectModeNumeric)},
};

// --- tag table ------------------------------------------------------------------------------

// Injected default run styles of the emphasis and group A aliases (html-aliases.md section 2,
// elements-basic.md section 2.1). Grouped by tag: `alias_style_defaults` returns the contiguous
// group. These are defaults, not wrapper styles: an explicit className/style of the same property
// wins in the cascade.
constexpr AliasStyle kAliasStyles[] = {
    {"b", "font-weight", "700"},
    {"cite", "font-style", "italic"},
    {"code", "font-family", "monospace"},
    {"em", "font-style", "italic"},
    {"i", "font-style", "italic"},
    {"kbd", "font-family", "monospace"},
    {"mark", "background-color", "#ffff00"},
    {"mark", "color", "#000000"},
    {"pre", "font-family", "monospace"},
    {"pre", "white-space", "pre"},
    {"s", "text-decoration-line", "line-through"},
    {"small", "font-size", "0.83em"},
    {"strong", "font-weight", "700"},
    {"sub", "font-size", "0.83em"},
    {"sub", "vertical-align", "sub"},
    {"sup", "font-size", "0.83em"},
    {"sup", "vertical-align", "super"},
    {"u", "text-decoration-line", "underline"},
};

// Section 5 alternatives, one text per group.
constexpr std::string_view kAltSelect =
    "Planned (#1132; the popup waits for ADR-081). Until then `RadioGroup` with `Radio`s";
// The reason of every rejected row (ADR-059 owner answer 5): it names what the tag would need.
constexpr std::string_view kRejectedWebEngine =
    "it needs a web engine or a JavaScript runtime (ADR-024, ADR-059)";
constexpr std::string_view kSvgNote =
    "written inside an `<svg viewBox>`, which the front-end rewrite folds onto `Path` layers; "
    "elsewhere it is TESSERA_JSX_SUBSET_HTML_TAG";
constexpr std::string_view kSvgDefsNote =
    "written inside an `<svg viewBox>`; `<use>` expands a `<defs>` definition into the path "
    "layers; elsewhere it is TESSERA_JSX_SUBSET_HTML_TAG";
constexpr std::string_view kSvgTextNote =
    "written inside an `<svg viewBox>`, mapped to a positioned host `Text` with a baseline "
    "offset; elsewhere it is TESSERA_JSX_SUBSET_HTML_TAG";
constexpr std::string_view kPictureNote =
    "rewritten to its `<img>` with the structured `sources` groups (html-aliases.md section 5.1); "
    "`<picture>` takes only `key` as its own attribute";
constexpr std::string_view kSourceNote =
    "written inside a `<picture>`, lowered into the `<img>`'s `sources` groups; elsewhere it is "
    "TESSERA_JSX_SUBSET_HTML_TAG";
constexpr std::string_view kAltMedia = "`CustomElement`";
constexpr std::string_view kAltPopoverElement =
    "There is no `<popover>` element: `popover` is an attribute; use the library `Popover` "
    "component over `<Overlay>` (issue #1210)";
constexpr std::string_view kAltDocument =
    "None: the app shell, `tessera.json` and `import \"./file.css\"` replace them";

constexpr std::string_view kIgnoredDocument =
    "a document tag has no effect inside a component; its children are kept (issue #1209)";
constexpr std::string_view kRejectedCanvas = "there is no imperative drawing surface in V1";
constexpr std::string_view kRejectedNoscript =
    "there is no scripting-disabled state to render for (ADR-059)";
constexpr std::string_view kRejectedTemplate =
    "an inert fragment has no meaning here; a component or a fragment is the reusable markup "
    "(ADR-059)";
constexpr std::string_view kRejectedSlot =
    "it is the shadow-DOM slot; a component takes its content as `children` (ADR-059)";
// `popover` is an attribute in a browser, never an element: there is no tag to implement, however
// long one waits (#1210). The attributes are rejected on every element the same way.
constexpr std::string_view kRejectedPopover =
    "there is no `<popover>` element; `popover` is a browser attribute, and the library `Popover` "
    "component over `<Overlay>` is the mapping (issue #1210)";

// A row with no injected props, attribute rewrites or type map.
constexpr AliasRow plain(std::string_view tag, std::string_view target, AliasStatus status,
                         std::string_view note) {
    return AliasRow{tag, target, status, {}, {}, {}, false, "", note};
}

// A `View` carrier of a table tag with its injected roles and attribute rewrites.
constexpr AliasRow carrier(std::string_view tag, AliasStatus status,
                           std::span<const AliasInject> inject, std::span<const AliasAttr> attrs,
                           std::string_view note) {
    return AliasRow{tag, "View", status, inject, attrs, {}, false, "", note};
}

constexpr AliasRow kAliases[] = {
    // Section 2: mapped and partial.
    {"div", "View", AliasStatus::Mapped, {}, {}, {}, false, "", ""},
    {"section", "View", AliasStatus::Mapped, {}, {}, {}, false, "", ""},
    {"article", "View", AliasStatus::Mapped, {}, {}, {}, false, "", ""},
    {"main", "View", AliasStatus::Mapped, {}, {}, {}, false, "", ""},
    {"header", "View", AliasStatus::Mapped, {}, {}, {}, false, "", ""},
    {"footer", "View", AliasStatus::Mapped, {}, {}, {}, false, "", ""},
    plain("nav", "View", AliasStatus::Mapped,
          "landmark roles are not in the accessibility role list, so none is injected"),
    plain("aside", "View", AliasStatus::Mapped,
          "landmark roles are not in the accessibility role list, so none is injected"),
    {"figure", "View", AliasStatus::Mapped, {}, {}, {}, false, "", ""},
    {"ul",
     "View",
     AliasStatus::Mapped,
     rows(kInjectRoleList),
     {},
     {},
     false,
     "",
     "the user-agent sheet gives the list its marker type"},
    {"ol",
     "View",
     AliasStatus::Mapped,
     rows(kInjectRoleList),
     rows(kOrderedListAttrs),
     {},
     false,
     "",
     "`start` and `reversed` number the items; `::marker` and counters are not modelled"},
    {"li",
     "View",
     AliasStatus::Mapped,
     rows(kInjectRoleListItem),
     rows(kListItemAttrs),
     {},
     false,
     "",
     "`value` resets the counter"},
    {"menu",
     "View",
     AliasStatus::Mapped,
     rows(kInjectRoleMenu),
     {},
     {},
     false,
     "",
     "a browser `<menu>` is an inline list of commands (the library `Menu` is the button that "
     "opens one in an overlay); items are `role=\"menuitem\"` rows"},
    {"span", "Text", AliasStatus::Mapped, {}, {}, {}, false, "", ""},
    plain("b", "Text", AliasStatus::Mapped, "inline span; injects font-weight: 700"),
    plain("strong", "Text", AliasStatus::Mapped, "inline span; injects font-weight: 700"),
    plain("i", "Text", AliasStatus::Mapped, "inline span; injects font-style: italic"),
    plain("em", "Text", AliasStatus::Mapped, "inline span; injects font-style: italic"),
    plain("code", "Text", AliasStatus::Mapped,
          "inline span; injects font-family: monospace (a span keeps the paragraph's family, so no "
          "metric change)"),
    {"p", "Text", AliasStatus::Mapped, rows(kInjectRoleParagraph), {}, {}, false, "", ""},
    {"label",
     "Text",
     AliasStatus::Mapped,
     {},
     rows(kLabelAttrs),
     {},
     false,
     "",
     "`htmlFor` forwards focus and activation to the control with that id"},
    {"figcaption", "Text", AliasStatus::Mapped, {}, {}, {}, false, "", ""},
    // clang-format off
    {"h1", "Text", AliasStatus::Mapped, rows(kInjectHeading[0]), {}, {}, false, "", kHeadingNote},
    {"h2", "Text", AliasStatus::Mapped, rows(kInjectHeading[1]), {}, {}, false, "", kHeadingNote},
    {"h3", "Text", AliasStatus::Mapped, rows(kInjectHeading[2]), {}, {}, false, "", kHeadingNote},
    {"h4", "Text", AliasStatus::Mapped, rows(kInjectHeading[3]), {}, {}, false, "", kHeadingNote},
    {"h5", "Text", AliasStatus::Mapped, rows(kInjectHeading[4]), {}, {}, false, "", kHeadingNote},
    {"h6", "Text", AliasStatus::Mapped, rows(kInjectHeading[5]), {}, {}, false, "", kHeadingNote},
    // clang-format on
    {"a",
     "Text",
     AliasStatus::Mapped,
     rows(kInjectRoleLink),
     rows(kAnchorAttrs),
     {},
     false,
     "",
     "`href` is an internal route path or an external URL (shell service); `target` and `rel` "
     "are dropped"},
    {"button",
     "Button",
     AliasStatus::Mapped,
     {},
     rows(kButtonAttrs),
     {},
     false,
     "",
     "`type=\"button\"` is accepted and dropped; `submit`/`reset` click the enclosing `form` "
     "(a `form::` click action, no `onClick` alongside)"},
    {"input",
     "TextInput",
     AliasStatus::Mapped,
     {},
     rows(kInputAttrs),
     rows(kInputTypeMap),
     true,
     "",
     "`type` must be a string literal and is removed; [Q19] `autoComplete` tokens"},
    {"textarea", "TextArea", AliasStatus::Mapped, {}, rows(kTextAreaAttrs), {}, false, "", ""},
    {"img", "Image", AliasStatus::Mapped, {}, rows(kImgAttrs), {}, false, "", ""},
    // `<video>` and `<audio>` (docs/specs/media-components-v1.md section 3.2; #1301, #1793):
    // lower onto the `Video` / `AudioPlayer` media components; `src` and `<source>` children build
    // `sources`, `width`/`height` become layout size, `currentTime` -> `position`, `defaultMuted`
    // -> uncontrolled `muted`, ignored attributes get one diagnostic each.
    {"video",
     "Video",
     AliasStatus::Mapped,
     {},
     rows(kMediaAttrs),
     {},
     false,
     "",
     "lowers onto the `Video` media component; sources come from `src` or `<source>` children"},
    {"audio",
     "AudioPlayer",
     AliasStatus::Mapped,
     {},
     rows(kMediaAttrs),
     {},
     false,
     "",
     "lowers onto the `AudioPlayer` media component; sources come from `src` or `<source>` "
     "children"},
    plain("u", "Text", AliasStatus::Mapped, "inline span; injects text-decoration-line: underline"),
    plain("s", "Text", AliasStatus::Mapped,
          "inline span; injects text-decoration-line: line-through"),
    plain("small", "Text", AliasStatus::Mapped,
          "inline span; injects font-size: 0.83em, a size run inside a `Text`"),
    plain("mark", "Text", AliasStatus::Mapped,
          "inline span; injects a yellow background and black text"),
    plain("kbd", "Text", AliasStatus::Mapped,
          "inline span; injects font-family: monospace (a span keeps the paragraph's family, so no "
          "metric change)"),
    plain("sub", "Text", AliasStatus::Mapped,
          "inline span; injects vertical-align: sub and font-size: 0.83em, a size run inside a "
          "`Text`"),
    plain("sup", "Text", AliasStatus::Mapped,
          "inline span; injects vertical-align: super and font-size: 0.83em, a size run inside a "
          "`Text`"),
    plain("abbr", "Text", AliasStatus::Mapped,
          "inline span; `title` is rejected, so no dotted underline"),
    plain("cite", "Text", AliasStatus::Mapped, "inline span; injects font-style: italic"),
    plain("q", "Text", AliasStatus::Mapped,
          "inline span; lowering wraps the content in the curly quotes a browser draws"),
    plain("br", "Text", AliasStatus::Mapped,
          "void; inside a `Text` it is a forced line break, as a node of its own it is an empty "
          "`Text`"),
    plain("hr", "View", AliasStatus::Mapped, "void; the user-agent sheet draws the 2px inset rule"),
    plain("pre", "Text", AliasStatus::Mapped,
          "injects white-space: pre and font-family: monospace; the user-agent sheet makes it a "
          "block"),
    plain("blockquote", "View", AliasStatus::Mapped,
          "the user-agent sheet gives it the 1em 40px margin"),
    // Tables (issue #543): `View` carriers; the user-agent sheet gives each its `display` value.
    // clang-format off
    carrier("table", AliasStatus::Mapped, rows(kInjectRoleTable), {},
            "the user-agent sheet makes it `display: table`; the layout engine lays out the tree below it"),
    carrier("thead", AliasStatus::Mapped, rows(kInjectRoleRowGroup), {}, "`display: table-header-group`; shown above the body"),
    carrier("tbody", AliasStatus::Mapped, rows(kInjectRoleRowGroup), {}, "`display: table-row-group`"),
    carrier("tfoot", AliasStatus::Mapped, rows(kInjectRoleRowGroup), {}, "`display: table-footer-group`; shown below the body"),
    carrier("tr", AliasStatus::Mapped, rows(kInjectRoleRow), {}, "`display: table-row`"),
    carrier("td", AliasStatus::Mapped, rows(kInjectRoleCell), rows(kCellAttrs),
            "`display: table-cell`; `colSpan` and `rowSpan` become `aria-colspan` and `aria-rowspan`"),
    carrier("th", AliasStatus::Mapped, rows(kInjectRoleColumnHeader), rows(kHeaderCellAttrs),
            "as `td`, bold and centred by the user-agent sheet; `scope=\"row\"` is a row header"),
    carrier("caption", AliasStatus::Mapped, {}, {},
            "`display: table-caption`; `caption-side` puts it above or below the grid"),
    carrier("colgroup", AliasStatus::Mapped, {}, rows(kColumnAttrs),
            "`display: table-column-group`; takes no space of its own"),
    carrier("col", AliasStatus::Mapped, {}, rows(kColumnAttrs),
            "`display: table-column`; its `width` sizes the column"),
    // clang-format on

    // Group E (issue #1041): the carrier is a `View`; lowering resolves each tag to the imported
    // library component of library_lowering.cpp.
    plain("progress", "View", AliasStatus::Mapped,
          "lowers onto the library `ProgressBar` (`value`, `max` are integers; `max` defaults to "
          "100)"),
    plain("meter", "View", AliasStatus::Mapped,
          "lowers onto the library `Meter` (integer `value`, `min`, `max`, `low`, `high`, "
          "`optimum`)"),
    plain("details", "View", AliasStatus::Mapped,
          "lowers onto the library `Details`; the first `summary` child with static text is its "
          "summary"),
    plain("form", "View", AliasStatus::Mapped,
          "lowers onto the library `Form` (`onSubmit` runs after a successful submit); a `button "
          "type=\"submit\"|\"reset\"` inside it submits or resets its controller"),
    plain("dialog", "View", AliasStatus::Mapped,
          "lowers onto the library `Dialog` as a modal (ADR-081): `open` controls it, `aria-label` "
          "becomes its `title`, `onClose` reports Escape, Back and the close button; a press "
          "outside does not dismiss"),
    plain("select", "View", AliasStatus::Mapped,
          "lowers onto the library adapter `HtmlSelect` (the value is the option's string)"),
    plain("option", "View", AliasStatus::Mapped,
          "only as a child of `select` (`value`, `disabled`, `key`; text content)"),
    plain("summary", "View", AliasStatus::Mapped,
          "only as a child of `details`; a `summary` anywhere else is TESSERA_IR_UNSUPPORTED"),

    // Section 5.1: the svg rewrite. Only written inside an `<svg viewBox>`, folded onto `Path` by a
    // front-end pass; the row types the attributes that pass reads (#1159).
    // clang-format off
    {"svg", "Path", AliasStatus::Mapped, {}, {}, {}, false, "", kSvgNote},
    {"g", "Path", AliasStatus::Mapped, {}, {}, {}, false, "", kSvgNote},
    {"circle", "Path", AliasStatus::Mapped, {}, {}, {}, false, "", kSvgNote},
    {"rect", "Path", AliasStatus::Mapped, {}, {}, {}, false, "", kSvgNote},
    {"line", "Path", AliasStatus::Mapped, {}, {}, {}, false, "", kSvgNote},
    {"polyline", "Path", AliasStatus::Mapped, {}, {}, {}, false, "", kSvgNote},
    {"polygon", "Path", AliasStatus::Mapped, {}, {}, {}, false, "", kSvgNote},
    {"ellipse", "Path", AliasStatus::Mapped, {}, {}, {}, false, "", kSvgNote},
    {"path", "Path", AliasStatus::Mapped, {}, {}, {}, false, "", kSvgNote},
    {"defs", "Path", AliasStatus::Mapped, {}, {}, {}, false, "", kSvgDefsNote},
    {"use", "Path", AliasStatus::Mapped, {}, {}, {}, false, "", kSvgDefsNote},
    {"text", "Text", AliasStatus::Mapped, {}, {}, {}, false, "", kSvgTextNote},
    {"picture", "Image", AliasStatus::Partial, {}, {}, {}, false, "", kPictureNote},
    {"source", "Image", AliasStatus::Partial, {}, {}, {}, false, "", kSourceNote},
    // clang-format on

    // Section 5: no mapping.
    {"optgroup", "", AliasStatus::Planned, {}, {}, {}, false, kAltSelect, "", 1132},
    {"datalist", "", AliasStatus::Planned, {}, {}, {}, false, kAltSelect, "", 1132},
    {"canvas", "", AliasStatus::Rejected, {}, {}, {}, false, kAltMedia, kRejectedCanvas, 0},
    {"iframe", "", AliasStatus::Rejected, {}, {}, {}, false, kAltMedia, kRejectedWebEngine, 0},
    {"embed", "", AliasStatus::Rejected, {}, {}, {}, false, kAltMedia, kRejectedWebEngine, 0},
    {"object", "", AliasStatus::Rejected, {}, {}, {}, false, kAltMedia, kRejectedWebEngine, 0},
    {"track", "", AliasStatus::Planned, {}, {}, {}, false, kAltMedia, "", 1908},
    {"popover",
     "",
     AliasStatus::Rejected,
     {},
     {},
     {},
     false,
     kAltPopoverElement,
     kRejectedPopover,
     0},
    {"html", "", AliasStatus::Ignored, {}, {}, {}, false, "", kIgnoredDocument, 0},
    {"head", "", AliasStatus::Ignored, {}, {}, {}, false, "", kIgnoredDocument, 0},
    {"body", "", AliasStatus::Ignored, {}, {}, {}, false, "", kIgnoredDocument, 0},
    {"title", "", AliasStatus::Planned, {}, {}, {}, false, kAltDocument, "", 1209},
    {"meta", "", AliasStatus::Ignored, {}, {}, {}, false, "", kIgnoredDocument, 0},
    {"link", "", AliasStatus::Ignored, {}, {}, {}, false, "", kIgnoredDocument, 0},
    {"script", "", AliasStatus::Rejected, {}, {}, {}, false, kAltDocument, kRejectedWebEngine, 0},
    {"style", "", AliasStatus::Planned, {}, {}, {}, false, kAltDocument, "", 1209},
    {"base", "", AliasStatus::Ignored, {}, {}, {}, false, "", kIgnoredDocument, 0},
    {"noscript", "", AliasStatus::Rejected, {}, {}, {}, false, kAltDocument, kRejectedNoscript, 0},
    {"template", "", AliasStatus::Rejected, {}, {}, {}, false, kAltDocument, kRejectedTemplate, 0},
    {"slot", "", AliasStatus::Rejected, {}, {}, {}, false, kAltDocument, kRejectedSlot, 0},
};

// The typed attributes of the rewrite tags, one row per rewrite row above (#1159/#1299).
constexpr AliasRewrite kAliasRewrites[] = {
    {"svg", AliasKind::RewriteRoot, std::span<const AliasRewriteProp>(kSvgRoot)},
    {"g", AliasKind::Rewrite, std::span<const AliasRewriteProp>(kSvgGroup)},
    {"circle", AliasKind::Rewrite, std::span<const AliasRewriteProp>(kSvgCircle)},
    {"rect", AliasKind::Rewrite, std::span<const AliasRewriteProp>(kSvgRect)},
    {"line", AliasKind::Rewrite, std::span<const AliasRewriteProp>(kSvgLine)},
    {"polyline", AliasKind::Rewrite, std::span<const AliasRewriteProp>(kSvgPoints)},
    {"polygon", AliasKind::Rewrite, std::span<const AliasRewriteProp>(kSvgPoints)},
    {"ellipse", AliasKind::Rewrite, std::span<const AliasRewriteProp>(kSvgEllipse)},
    {"path", AliasKind::Rewrite, std::span<const AliasRewriteProp>(kSvgPath)},
    {"defs", AliasKind::Rewrite, std::span<const AliasRewriteProp>(kSvgGroupProps)},
    {"use", AliasKind::Rewrite, std::span<const AliasRewriteProp>(kSvgUse)},
    {"text", AliasKind::Rewrite, std::span<const AliasRewriteProp>(kSvgText)},
    {"picture", AliasKind::Rewrite, std::span<const AliasRewriteProp>(kPictureProps)},
    {"source", AliasKind::Rewrite, std::span<const AliasRewriteProp>(kSourceProps)},
    {"option", AliasKind::Rewrite, std::span<const AliasRewriteProp>(kOptionProps)},
};

constexpr bool alias_rewrites_are_valid(std::span<const AliasRewrite> list) {
    for (const AliasRewrite& rewrite : list) {
        if (rewrite.props.empty() || rewrite.kind == AliasKind::Element) {
            return false;
        }
    }
    return true;
}

static_assert(alias_rewrites_are_valid(kAliasRewrites), "a rewrite row types its attributes");

constexpr bool alias_rows_are_valid(std::span<const AliasRow> list) {
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].tag.empty()) {
            return false;
        }
        const AliasRow& row = list[i];
        if (row.status == AliasStatus::Planned || row.status == AliasStatus::Rejected) {
            if (!row.target.empty() || row.alternative.empty()) {
                return false;
            }
            // ADR-059 section 1: a planned tag names its issue, a rejected tag names its reason.
            if (row.status == AliasStatus::Planned ? row.issue == 0
                                                   : row.issue != 0 || row.note.empty()) {
                return false;
            }
        } else if (row.status == AliasStatus::Ignored) {
            if (!row.target.empty() || row.issue != 0 || row.note.empty()) {
                return false;
            }
        } else if (row.target.empty() || row.issue != 0) {
            return false;
        }
        for (std::size_t j = i + 1; j < list.size(); ++j) {
            if (list[i].tag == list[j].tag) {
                return false;
            }
        }
    }
    return true;
}

static_assert(alias_rows_are_valid(kAliases), "alias rows are unique and well-formed");
// html-aliases.md section 2 (68 mapped or partial tags: the 12 svg rewrite rows, `picture`/
// `source`, `menu` joined at #1210, `video`/`audio` media components at #1793) and section 5 (33
// unmapped tags).
static_assert(std::size(kAliases) == 101, "68 mapped or partial tags plus 33 unmapped tags");

constexpr bool alias_styles_are_grouped(std::span<const AliasStyle> list) {
    for (std::size_t i = 1; i < list.size(); ++i) {
        if (list[i].tag < list[i - 1].tag) {
            return false;
        }
    }
    return true;
}

static_assert(alias_styles_are_grouped(std::span<const AliasStyle>(kAliasStyles)),
              "alias style defaults are grouped by tag for the subspan lookup");
static_assert(std::size(kAliasStyles) == 18, "emphasis and group A default styles");

} // namespace

std::span<const AliasRewrite> alias_rewrite_table() {
    return kAliasRewrites;
}

std::span<const AliasRow> alias_table() {
    return kAliases;
}

std::span<const AliasStyle> alias_style_table() {
    return std::span<const AliasStyle>(kAliasStyles);
}

} // namespace tessera::schema::internal
