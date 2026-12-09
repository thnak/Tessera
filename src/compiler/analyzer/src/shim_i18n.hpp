// SPDX-License-Identifier: MIT

// The `react-i18next`/`i18next` rewrite of the shim pass (docs/specs/store-i18n-shims-v1.md
// sections 4 and 5), kept out of shim_expansion.cpp so each file stays one responsibility.
//
// The three rewrites, in the order the pass applies them:
//
//   useTranslation: `const { t } = useTranslation();` becomes a `useService<LocaleService>()`
//                   binding plus a `useObservable` read of its `epoch_changed` member.
//   t:              `t("greeting", { name })` becomes
//                   `tesseraMessage("greeting", <epoch binding>, { name })`.
//   changeLanguage: `changeLanguage("fr")` becomes `<service binding>.change_language("fr")`.
//
// `tesseraMessage` is the one spelling lowering turns into the IR `message` expression; nothing
// else produces it. The epoch is an ordinary `useObservable` read, so the existing observable
// machinery gives the reactivity: a locale change marks the epoch's bit and the text re-renders
// once.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <map>
#include <set>
#include <string>

namespace tessera::compiler::jsx::shim {

// The local names the imports of the two packages introduced (empty when not imported).
struct I18nLocals {
    std::string use_translation;
    std::string t;
    std::string change_language;

    [[nodiscard]] bool any() const noexcept {
        return !use_translation.empty() || !t.empty() || !change_language.empty();
    }
};

// `catalog` (null: unchecked) is the default locale's key set; a `t("key")` outside it is a
// diagnostic naming the nearest keys.
void rewrite_i18n(Module& module, DiagnosticSink& sink, const I18nLocals& locals,
                  const std::set<std::string>* catalog = nullptr,
                  std::set<std::string>* used = nullptr,
                  std::map<std::string, std::string>* defaulted = nullptr);

} // namespace tessera::compiler::jsx::shim
