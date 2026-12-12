// SPDX-License-Identifier: MIT

// The one place the studio page marshals calls into a Wasm module (issue #392).
//
// All three preview modules answer with the same shape: a C export that takes UTF-8 strings followed
// by numbers and returns a pointer to a document the module owns. Before the merge each page carried
// its own copy of that dance, which is three chances to free the wrong pointer once the pages share a
// page instead of living apart. Every view now calls through here, so the lifetime rule is written
// once:
//
//   * every argument string is allocated in the module heap and freed on the way out, success or
//     throw;
//   * the returned document is released with `tessera_free`, the module's documented matching
//     release, and never with `_free`;
//   * a null return is an error, not an empty document.
//
// This module holds no state and touches no DOM: a session passes the instantiated module it already
// has, so a module instance stays owned by the session that created it.

/** The Emscripten module surface the three preview modules share. */
export interface WasmModule {
  _malloc(size: number): number;
  _free(pointer: number): void;
  _tessera_free(pointer: number): void;
  lengthBytesUTF8(text: string): number;
  stringToUTF8(text: string, pointer: number, maxBytesToWrite: number): void;
  UTF8ToString(pointer: number): string;
  [name: string]: unknown;
}

/**
 * Calls `module[name](...strings, ...numbers)` and returns the UTF-8 string the module produced.
 *
 * `strings` are copied into the module's heap (they are the page's text: a source document, a file
 * name, an input script); `numbers` are passed as-is, which is how the sized scene export takes its
 * width, height and DPR and how the canvas export takes a texture-view handle. The returned block is
 * the module's, and `tessera_free` is its matching release.
 */
export function callExport(
  module: WasmModule,
  name: string,
  strings: string[] = [],
  numbers: number[] = [],
): string {
  const pointers: number[] = [];
  try {
    for (const text of strings) {
      const length = module.lengthBytesUTF8(text) + 1;
      const pointer = module._malloc(length);
      module.stringToUTF8(text, pointer, length);
      pointers.push(pointer);
    }
    const exported = module[name];
    if (typeof exported !== "function") {
      throw new Error(`the module does not export \`${name}\``);
    }
    const resultPtr = (exported as (...args: number[]) => number)(...pointers, ...numbers);
    if (!resultPtr) {
      // An export that returns 0 is out of memory or refused its input; both are errors, and neither
      // is "an empty document" that the page should render as a successful empty pane.
      throw new Error(name + " returned no document");
    }
    try {
      return module.UTF8ToString(resultPtr);
    } finally {
      module._tessera_free(resultPtr);
    }
  } finally {
    for (const pointer of pointers) {
      module._free(pointer);
    }
  }
}

/**
 * The theme asset the `token` commit destination edits (issue #536): its project path, its text as the
 * editor holds it, and the theme whose token object a commit may write.
 */
export interface ThemeHandover {
  path: string;
  text: string;
  themeId: string;
}

/**
 * The default-locale message catalog the preview formats a `t("key")` with (#1120): the text of
 * `<i18n.catalogDir>/<i18n.defaultLocale>.json` as the editor holds it, and the locale tag whose
 * language selects the plural rules.
 */
export interface CatalogHandover {
  text: string;
  locale: string;
  /** The catalog's project path: the diagnostics report unused keys on it (#1197). */
  path?: string;
  /** The catalog of the locale picked in the preview when it is not the default (#1197). */
  preview?: { text: string; locale: string };
}

/** What a module is staged with before it previews a project: see `ProjectSnapshot` in `views.ts`. */
export interface StagedProject {
  entry: string | null;
  sources: readonly { path: string; text: string }[];
  stylesheets: readonly { path: string; text: string }[];
  /** The text of the project's `ui/services.json`; omitted or null for a project with none. */
  servicesManifest?: string | null;
  /** The default-locale catalog; omitted or null for a project with none. */
  catalog?: CatalogHandover | null;
  /**
   * The project's theme asset (#1193): handed to the scene module so it resolves `var(--token)` as the canvas
   * does. Omitted or null for a project with none; a module built before the export is left as it is.
   */
  theme?: ThemeHandover | null;
  /**
   * The package roots `tessera.json` names (`packages`): a bare specifier through one resolves inside
   * its root, exactly as the host folder loader stages it. Omitted for a project with none; a module
   * built before the export is left as it is (the bare specifier then fails unsupported, as before).
   */
  packages?: readonly { name: string; root: string }[];
}

function callVoid(module: WasmModule, name: string, strings: string[]): void {
  const pointers: number[] = [];
  try {
    for (const text of strings) {
      const length = module.lengthBytesUTF8(text) + 1;
      const pointer = module._malloc(length);
      module.stringToUTF8(text, pointer, length);
      pointers.push(pointer);
    }
    const exported = module[name];
    if (typeof exported !== "function") {
      throw new Error(`the module does not export \`${name}\``);
    }
    (exported as (...args: number[]) => void)(...pointers);
  } finally {
    for (const pointer of pointers) {
      module._free(pointer);
    }
  }
}

/**
 * Stages `project` into `module`, replacing whatever it held (`tessera_project_*`).
 *
 * Every preview export reads the staged project, so a session stages right before it asks. The entry is
 * set only when the project names one: a project without an entry is staged as it is, and the module
 * reports that it names none (there is no fallback to another file).
 */
export function stageProject(module: WasmModule, project: StagedProject): void {
  callVoid(module, "_tessera_project_begin", []);
  for (const source of project.sources) {
    callVoid(module, "_tessera_project_add_source", [source.path, source.text]);
  }
  for (const sheet of project.stylesheets) {
    callVoid(module, "_tessera_project_add_stylesheet", [sheet.path, sheet.text]);
  }
  // Older modules lack the package export; staging then leaves bare specifiers unsupported, as before.
  if (project.packages && typeof module._tessera_project_add_package === "function") {
    for (const packageRoot of project.packages) {
      callVoid(module, "_tessera_project_add_package", [packageRoot.name, packageRoot.root]);
    }
  }
  if (project.servicesManifest) {
    callVoid(module, "_tessera_project_set_services", [project.servicesManifest]);
  }
  if (project.catalog) {
    callVoid(module, "_tessera_project_set_catalog", [project.catalog.text, project.catalog.locale]);
    // Older modules lack these two exports; the preview then shows the default locale and lists no unused keys.
    if (project.catalog.path && typeof module._tessera_project_set_catalog_path === "function") {
      callVoid(module, "_tessera_project_set_catalog_path", [project.catalog.path]);
    }
    if (project.catalog.preview && typeof module._tessera_project_set_preview_catalog === "function") {
      callVoid(module, "_tessera_project_set_preview_catalog", [project.catalog.preview.text, project.catalog.preview.locale]);
    }
  }
  if (project.theme && typeof module._tessera_project_set_theme === "function") {
    callVoid(module, "_tessera_project_set_theme", [project.theme.text, project.theme.themeId]);
  }
  if (project.entry !== null) {
    callVoid(module, "_tessera_project_set_entry", [project.entry]);
  }
}

/**
 * What the module did with a hand-over (`tessera_canvas_set_theme`, issue #1182). `ok` is "a session took
 * it"; `accepted` is "the text parsed (or was empty)"; `changed` is "the running tree was restyled, so a
 * frame is owed"; `error` says why a refused asset was refused (the previous theme stays in force).
 */
export interface ThemeHandoverReport {
  ok: boolean;
  accepted: boolean;
  changed: boolean;
  error: string;
}

/**
 * Hands the theme asset to the canvas module (`tessera_canvas_set_theme`), or clears the hand-over
 * with `null`. The module both applies the asset to the running tree (the project's tokens resolve
 * in the author's CSS, issue #1182) and keeps its text for `token` commits, which answer
 * `not_token_bound` without it.
 *
 * Called after every apply and right before a commit rather than once per Run: the module holds the
 * text the offsets of a patch are measured in, so it must be the buffer the editor holds now, and a
 * session reset drops the module's copy. An identical hand-over is a no-op in the module, so calling
 * it on every apply costs no restyle and no frame. A module built without the export (an older build)
 * is left as it is: `null`, and a commit keeps its `not_token_bound` answer, which is the honest one.
 */
export function handOverTheme(module: WasmModule, theme: ThemeHandover | null): ThemeHandoverReport | null {
  if (typeof module._tessera_canvas_set_theme !== "function") {
    return null;
  }
  const report = JSON.parse(
    callExport(
      module,
      "_tessera_canvas_set_theme",
      theme === null ? ["", "", ""] : [theme.path, theme.text, theme.themeId],
    ),
  ) as { ok?: boolean; accepted?: boolean; changed?: boolean; error?: string };
  // A module from before #1182 answers `{"ok":true}` and applies nothing: that is "accepted, nothing changed".
  return {
    ok: report.ok === true,
    accepted: report.accepted !== false,
    changed: report.changed === true,
    error: report.error ?? "",
  };
}

/**
 * The names a module must export for a view to be able to call it.
 *
 * Checked once, at load: a module built with a different `EXPORTED_FUNCTIONS` line otherwise fails as
 * "x is not a function" on the first Run, which is the least useful moment to find out and the least
 * useful message to read.
 */
const REQUIRED_EXPORTS = Object.freeze([
  "_malloc",
  "_free",
  "_tessera_free",
  "stringToUTF8",
  "UTF8ToString",
  "lengthBytesUTF8",
]);

/** Throws a readable error naming the first required export `module` is missing, or returns it. */
export function requireExports<T extends object>(module: T, extra: string[] = []): T {
  const table = module as Record<string, unknown>;
  for (const name of [...REQUIRED_EXPORTS, ...extra]) {
    if (typeof table[name] !== "function") {
      throw new Error("the module is missing `" + name + "`");
    }
  }
  return module;
}
