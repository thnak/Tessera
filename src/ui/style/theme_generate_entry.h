// SPDX-License-Identifier: MIT

#pragma once

// The C ABI of the studio's theme generator (issue #1017, docs/specs/theme-generation-v1.md): the
// Wasm module `tessera_theme_gen.wasm` exports these, and the native parity test links the same
// functions, so the seed action in the Theme panel receives exactly what `tessera theme --seed`
// writes. Strings are NUL-terminated UTF-8. Nothing here touches a file.
//
//   tessera_theme_generate(seed, id_prefix)  the `format_theme_asset` text for the Instrument table
//                                            (default version, accent scale included), or null
//   tessera_theme_last_error()               the sentence of the last null return, "CODE: message";
//                                            owned by the module, never freed
//   tessera_free(text)                       releases a text returned by tessera_theme_generate
//
// A null or empty `id_prefix` selects the default prefix. The module is single-threaded, so one
// error slot is enough.

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE
#endif

extern "C" {

EMSCRIPTEN_KEEPALIVE const char* tessera_theme_generate(const char* seed, const char* id_prefix);
EMSCRIPTEN_KEEPALIVE const char* tessera_theme_last_error();
EMSCRIPTEN_KEEPALIVE void tessera_free(const char* text);
}
