// SPDX-License-Identifier: MIT
//
// The pure wire half of the portal FileChooser client (issue #1247): building the OpenFile/SaveFile
// call, the bus calls that resolve the portal and install the Response match rule, decoding a
// `file://` URI, and parsing the `Response` body. Split from `portal_file_chooser.cpp` so the
// exchange loop stays inside the repository's source-size limit and the wire bytes are directly
// testable against the loopback transport.

#pragma once

#include "tessera/appfw/shell_backend.hpp"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace tessera::appfw::detail {

[[nodiscard]] std::vector<std::uint8_t> build_portal_name_owner_call(std::uint32_t serial);
[[nodiscard]] std::vector<std::uint8_t> build_portal_add_match_call(std::uint32_t serial);

// Decodes the `(u a{sv})` body of `org.freedesktop.portal.Request.Response`. False on a malformed
// body; on success `result` carries the decoded paths or `cancelled`.
[[nodiscard]] bool parse_portal_file_response(std::span<const std::uint8_t> body, bool big_endian,
                                              DialogResult& result);

} // namespace tessera::appfw::detail
