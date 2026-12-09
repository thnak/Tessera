// SPDX-License-Identifier: MIT

// Catalog import from i18next JSON (docs/specs/store-i18n-shims-v1.md section 4.4, ADR-106, issue
// #1530): a nested or flattened i18next resource file becomes the flat catalog the i18n shim and
// the ICU message engine read (docs/specs/i18n-v1.md section 8.1): message id to ICU pattern.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::jsx {

struct I18nextImport {
    // A flat JSON object, ids sorted, one member per line.
    std::string catalog_json;
    // What was converted lossily or skipped, one line each (never an error).
    std::vector<std::string> notes;
};

// Converts `json`, one i18next namespace file. Nested objects flatten with `.`; `ns` (empty: none)
// prefixes every id as `ns.`, the id the shim gives `t("ns:key")`. `{{name}}` becomes `{name}`
// (`{{- name}}` too), a `count` placeholder inside a plural form `#`, literal braces and
// apostrophes are quoted for ICU, and the sibling keys `key_zero|one|two|few|many|other` of one
// base fuse into `{count, plural, one {...} other {...}}` under `key`. Skipped with a note: a
// non-string leaf, an array, a nested `$t(...)`, a custom format spec (`{{n, number}}`,
// `datetime` and `time` become the ICU `number`, `date` and `time` arguments), a plural group
// without `_other`. `key_ordinal_one|two|few|other` siblings fuse into `key_ordinal` as a
// `selectordinal` message, which `t("key", { ordinal: true, count })` reads. Nullopt, with `error`
// set, when `json` is not an object.
[[nodiscard]] std::optional<I18nextImport> import_i18next(std::string_view json,
                                                          std::string_view ns, std::string& error);

// One i18next string as the ICU pattern a catalog stores (`{{name}}` to `{name}`, braces and
// apostrophes quoted): what `t("key", "Default {{name}}")` becomes when it is extracted.
[[nodiscard]] std::string i18next_to_icu(std::string_view text);

// The flat catalog file text of `messages`: one JSON object, ids sorted, one member per line.
[[nodiscard]] std::string flat_catalog_json(const std::map<std::string, std::string>& messages);

} // namespace tessera::compiler::jsx
