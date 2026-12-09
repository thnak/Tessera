// SPDX-License-Identifier: MIT
//
// `tessera sx-classify --project` (ADR-113 follow-up, ADR-114 section 4): the project-wide mode of
// the classifier. It finds every `sx={...}` attribute of a .tsx text, classifies each with
// `classify_sx`, and produces the ported text (the attribute replaced by `className="..."` and the
// `style` attribute that carries its dynamic values) plus one stylesheet for the file. It reads
// text, not JavaScript, and never writes: the caller decides where the result goes, and the CLI
// writes next to the sources (`*.ported.tsx`, `sx-port.css`), never over them.
//
// An element that already has a `className` or `style` attribute gets a second one from the
// rewrite; the site is listed in `merge` so the port author merges them by hand.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::port_check {

struct SxSite {
    std::size_t begin = 0; // the first byte of `sx=`
    std::size_t end = 0;   // one past the closing `}` of the attribute value
    std::string value;     // the text inside the outer braces
    int line = 1;
};

// Every `sx={...}` attribute of `tsx`, in source order. An attribute whose braces do not balance is
// skipped (it is reported by the caller as unparsed: `unbalanced`).
struct SxScan {
    std::vector<SxSite> sites;
    std::size_t unbalanced = 0;
};
[[nodiscard]] SxScan scan_sx_sites(std::string_view tsx);

struct SxPortedFile {
    std::string text;                // the rewritten source
    std::string stylesheet;          // the classes of this file, in site order
    std::vector<std::string> tokens; // theme tokens the stylesheet reads (sorted, unique)
    std::vector<std::string> manual; // "file:line key: message" entries that need hand work
    std::vector<int> merge;          // lines of sites whose element already has className/style
    std::size_t sites = 0;
    std::size_t unparsed = 0; // sites the classifier could not parse (left in place)
};

// `stem` names the classes (`<stem>-sx-<n>`) and the manual entries; use the file's base name.
[[nodiscard]] SxPortedFile port_sx_file(std::string_view tsx, std::string_view stem);

} // namespace tessera::port_check
