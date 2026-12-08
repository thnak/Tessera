// SPDX-License-Identifier: MIT

// Catalog import from i18next JSON (docs/specs/store-i18n-shims-v1.md section 4.4, ADR-106, issue
// #1530): a nested or flattened i18next resource file becomes the flat catalog the i18n shim and
// the ICU message engine read (docs/specs/i18n-v1.md section 8.1): message id to ICU pattern.
#pragma once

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
// non-string leaf, an array, a nested `$t(...)`, a format spec (`{{n, number}}` keeps the name), a
// plural group without `_other`. Nullopt, with `error` set, when `json` is not an object.
[[nodiscard]] std::optional<I18nextImport> import_i18next(std::string_view json,
                                                          std::string_view ns, std::string& error);

} // namespace tessera::compiler::jsx
