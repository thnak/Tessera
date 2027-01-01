// SPDX-License-Identifier: MIT

// The Button look (issue #239): `packages/tessera-ui/button.css` compiles with no diagnostics,
// every `var()` it reads is a token every Instrument theme defines (so no theme can leave a color
// or length unresolved), and every class the Button sets has a rule.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <string>

namespace {

namespace style = tessera::ui::style;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "library_button_style: " << message << "\n";
        ++failures;
    }
}

std::string read_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    tessera::testing::TextBuilder text;
    text << in.rdbuf();
    return text.str();
}

std::set<std::string> var_names(const std::string& css) {
    std::set<std::string> names;
    for (std::size_t at = css.find("var(--"); at != std::string::npos;
         at = css.find("var(--", at + 1)) {
        const std::size_t start = at + 4;
        const std::size_t end = css.find(')', start);
        names.insert(css.substr(start, end - start));
    }
    return names;
}

} // namespace

int main() {
    // The selector lists below are matched as text, without the indentation inside `@layer`.
    const std::string css =
        std::regex_replace(read_file(TESSERA_BUTTON_CSS), std::regex("\n +"), "\n");
    check(!css.empty(), "button.css is readable");

    const style::CompiledStyleSheet sheet = style::compile_stylesheet(css);
    check(sheet.diagnostics().empty(), "button.css compiles with no diagnostics");
    for (const style::StyleDiagnostic& diagnostic : sheet.diagnostics()) {
        tessera::testing::err() << "  " << diagnostic.property << ": " << diagnostic.message
                                << "\n";
    }

    const auto theme_asset = style::parse_theme_asset(read_file(TESSERA_INSTRUMENT_THEME));
    check(theme_asset.has_value(), "the Instrument theme parses");
    if (!theme_asset) {
        return 1;
    }
    const std::set<std::string> names = var_names(css);
    check(names.size() >= 10, "button.css reads theme tokens");
    for (const char* id : {"instrument-light", "instrument-dark", "instrument-high-contrast"}) {
        const style::Theme* theme = theme_asset->find(id);
        check(theme != nullptr, std::string(id) + " exists");
        if (theme == nullptr) {
            continue;
        }
        for (const std::string& name : names) {
            check(theme->find(name) != nullptr, std::string(id) + " defines " + name);
        }
    }

    // The classes the Button sets (packages/tessera-ui/Button.tsx) each have a rule.
    for (const char* selector :
         {".tbtn ", ".tbtn-sm", ".tbtn-lg", ".tbtn-primary", ".tbtn-secondary", ".tbtn-ghost",
          ".tbtn-danger", ".tbtn-destructive", ".tbtn-pressed", ".tbtn-disabled", ".tbtn-loading",
          ".tbtn-content", ".tbtn-content-hidden", ".tbtn-spinner", ".tbtn:focus-visible",
          ".tbtn-primary:hover", ".tbtn-danger:hover", ".tbtn-secondary:hover"}) {
        check(css.find(selector) != std::string::npos, std::string("a rule for ") + selector);
    }

    // The deprecated `danger` alias paints identically to `destructive`: both classes share the
    // base fill and the pressed fill, so a caller still passing variant="danger" (normalized by
    // the Button, or written by hand) never loses the look.
    check(css.find(".tbtn-danger,\n.tbtn-destructive") != std::string::npos,
          "danger and destructive share the base fill");
    check(css.find(".tbtn-danger.tbtn-pressed:where(:not(.tbtn-disabled)),\n"
                   ".tbtn-danger:active:where(:not(.tbtn-disabled)),\n"
                   ".tbtn-destructive.tbtn-pressed:where(:not(.tbtn-disabled)),\n"
                   ".tbtn-destructive:active:where(:not(.tbtn-disabled))") != std::string::npos,
          "danger and destructive share the pressed fill");

    // Derived role tokens (issue #618): hover/pressed paint fill tokens rather than an opacity
    // dip, disabled uses --opacity-disabled, and the focus ring uses the width/offset tokens.
    check(css.find("opacity: 0.92") == std::string::npos &&
              css.find("opacity: 0.4") == std::string::npos,
          "hover and disabled states do not use literal opacity");
    for (const char* token :
         {"var(--accent-hover)", "var(--accent-pressed)", "var(--danger-hover)",
          "var(--danger-pressed)", "var(--surface-hover)", "var(--surface-pressed)",
          "var(--opacity-disabled)", "var(--focus-ring-width)", "var(--focus-ring-offset)"}) {
        check(css.find(token) != std::string::npos, std::string("the Button reads ") + token);
    }
    check(css.find("box-shadow: 0px 0px 0px") == std::string::npos,
          "the focus ring is an outline, not a flush box-shadow");

    // Pending (FR6): the content stays in layout but transparent, and the spinner overlay is out
    // of flow over a positioned Button, so the outer size cannot change while loading.
    check(css.find(".tbtn-content-hidden {\nopacity: 0;") != std::string::npos,
          "the loading content paints nothing");
    check(css.find("position: relative;") != std::string::npos &&
              css.find(".tbtn-spinner {") != std::string::npos &&
              css.find("position: absolute;") != std::string::npos,
          "the spinner overlays a positioned Button out of flow");

    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "library_button_style: ok\n";
    return 0;
}
