// SPDX-License-Identifier: MIT
//
// `updater.json`, the file `tessera package` puts in a payload from tessera.json's `updates` table:
// what the launcher and the app need to know about this install. It is part of the signed release,
// so an update may change it, and a slot's keys are the ones that verify the next update.
#pragma once

#include "tessera/appfw/update/install.hpp"
#include "tessera/hal/filesystem.hpp"

#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::appfw::update {

inline constexpr std::string_view kSettingsFile = "updater.json";

struct InstallSettings {
    InstallConfig install;
    std::string source; // https URL or folder
    bool auto_apply = false;
};

[[nodiscard]] std::expected<InstallSettings, UpdateError>
parse_install_settings(std::string_view json);
[[nodiscard]] std::string encode_install_settings(const InstallSettings& settings);

// The settings of the install at `root`, from the current slot (or, once the updater has a state,
// the other one). Nothing: this install does not update itself. `enabled` is false under a
// policy that says so and in a read-only package.
[[nodiscard]] std::optional<InstallSettings>
find_install_settings(hal::FileSystem& files, UpdateHost& host, const std::string& root);

// The app's health report (the window driver makes it after the first presented frame): `slot_dir`
// is the absolute path of the folder the app runs from (the launcher makes it the working
// directory). Does nothing when the install does not update.
[[nodiscard]] std::expected<void, UpdateError>
report_healthy(hal::FileSystem& files, UpdateHost& host, const std::string& slot_dir);

} // namespace tessera::appfw::update
