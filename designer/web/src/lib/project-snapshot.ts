// SPDX-License-Identifier: MIT

// What a preview run is handed: the whole project and the entry it starts from.
//
// The entry is the project's own statement, `tessera.json` `app.entry`, and nothing else. There is no
// "first source file" fallback and no "the file in the editor" fallback: a project that names no entry
// previews nothing and says why, because a preview that quietly picked another file would show a screen
// the app does not have. The modules report the same fact (`diagnose_project` "names no entry file").
//
// No DOM, no React: the page and the Node gates both call this.

import { catalogPathOf } from "../../project-paths.js";
import type { ProjectFile } from "./project";
import type { ProjectSnapshot } from "./views";
import type { CatalogHandover, ThemeHandover } from "./wasm-call";

/** The entry a project names, or `null` plus the reason it names none. */
export interface EntryResult {
  path: string | null;
  /** Why there is no entry; `null` when there is one. */
  problem: string | null;
}

/** Reads `app.entry` from the project's `tessera.json`, checking it is one of the project's sources. */
export function entryOf(
  files: readonly ProjectFile[],
  textOf: (path: string) => string,
): EntryResult {
  const config = files.find((file) => file.path === "tessera.json");
  if (config === undefined) {
    return { path: null, problem: "the project has no tessera.json, so it names no entry file" };
  }
  let entry: unknown;
  try {
    const parsed = JSON.parse(textOf(config.path)) as { app?: { entry?: unknown } };
    entry = parsed.app?.entry;
  } catch {
    return { path: null, problem: "tessera.json is not valid JSON, so it names no entry file" };
  }
  if (typeof entry !== "string" || entry === "") {
    return { path: null, problem: "tessera.json names no entry file (app.entry)" };
  }
  const found = files.find((file) => file.path === entry && file.kind === "source");
  if (found === undefined) {
    return { path: null, problem: `the entry file ${entry} is not a source file of the project` };
  }
  return { path: found.path, problem: null };
}

/**
 * The project path `tessera.json` `assets.theme` names, or `null` when there is no config, no `assets.theme`,
 * or a path that is not a project file. The asset's content is not judged here: the live edit uses this to
 * tell a theme-asset keystroke (applied in place, #1182) from any other non-source file (a restart), and a
 * half-typed asset is still the theme asset.
 */
export function themePathOf(files: readonly ProjectFile[], textOf: (path: string) => string): string | null {
  if (files.find((file) => file.path === "tessera.json") === undefined) {
    return null;
  }
  let path: unknown;
  try {
    path = (JSON.parse(textOf("tessera.json")) as { assets?: { theme?: unknown } }).assets?.theme;
  } catch {
    return null;
  }
  return typeof path === "string" && files.find((file) => file.path === path) !== undefined ? path : null;
}

/**
 * The theme asset `tessera.json` `assets.theme` names, for `token` commits, or `null` when there is
 * none to edit: no config, no `assets.theme`, a path that is not a project file, or a document that is
 * not a theme asset (`themes` object).
 *
 * The theme id is the asset's `start` (default `default`), the theme the app opens in. The toolbar's
 * light/dark choice is a colour scheme, not a theme id of the asset, so it cannot name the object a
 * commit writes; a `start` the asset does not define falls back to its first theme rather than to a
 * theme that is not there.
 */
export function themeOf(
  files: readonly ProjectFile[],
  textOf: (path: string) => string,
): ThemeHandover | null {
  const path = themePathOf(files, textOf);
  if (path === null) {
    return null;
  }
  const text = textOf(path);
  let asset: { themes?: unknown; start?: unknown };
  try {
    asset = JSON.parse(text) as { themes?: unknown; start?: unknown };
  } catch {
    // Malformed while the developer is typing: the engine's own patch answers a precise reason, so the
    // text is still handed over rather than hidden here.
    return { path, text, themeId: "default" };
  }
  if (typeof asset.themes !== "object" || asset.themes === null) {
    return null;
  }
  const ids = Object.keys(asset.themes);
  const start = typeof asset.start === "string" ? asset.start : "default";
  return { path, text, themeId: ids.includes(start) || ids.length === 0 ? start : ids[0] };
}

/**
 * The package roots `tessera.json` names (`packages`): `{ name, root }` pairs in document order,
 * or `[]` when there is no config, no `packages`, or one the page cannot read. A malformed entry
 * (a missing or empty `name`/`root`) is skipped rather than staged: the module then reports the
 * bare specifier unsupported, which is the honest answer for a half-typed config, and the codegen
 * driver owns the precise refusal. Roots are confined the way every project path is: a value
 * that escapes the root or climbs above it is skipped, never staged as-is.
 */
export function packagesOf(
  files: readonly ProjectFile[],
  textOf: (path: string) => string,
): { name: string; root: string }[] {
  if (files.find((file) => file.path === "tessera.json") === undefined) {
    return [];
  }
  let packages: unknown;
  try {
    packages = (JSON.parse(textOf("tessera.json")) as { packages?: unknown }).packages;
  } catch {
    return [];
  }
  if (!Array.isArray(packages)) {
    return [];
  }
  const roots: { name: string; root: string }[] = [];
  for (const item of packages as { name?: unknown; root?: unknown }[]) {
    const name = typeof item?.name === "string" ? item.name : "";
    const root = typeof item?.root === "string" ? item.root : "";
    if (name === "" || root === "") {
      continue;
    }
    const normalized = root.replace(/\\/g, "/").replace(/^\.\//, "").replace(/\/+$/, "");
    if (normalized === "" || normalized.startsWith("/") || normalized.split("/").includes("..")) {
      continue;
    }
    roots.push({ name, root: normalized });
  }
  return roots;
}

/**
 * The text of `ui/services.json` as its buffer holds it, or `null` when the project has none or it is
 * empty. Without it a component with `useResource` has no service to bind and the preview shows no
 * resource (#976); a malformed one is the engine's diagnostic to give, so it is handed over as typed.
 */
export function servicesManifestOf(
  files: readonly ProjectFile[],
  textOf: (path: string) => string,
): string | null {
  if (files.find((file) => file.path === "ui/services.json") === undefined) {
    return null;
  }
  const text = textOf("ui/services.json");
  return text.trim() === "" ? null : text;
}

/** The `i18n` object of `tessera.json`, or `null` for no config or one that is not JSON. */
function i18nOf(
  files: readonly ProjectFile[],
  textOf: (path: string) => string,
): { catalogDir?: unknown; defaultLocale?: unknown } | undefined | null {
  if (files.find((file) => file.path === "tessera.json") === undefined) {
    return null;
  }
  try {
    return (JSON.parse(textOf("tessera.json")) as { i18n?: { catalogDir?: unknown; defaultLocale?: unknown } }).i18n;
  } catch {
    return null;
  }
}

/** One catalog of the project: the locale tag (its file stem) and its project path. */
export interface CatalogLocale {
  locale: string;
  path: string;
}

/**
 * The locales the project has a catalog for: every `<i18n.catalogDir>/<locale>.json` file, the default
 * locale first (even when its file is missing, so the picker always offers "back to the default") and the
 * others in name order. Empty for a project with no config or one whose `i18n` the compiler would reject.
 * The preview's locale picker (#1197) offers these; a catalog the project does not have is not offered.
 */
export function catalogLocalesOf(
  files: readonly ProjectFile[],
  textOf: (path: string) => string,
): CatalogLocale[] {
  const i18n = i18nOf(files, textOf);
  const defaultPath = i18n === null ? undefined : catalogPathOf(i18n);
  if (defaultPath === undefined) {
    return [];
  }
  const slash = defaultPath.lastIndexOf("/");
  const directory = defaultPath.slice(0, slash + 1);
  const found = files
    .map((file) => file.path)
    .filter(
      (path) =>
        path !== defaultPath &&
        path.startsWith(directory) &&
        path.endsWith(".json") &&
        !path.slice(directory.length).includes("/") &&
        path.length > directory.length + ".json".length,
    )
    .map((path) => ({ locale: path.slice(directory.length, -".json".length), path }))
    .sort((left, right) => (left.locale < right.locale ? -1 : left.locale > right.locale ? 1 : 0));
  const defaultLocale = defaultPath.slice(directory.length, -".json".length);
  return [{ locale: defaultLocale, path: defaultPath }, ...found];
}

/**
 * The default-locale catalog (`<i18n.catalogDir>/<i18n.defaultLocale>.json` of `tessera.json`) as its buffer
 * holds it, with the locale tag its plural rules come from, or `null` when the project has none or it is
 * empty. With it the preview shows a `t("key")` as its pattern and an unknown key is a diagnostic (#1120); a
 * malformed one is the engine's diagnostic to give, so it is handed over as typed.
 *
 * `path` is the catalog's project path, which makes the diagnostics list the keys no source reads as
 * warnings on it. `locale` is the locale picked in the preview (#1197): when it is another catalog of the
 * project, its text is handed over as `preview` and the preview formats with it, the default catalog
 * standing in for a key it lacks; the key check still reads the default catalog, so a partial translation
 * is not an unknown key. An empty or unknown pick is the default locale.
 */
export function catalogOf(
  files: readonly ProjectFile[],
  textOf: (path: string) => string,
  locale = "",
): CatalogHandover | null {
  const i18n = i18nOf(files, textOf);
  if (i18n === null) {
    return null;
  }
  const path = catalogPathOf(i18n);
  if (path === undefined || files.find((file) => file.path === path) === undefined) {
    return null;
  }
  const text = textOf(path);
  if (text.trim() === "") {
    return null;
  }
  const defaultLocale = typeof i18n?.defaultLocale === "string" ? i18n.defaultLocale : "en-US";
  const handover: CatalogHandover = { text, locale: defaultLocale, path };
  const picked = locale === "" || locale === defaultLocale ? undefined : catalogLocalesOf(files, textOf).find((entry) => entry.locale === locale);
  if (picked !== undefined) {
    const pickedText = textOf(picked.path);
    if (pickedText.trim() !== "") {
      handover.preview = { text: pickedText, locale };
    }
  }
  return handover;
}

/** The snapshot of `files` as the buffers hold them, for the sessions to stage into a module. */
export function projectSnapshot(
  files: readonly ProjectFile[],
  textOf: (path: string) => string,
  active: string,
  locale = "",
): ProjectSnapshot {
  const entry = entryOf(files, textOf);
  const theme = themeOf(files, textOf);
  const servicesManifest = servicesManifestOf(files, textOf);
  const catalog = catalogOf(files, textOf, locale);
  const packages = packagesOf(files, textOf);
  return {
    ...(theme === null ? {} : { theme }),
    ...(servicesManifest === null ? {} : { servicesManifest }),
    ...(catalog === null ? {} : { catalog }),
    ...(packages.length === 0 ? {} : { packages }),
    entry: entry.path,
    sources: files
      .filter((file) => file.kind === "source")
      .map((file) => ({ path: file.path, text: textOf(file.path) })),
    stylesheets: files
      .filter((file) => file.kind === "stylesheet")
      .map((file) => ({ path: file.path, text: textOf(file.path) })),
    active,
  };
}
