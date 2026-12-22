// SPDX-License-Identifier: MIT

// The Switch, Checkbox, Radio, Tabs, IconButton, Link, Chip, Banner, EmptyState and display (Badge,
// Divider, Card, Avatar, Skeleton, Spinner) looks (issue #240): each stylesheet compiles with no
// diagnostics, reads only tokens every Instrument theme defines, names no color literal (so every
// theme and the high-contrast theme restyle it), and has a rule for every class its component sets.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace style = tessera::ui::style;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "library_controls_style: " << message << "\n";
        ++failures;
    }
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    tessera::testing::TextBuilder text;
    text << in.rdbuf();
    return text.str();
}

// The header comments cite issue numbers ("#240"), which are not colors.
std::string strip_comments(std::string css) {
    for (std::size_t at = css.find("/*"); at != std::string::npos; at = css.find("/*")) {
        const std::size_t end = css.find("*/", at + 2);
        css.erase(at, end == std::string::npos ? std::string::npos : end + 2 - at);
    }
    return css;
}

std::set<std::string> var_names(const std::string& css) {
    std::set<std::string> names;
    for (std::size_t at = css.find("var(--"); at != std::string::npos;
         at = css.find("var(--", at + 1)) {
        const std::size_t start = at + 4;
        const std::string name = css.substr(start, css.find_first_of("),", start) - start);
        if (css[start + name.size()] == ',') {
            continue; // a variable with a fallback is optional
        }
        // `--tessera-*` signals are published by the engine (like `--tessera-dir-sign`), not theme
        // tokens, so they are not required in every theme.
        if (name.rfind("--tessera-", 0) != 0) {
            names.insert(name);
        }
    }
    return names;
}

struct Sheet {
    const char* file;
    std::vector<const char*> selectors;
    std::size_t min_tokens = 8; // a small look (a track and a fill) reads fewer tokens
};

} // namespace

int main() {
    const auto theme_asset = style::parse_theme_asset(read_file(TESSERA_INSTRUMENT_THEME));
    check(theme_asset.has_value(), "the Instrument theme parses");
    if (!theme_asset) {
        return 1;
    }
    const std::vector<Sheet> sheets{
        {"switch.css",
         {".tsw ", ".tsw-track", ".tsw-thumb", ".tsw-on .tsw-track", ".tsw-on .tsw-thumb",
          ".tsw-label", ".tsw:focus-visible", ".tsw-on:hover", ".tsw-off:hover", ".tsw-disabled"}},
        {"checkbox.css",
         {".tchk ", ".tchk-box", ".tchk-on .tchk-box", ".tchk-mixed .tchk-box", ".tchk-bar",
          ".tchk-label", ".tchk:focus-visible", ".tchk:hover", ".tchk-disabled"}},
        {"radio.css",
         {".trg ", ".trad ", ".trad-dot", ".trad-on .trad-dot", ".trad-mark", ".trad-label",
          ".trad:focus-visible", ".trad:hover", ".trad-disabled"}},
        {"range.css",
         {".trng ", ".trng-track", ".trng-fill", ".trng-rest", ".trng-thumb", ".trng:focus-visible",
          ".trng:hover"},
         6},
        {"progress.css",
         {".tprg-track", ".tprg-fill", ".tprg-rest", ".tmtr-track", ".tmtr-fill", ".tmtr-good",
          ".tmtr-warn", ".tmtr-bad"},
         4},
        {"tabs.css",
         {".ttabs ", ".ttabs-horizontal", ".ttabs-vertical", ".ttabs-vertical .ttab",
          ".ttabs-vertical .ttab-on", ".ttab ", ".ttab-on", ".ttab:hover", ".ttab:focus-visible",
          ".ttab-disabled", ".ttabs-panel"}},
        {"iconbutton.css",
         {".tibtn ", ".tibtn-sm", ".tibtn-ghost", ".tibtn-secondary", ".tibtn-primary",
          ".tibtn-danger", ".tibtn:focus-visible", ".tibtn-primary:hover", ".tibtn-secondary:hover",
          ".tibtn-danger:hover", ".tibtn-disabled"}},
        {"link.css",
         {".tlnk ", ".tlnk-label", ".tlnk:focus-visible", ".tlnk:hover", ".tlnk-disabled"},
         6},
        {"chip.css",
         {".tchip ", ".tchip-off", ".tchip-on", ".tchip-main:focus-visible", ".tchip-off:hover",
          ".tchip-on:hover", ".tchip-remove", ".tchip-disabled"}},
        {"banner.css",
         {".tbn ", ".tbn-body", ".tbn-action", ".tbn-info", ".tbn-success", ".tbn-warning",
          ".tbn-danger"}},
        {"empty-state.css", {".tes ", ".tes-icon", ".tes-title", ".tes-body"}},
        {"textfield.css",
         {".ttf ", ".ttf-label", ".ttf-input", ".ttf-area", ".ttf-input:focus-visible",
          ".ttf-invalid .ttf-input", ".ttf-help", ".ttf-error", ".ttf-disabled"}},
        {"list.css", {".tlst ", ".tli ", ".tli-on", ".tli-off"}},
        {"layout.css",
         {".thd ", ".thd-1", ".thd-2", ".thd-3", ".tspc", ".tstk-column", ".tstk-row",
          ".tstk-gap-none", ".tstk-gap-sm", ".tstk-gap-md", ".tstk-gap-lg", ".tstk-align-center",
          "Spacer,", "Stack {"},
         6},
        {"visually-hidden.css", {".tvh "}, 0},
        {"badge.css", {".tbdg ", ".tbdg-accent", ".tbdg-success", ".tbdg-warning", ".tbdg-danger"}},
        {"divider.css", {".tdiv ", ".tdiv-horizontal", ".tdiv-vertical"}, 3},
        {"card.css", {".tcard ", ".tcard-flat", ".tcard-title", ".tcard-body"}},
        {"avatar.css", {".tav ", ".tav-sm", ".tav-md", ".tav-lg"}},
        {"skeleton.css", {".tsk ", ".tsk-text", ".tsk-rect", ".tsk-circle"}, 2},
        {"spinner.css", {".tspn ", ".tspn-sm", ".tspn-md"}, 1},
        {"chart.css",
         {".tchart-s1", ".tchart-s4", ".tbarchart ", ".tchart-axis-y", ".tchart-grid",
          ".tchart-gridline", ".tbar ", ".tbar-fill", ".tbar-rest", ".tbar-label",
          ".tchart-legend ", ".tchart-swatch"},
         3},
        {"disclosure.css",
         {".tdet ", ".tdet-summary", ".tdet-open .tdet-summary", ".tdet-body",
          ".tdet-summary:focus-visible"}},
        {"breadcrumb.css", {".tbc", ".tbc-list", ".tbc-item", ".tbc-link", ".tbc-current"}},
        {"pagination.css", {".tpg", ".tpg-btn", ".tpg-off", ".tpg-nav", ".tpg-on"}},
        {"stat.css",
         {".tstat", ".tstat-label", ".tstat-value", ".tstat-delta", ".tstat-delta-neutral"}},
        {"descriptions.css",
         {".tdesc", ".tdesc-plain", ".tdesc-bordered", ".tdesc-item", ".tdesc-inline"}},
        {"gauge.css", {".tgau", ".tgau-readout", ".tgau-box", ".tgau-zone", ".tgau-track"}},
        {"toolbar.css", {".ttb", ".ttb-group", ".ttb-sep"}},
        {"sidebar.css",
         {".tsb", ".tsb-expanded", ".tsb-collapsed", ".tsbg", ".tsbg-caption", ".tsbi-level-3",
          ".tsbi-count", ".tsb-collapsed .tsbi-bare .tsbi-label"}},
        {"bottom-navigation.css", {".tbnav", ".tbni", ".tbni-on", ".tbni-disabled"}},
        {"app-bar.css", {".tappbar", ".tappbar-title", ".tappbar-actions"}},
        {"rating.css", {".trt", ".trt-star", ".trt-half", ".trt-glyph", ".trt-glyph-r"}, 4},
        {"range-slider.css", {".trs", ".trs-track", ".trs-fill", ".trs-rest", ".trs-thumb"}, 4},
        {"pin-input.css", {".tpin", ".tpin-row", ".tpin-cell", ".tpin-input", ".tpin-invalid"}},
        {"accordion.css", {".tacc", ".tacc-bordered", ".tacc-flush", ".tacc-item", ".tacc-header"}},
        {"section.css", {".tsec", ".tsec-header", ".tsec-divided", ".tsec-text", ".tsec-title"}},
        {"fieldset.css", {".tfs", ".tfs-legend", ".tfs-description", ".tfs-body", ".tfs-disabled"}},
        {"validationsummary.css", {".tvs", ".tvs-title", ".tvs-list", ".tvs-item", ".tvs-link"}},
        {"copybutton.css", {".tcb-root", ".tcb", ".tcb-sm", ".tcb-ghost", ".tcb-secondary"}},
        {"stepper.css", {".tstp", ".tstp-horizontal", ".tstp-vertical", ".tstep", ".tstep-rail"}},
        {"timeline.css", {".ttl", ".ttl-item", ".ttl-rail", ".ttl-marker", ".ttl-marker-accent"}},
        {"table.css", {".ttbl", ".ttbl-caption", ".ttbl-row", ".ttbl-row-head", ".ttbl-row-alt"}},
        {"tree.css", {".ttree", ".ttree-node", ".ttree-row", ".ttree-row-on", ".ttree-twisty"}},
        {"markdown.css",
         {".tmd ", ".tmd-flow", ".tmd .thd-4", ".tmd-list", ".tmd-list-item", ".tmd-marker",
          ".tmd-strong", ".tmd-em", ".tmd-link", ".tmd-image"}},
        {"media.css",
         {".tmed ", ".tmed-video", ".tmed-surface", ".tmed-poster", ".tmed-error", ".tmed-controls",
          ".tmed-over", ".tmed-playing", ".tmed-btn", ".tmed-icon", ".tmed-seek", ".tmed-track",
          ".tmed-buffered", ".tmed-fill", ".tmed-thumb", ".tmed-time", ".tmed-volume-bar"}},
    };
    for (const Sheet& entry : sheets) {
        const std::string name = entry.file;
        const std::string css = read_file(std::string(TESSERA_LIBRARY_DIR) + "/" + name);
        check(!css.empty(), name + " is readable");
        const style::CompiledStyleSheet sheet = style::compile_stylesheet(css);
        check(sheet.diagnostics().empty(), name + " compiles with no diagnostics");
        for (const style::StyleDiagnostic& diagnostic : sheet.diagnostics()) {
            tessera::testing::err()
                << "  " << diagnostic.property << ": " << diagnostic.message << "\n";
        }
        const std::string rules = strip_comments(css);
        check(rules.find("rgb(") == std::string::npos && rules.find('#') == std::string::npos,
              name + " names no color literal");
        const std::set<std::string> names = var_names(css);
        check(names.size() >= entry.min_tokens, name + " reads theme tokens");
        for (const char* id : {"instrument-light", "instrument-dark", "instrument-high-contrast"}) {
            const style::Theme* theme = theme_asset->find(id);
            check(theme != nullptr, std::string(id) + " exists");
            for (const std::string& token : names) {
                check(theme != nullptr && theme->find(token) != nullptr,
                      std::string(id) + " defines " + token + " (" + name + ")");
            }
        }
        for (const char* selector : entry.selectors) {
            check(css.find(selector) != std::string::npos, name + ": a rule for " + selector);
        }
    }
    // Derived role and size tokens (issue #618, ADR-064 item 6): controls read the size tokens,
    // disabled states use --opacity-disabled, focus rings use --focus-ring-width/offset, and a
    // hover/active state paints a token, not an opacity dip (spec 6.1: hover opacity is invisible
    // on a solid fill and in high contrast).
    for (const Sheet& entry : sheets) {
        const std::string rules =
            strip_comments(read_file(std::string(TESSERA_LIBRARY_DIR) + "/" + entry.file));
        check(rules.find("box-shadow: 0px 0px 0px 2px var(--focus-ring)") == std::string::npos,
              std::string(entry.file) + " uses the focus-ring width token");
        check(rules.find("opacity: 0.92;") == std::string::npos,
              std::string(entry.file) + " has no opacity hover");
    }
    struct TokenCheck {
        const char* file;
        std::vector<const char*> tokens;
    };
    const std::vector<TokenCheck> token_checks{
        {"switch.css",
         {"var(--size-switch-width)", "var(--size-switch-height)", "var(--size-switch-thumb)",
          "var(--accent-hover)", "var(--accent-pressed)", "var(--surface-hover)",
          "var(--surface-pressed)", "var(--opacity-disabled)", "var(--focus-ring-width)",
          "var(--focus-ring-offset)"}},
        {"checkbox.css",
         {"var(--size-checkbox)", "var(--accent-hover)", "var(--accent-pressed)",
          "var(--surface-hover)", "var(--surface-pressed)", "var(--opacity-disabled)",
          "var(--focus-ring-width)", "var(--focus-ring-offset)"}},
        {"radio.css",
         {"var(--size-checkbox)", "var(--accent-hover)", "var(--accent-pressed)",
          "var(--surface-hover)", "var(--surface-pressed)", "var(--opacity-disabled)",
          "var(--focus-ring-width)", "var(--focus-ring-offset)"}},
        {"range.css",
         {"var(--size-slider-track)", "var(--size-slider-thumb)", "var(--accent-hover)",
          "var(--accent-pressed)", "var(--surface-hover)", "var(--surface-pressed)",
          "var(--opacity-disabled)", "var(--focus-ring-width)", "var(--focus-ring-offset)"}},
        {"range-slider.css",
         {"var(--size-slider-track)", "var(--size-slider-thumb)", "var(--accent-hover)",
          "var(--accent-pressed)", "var(--surface-hover)", "var(--surface-pressed)",
          "var(--opacity-disabled)", "var(--focus-ring-width)", "var(--focus-ring-offset)"}},
        {"icon.css", {"var(--size-icon-sm)", "var(--size-icon-md)"}},
        {"sidebar.css", {"var(--size-sidebar)", "var(--surface-hover)", "var(--opacity-disabled)"}},
        {"bottom-navigation.css",
         {"var(--surface-hover)", "var(--surface-pressed)", "var(--opacity-disabled)",
          "var(--focus-ring-width)", "var(--focus-ring-offset)"}},
    };
    for (const TokenCheck& entry : token_checks) {
        const std::string rules =
            strip_comments(read_file(std::string(TESSERA_LIBRARY_DIR) + "/" + entry.file));
        for (const char* token : entry.tokens) {
            check(rules.find(token) != std::string::npos,
                  std::string(entry.file) + " reads " + token);
        }
    }

    // The ProgressBar and Meter tracks fill their container (#1167): the styled wrapper and the
    // track both carry width 100% down the chain, never a fixed 240 px track.
    const std::string progress_css = read_file(std::string(TESSERA_LIBRARY_DIR) + "/progress.css");
    auto rule_has = [](const std::string& css, std::string_view selector, std::string_view needle) {
        const std::size_t at = css.find(selector);
        if (at == std::string::npos) {
            return false;
        }
        const std::size_t end = css.find('}', at);
        return end != std::string::npos &&
               css.substr(at, end - at).find(needle) != std::string::npos;
    };
    check(rule_has(progress_css, ".tprg,", "width: 100%;"),
          "progress.css: the ProgressBar wrapper fills its container");
    check(rule_has(progress_css, ".tprg-track,", "width: 100%;"),
          "progress.css: the ProgressBar track fills its wrapper");
    check(rule_has(progress_css, ".tmtr {", "width: 100%;"),
          "progress.css: the Meter wrapper fills its container");
    check(progress_css.find("240px") == std::string::npos, "progress.css: no fixed track width");

    // The settings rows and fields keep their text inside their boxes: Switch/Radio rows take the
    // full control height (not the compact toolbar height), and a text field clips its own text so
    // a long single-line value scrolls under the caret instead of spilling past the border.
    const std::string switch_css = read_file(std::string(TESSERA_LIBRARY_DIR) + "/switch.css");
    check(switch_css.find("min-height: var(--control-height)") != std::string::npos,
          "switch.css: a settings row takes the full control height");
    const std::string radio_css = read_file(std::string(TESSERA_LIBRARY_DIR) + "/radio.css");
    check(radio_css.find("min-height: var(--control-height)") != std::string::npos,
          "radio.css: an option row takes the full control height");
    check(radio_css.find("margin-bottom: var(--space-3)") != std::string::npos,
          "radio.css: options keep a full step between rows");
    const std::string textfield_css =
        read_file(std::string(TESSERA_LIBRARY_DIR) + "/textfield.css");
    check(textfield_css.find("overflow: hidden") != std::string::npos,
          "textfield.css: a field clips its own text");
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "library_controls_style: ok\n";
    return 0;
}
