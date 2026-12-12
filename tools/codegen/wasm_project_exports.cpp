// SPDX-License-Identifier: MIT
//
// The exports every preview module shares for handing it a project (see
// `wasm_project_stage.hpp`). They live in one translation unit so the diagnostics, scene and canvas
// modules cannot stage a project three slightly different ways.
//
// A null path or text is an empty string, not a crash: the caller is JavaScript, and a missing
// argument must cost an empty file, never an abort of the module (which would lose the page's
// unsaved work).

#include "wasm_project_stage.hpp"

#include <string_view>

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE
#endif

namespace {

std::string_view view_of(const char* text) {
    return text != nullptr ? std::string_view(text) : std::string_view();
}

} // namespace

extern "C" {

// Forgets the staged project. Call it before staging a different one.
EMSCRIPTEN_KEEPALIVE void tessera_project_begin() {
    tessera::compiler::codegen::cli::project_stage().begin();
}

// Names the file whose component the preview shows (`app.entry` of tessera.json). A project with no
// entry previews nothing.
EMSCRIPTEN_KEEPALIVE void tessera_project_set_entry(const char* path) {
    tessera::compiler::codegen::cli::project_stage().set_entry(view_of(path));
}

// Stages one `.tsx` / `.jsx` file at its canonical project-relative POSIX path.
EMSCRIPTEN_KEEPALIVE void tessera_project_add_source(const char* path, const char* text) {
    tessera::compiler::codegen::cli::project_stage().add_source(view_of(path), view_of(text));
}

// Stages one `.css` file. It applies only if a staged source imports it.
EMSCRIPTEN_KEEPALIVE void tessera_project_add_stylesheet(const char* path, const char* text) {
    tessera::compiler::codegen::cli::project_stage().add_stylesheet(view_of(path), view_of(text));
}

// Stages the project's `ui/services.json` text (docs/specs/services-manifest-v1.md). Without it a
// `useService<T>()` in a staged source is rejected, exactly as in a project with no manifest.
EMSCRIPTEN_KEEPALIVE void tessera_project_set_services(const char* text) {
    tessera::compiler::codegen::cli::project_stage().set_services_manifest(view_of(text));
}

// Stages the project's default-locale catalog (docs/specs/i18n-v1.md section 8.1) and the locale
// tag it is written in. With it a `t("key")` previews as its pattern's text and an unknown key is a
// diagnostic; without it the preview shows the key, as the runtime does for a missing one.
EMSCRIPTEN_KEEPALIVE void tessera_project_set_catalog(const char* text, const char* locale) {
    tessera::compiler::codegen::cli::project_stage().set_catalog(view_of(text), view_of(locale));
}

// Stages the project's theme asset text and the id of the active theme (stylesheet-v1 section 9.1,
// #1193). The scene module then resolves var(--token) against the theme as the canvas does; a
// text that does not parse is ignored there (the canvas module reports the refusal).
EMSCRIPTEN_KEEPALIVE void tessera_project_set_theme(const char* text, const char* theme_id) {
    tessera::compiler::codegen::cli::project_stage().set_theme(view_of(text), view_of(theme_id));
}

// Stages the project path of the default-locale catalog (#1197): the diagnostics then report each
// catalog key no `t()` of the project reads as a `TESSERA_I18N_UNUSED_KEY` warning on that file.
EMSCRIPTEN_KEEPALIVE void tessera_project_set_catalog_path(const char* path) {
    tessera::compiler::codegen::cli::project_stage().set_catalog_path(view_of(path));
}

// Stages one package root of `tessera.json` (`packages`): a bare specifier through it
// (`mykit/Widget`) resolves inside `root`, exactly as the host folder loader stages it, so the
// Studio preview and `tessera_preview --project` reach the same files. The page stages one call per
// entry, after `begin`.
EMSCRIPTEN_KEEPALIVE void tessera_project_add_package(const char* name, const char* root) {
    tessera::compiler::codegen::cli::project_stage().add_package(view_of(name), view_of(root));
}

// Stages the catalog of the locale the preview formats with when it is not the default (#1197), and
// its locale tag. The default catalog stays staged for the key check; a key this one lacks falls
// back to it.
EMSCRIPTEN_KEEPALIVE void tessera_project_set_preview_catalog(const char* text,
                                                              const char* locale) {
    tessera::compiler::codegen::cli::project_stage().set_preview_catalog(view_of(text),
                                                                         view_of(locale));
}

} // extern "C"
