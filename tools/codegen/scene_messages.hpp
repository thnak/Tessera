// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/appfw/message_format.hpp"
#include "tessera/compiler/eval/evaluator.hpp"

#include <expected>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>

// The default-locale catalog the preview formats a `message` read with (issue #1105, #1120;
// docs/specs/store-i18n-shims-v1.md section 4.2 and docs/design/message-format.md section 5).
//
// The compiled app resolves a `t("key")` through the runtime catalog in the user's locale; the
// preview has one locale, the project's default, so an author sees the sentence they wrote instead
// of the key. The patterns are parsed once, here, with the same `appfw::ParsedMessage` the runtime
// formats with, so plural rules, number and date styles match the shipped app. Nothing reads the
// file system or a clock: the catalog text comes from the page (or the CLI) as a string.
namespace tessera::compiler::codegen::cli {

class PreviewMessages {
public:
    // Parses `catalog_json` (i18n-v1.md section 8.1: one flat JSON object of id -> ICU pattern)
    // for `locale`, whose language selects the plural rules. A pattern that does not parse is not
    // an error of the catalog as a whole: that id keeps resolving to the visible key, as an unknown
    // id does, and is listed in `rejected()`. Invalid JSON or a non-string member is an error with
    // a short reason.
    [[nodiscard]] static std::expected<std::shared_ptr<const PreviewMessages>, std::string>
    create(std::string_view catalog_json, std::string_view locale,
           std::shared_ptr<const PreviewMessages> fallback = nullptr);

    // `fallback` answers an id this catalog does not hold, formatted in its own locale: a locale
    // picked in the preview shows the default text for a message it has not translated yet.
    //
    // The formatted text of `id`, or nothing for an unknown id or a pattern that failed to format
    // (a missing argument, a plural over a string): the evaluator then shows the visible id.
    [[nodiscard]] std::optional<std::string>
    format(const std::string& id, const std::vector<eval::MessageArg>& args) const;

    // Installs this catalog as `evaluator`'s message resolver. `this` must outlive the evaluator.
    void install(eval::Evaluator& evaluator) const noexcept;

    [[nodiscard]] const std::set<std::string>& rejected() const noexcept {
        return rejected_;
    }
    [[nodiscard]] std::size_t size() const noexcept {
        return messages_.size();
    }

private:
    PreviewMessages() = default;

    std::map<std::string, appfw::ParsedMessage, std::less<>> messages_;
    std::set<std::string> rejected_;
    std::string locale_;
    std::shared_ptr<const PreviewMessages> fallback_;
};

// The ids of a catalog, for the `t("key")` check that does not need the patterns
// (`FrontEndOptions::catalog_keys`). Same errors as `PreviewMessages::create`.
[[nodiscard]] std::expected<std::set<std::string>, std::string>
preview_catalog_keys(std::string_view catalog_json);

} // namespace tessera::compiler::codegen::cli
