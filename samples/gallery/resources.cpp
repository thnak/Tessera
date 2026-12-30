// SPDX-License-Identifier: MIT

#include "resources.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <fstream>
#include <iostream>
#include <iterator>

namespace gallery {

namespace style = tessera::ui::style;

namespace {

std::optional<std::string> read_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

} // namespace

std::optional<Resources> load_resources() {
    const auto button_css = read_file(TESSERA_GALLERY_BUTTON_CSS);
    const auto icon_css = read_file(TESSERA_GALLERY_ICON_CSS);
    const auto switch_css = read_file(TESSERA_GALLERY_SWITCH_CSS);
    const auto checkbox_css = read_file(TESSERA_GALLERY_CHECKBOX_CSS);
    const auto radio_css = read_file(TESSERA_GALLERY_RADIO_CSS);
    const auto range_css = read_file(TESSERA_GALLERY_RANGE_CSS);
    const auto progress_css = read_file(TESSERA_GALLERY_PROGRESS_CSS);
    const auto disclosure_css = read_file(TESSERA_GALLERY_DISCLOSURE_CSS);
    // The stage-1 widget sheets (issue #240) share one directory.
    std::string widgets_css;
    for (const char* name : {"tabs.css",
                             "iconbutton.css",
                             "link.css",
                             "chip.css",
                             "banner.css",
                             "empty-state.css",
                             "textfield.css",
                             "list.css",
                             "breadcrumb.css",
                             "pagination.css",
                             "stat.css",
                             "descriptions.css",
                             "gauge.css",
                             "toolbar.css",
                             "sidebar.css",
                             "bottom-navigation.css",
                             "rating.css",
                             "range-slider.css",
                             "pin-input.css",
                             "accordion.css",
                             "section.css",
                             "fieldset.css",
                             "field.css",
                             "validationsummary.css",
                             "copybutton.css",
                             "stepper.css",
                             "timeline.css",
                             "table.css",
                             "tree.css",
                             "dialog.css",
                             "dialogheroheader.css",
                             "alertdialog.css",
                             "popover.css",
                             "tooltip.css",
                             "menu.css",
                             "select.css",
                             "combobox.css",
                             "multiselector.css",
                             "powersearch.css",
                             "transferlist.css",
                             "transferlistselector.css",
                             "menubar.css",
                             "statusbar.css",
                             "splitbutton.css",
                             "fab.css",
                             "complexselector.css",
                             "commandpalette.css",
                             "toast.css",
                             "calendar.css",
                             "datepicker.css",
                             "rangecalendar.css",
                             "daterangepicker.css",
                             "timepicker.css",
                             "datetimepicker.css",
                             "monthpicker.css",
                             "yearpicker.css",
                             "weekstrip.css",
                             "heatmap-calendar.css",
                             "banner-calendar.css",
                             "agenda-calendar.css",
                             "countdown.css",
                             "datagrid.css",
                             "segmented.css",
                             "aspect-ratio.css",
                             "avatar-group.css",
                             "blockquote.css",
                             "citation.css",
                             "code.css",
                             "codeblock.css",
                             "hovercard.css",
                             "kbd.css",
                             "label.css",
                             "line-clamp.css",
                             "media-theme.css",
                             "metadata-list.css",
                             "syntax-theme.css",
                             "thumbnail.css",
                             "timer.css",
                             "timestamp.css",
                             "app-bar.css",
                             "button-group.css",
                             "center.css",
                             "circle-check.css",
                             "grid.css",
                             "indicator.css",
                             "item.css",
                             "page-layout.css",
                             "overflow-list.css",
                             "resizable.css",
                             "scrollable-area.css",
                             "two-pane.css",
                             "checkbox-list.css",
                             "card-action.css",
                             "file-input.css",
                             "input-group.css",
                             "list-input.css",
                             "number-input.css",
                             "selector.css",
                             "tokenizer.css",
                             "typeahead.css",
                             "carousel.css",
                             "mobile-nav.css",
                             "nav-heading-menu.css",
                             "nav-icon.css",
                             "outline.css",
                             "page-control.css",
                             "scroll-spy.css",
                             "tab-bar-more-list.css",
                             "top-nav.css",
                             "bottomsheet.css",
                             "bottomsheet-switcher.css",
                             "drawer.css",
                             "info-tip.css",
                             "lightbox.css",
                             "tour.css",
                             "chart-marks.css",
                             "live-capsule.css",
                             "map.css",
                             "markdown.css",
                             "tree-table.css",
                             "property-grid.css",
                             "masonry.css",
                             "color-picker.css",
                             "sortable.css",
                             "kanban.css",
                             "infinite-scroll.css",
                             "pull-to-refresh.css",
                             "qrcode.css",
                             "icons/animated-icons.css",
                             "dropzone.css"}) {
        const auto sheet =
            read_file((std::string(TESSERA_GALLERY_WIDGETS_DIR) + "/" + name).c_str());
        if (!sheet) {
            std::cerr << "gallery: cannot read " << name << "\n";
            return std::nullopt;
        }
        widgets_css += *sheet + "\n";
    }
    // The display components (Badge, Divider, Card, Avatar, Skeleton, Spinner; issue #240) sit in
    // one directory, so one define names them all.
    std::string display_css;
    for (const char* name : {"badge", "status-dot", "divider", "card", "avatar", "skeleton",
                             "spinner", "chart", "layout", "visually-hidden"}) {
        const auto sheet =
            read_file((std::string(TESSERA_GALLERY_DISPLAY_CSS_DIR) + "/" + name + ".css").c_str());
        if (!sheet) {
            std::cerr << "gallery: cannot read the " << name << " library CSS\n";
            return std::nullopt;
        }
        display_css += "\n" + *sheet;
    }
    const auto safe_area_css = read_file(TESSERA_GALLERY_SAFE_AREA_CSS);
    const auto gallery_css = read_file(TESSERA_GALLERY_CSS);
    const auto form_css = read_file(TESSERA_GALLERY_FORM_CSS);
    const auto dash_css = read_file(TESSERA_GALLERY_DASH_CSS);
    const auto swatch_css = read_file(TESSERA_GALLERY_SWATCH_CSS);
    const auto lists_css = read_file(TESSERA_GALLERY_LISTS_CSS);
    const auto tables_css = read_file(TESSERA_GALLERY_TABLES_CSS);
    const auto settings_css = read_file(TESSERA_GALLERY_SETTINGS_CSS);
    const auto material_css = read_file(TESSERA_GALLERY_MATERIAL_CSS);
    const auto instrument_css = read_file(TESSERA_GALLERY_INSTRUMENT_CSS);
    const auto instrument_controls_css = read_file(TESSERA_GALLERY_INSTRUMENT_CONTROLS_CSS);
    const auto theme_json = read_file(TESSERA_GALLERY_THEME);
    const auto material_theme_json = read_file(TESSERA_GALLERY_MATERIAL_THEME);
    if (!button_css || !icon_css || !switch_css || !checkbox_css || !radio_css || !range_css ||
        !progress_css || !disclosure_css || !safe_area_css || !gallery_css || !form_css ||
        !dash_css || !swatch_css || !lists_css || !tables_css || !settings_css || !material_css ||
        !instrument_css || !instrument_controls_css || !theme_json || !material_theme_json) {
        std::cerr << "gallery: cannot read the library CSS, gallery CSS or theme asset\n";
        return std::nullopt;
    }
    const auto theme = style::parse_theme_asset(*theme_json);
    if (!theme) {
        std::cerr << "gallery: theme asset: " << theme.error().message << "\n";
        return std::nullopt;
    }
    const auto material_theme = style::parse_theme_asset(*material_theme_json);
    if (!material_theme) {
        std::cerr << "gallery: material theme asset: " << material_theme.error().message << "\n";
        return std::nullopt;
    }
    Resources resources;
    // The library sheet is the Button, Icon, Switch, Checkbox, Radio, Range, ProgressBar/Meter and
    // Details looks, plus the widget (Tabs, IconButton, Link, Chip, Banner, EmptyState) and display
    // components (one `tessera-ui` layer).
    resources.library_sheet = style::prepare_stylesheet(
        *button_css + "\n" + *icon_css + "\n" + *switch_css + "\n" + *checkbox_css + "\n" +
        *radio_css + "\n" + *range_css + "\n" + *progress_css + "\n" + *disclosure_css + "\n" +
        widgets_css + display_css);
    resources.safe_area_sheet = style::prepare_stylesheet(*safe_area_css);
    resources.gallery_sheet = style::prepare_stylesheet(*gallery_css);
    auto form_module = gallery::load_form_module(*form_css);
    if (!form_module) {
        return std::nullopt;
    }
    resources.form_module = *form_module; // the scan's scoped text, as FormPage's `styles.x`
    resources.form_sheet = style::prepare_stylesheet(resources.form_module.css);
    resources.dash_sheet = style::prepare_stylesheet(*dash_css);
    resources.swatch_sheet = style::prepare_stylesheet(*swatch_css);
    resources.lists_sheet = style::prepare_stylesheet(*lists_css);
    resources.tables_sheet = style::prepare_stylesheet(*tables_css);
    resources.settings_sheet = style::prepare_stylesheet(*settings_css);
    resources.material_sheet = style::prepare_stylesheet(*material_css);
    resources.instrument_sheet = style::prepare_stylesheet(*instrument_css);
    resources.instrument_controls_sheet = style::prepare_stylesheet(*instrument_controls_css);
    resources.theme_blob = style::serialize_theme_asset(*theme);
    resources.material_theme_blob = style::serialize_theme_asset(*material_theme);
    return resources;
}

style::CompiledStyleSheet make_sheet(const Resources& resources, const style::MediaContext& media) {
    const std::vector<style::StylesheetSource> sources{
        {"button.css", &resources.library_sheet, style::Origin::Author, true},
        {"safe-area.css", &resources.safe_area_sheet, style::Origin::Author, true},
        {"gallery.css", &resources.gallery_sheet, style::Origin::Author, false},
        {"form.module.css", &resources.form_sheet, style::Origin::Author, false},
        {"dash.css", &resources.dash_sheet, style::Origin::Author, false},
        {"swatch.css", &resources.swatch_sheet, style::Origin::Author, false},
        {"lists.css", &resources.lists_sheet, style::Origin::Author, false},
        {"tables.css", &resources.tables_sheet, style::Origin::Author, false},
        {"settings.css", &resources.settings_sheet, style::Origin::Author, false},
        {"material.css", &resources.material_sheet, style::Origin::Author, false},
        {"instrument.css", &resources.instrument_sheet, style::Origin::Author, false},
        {"instrument-controls.css", &resources.instrument_controls_sheet, style::Origin::Author,
         false},
    };
    return style::CompiledStyleSheet(sources, style::PropertyRegistry{}, media);
}

std::string root_classes(const Args& args) {
    std::string classes = "g-root";
    if (args.density == "compact") {
        classes += " g-compact";
    }
    if (args.rtl) {
        classes += " g-rtl";
    }
    if (args.text_scale == 125) {
        classes += " g-scale-125";
    } else if (args.text_scale == 150) {
        classes += " g-scale-150";
    }
    return classes;
}

} // namespace gallery
