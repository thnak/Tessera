// SPDX-License-Identifier: MIT

// The page's side of the theme generator (#1017): `tessera_theme_gen.wasm`, built from the very function behind
// `tessera theme --seed`, loaded lazily on the first seed action. Generation is microseconds, so it runs on the
// main thread through `callExport` like the other preview modules; a site without the module answers an error
// sentence instead of a result.

import { callExport, type WasmModule } from "./wasm-call";
import { wasmModuleUrl } from "./module-url";

export type GenerateAnswer = { ok: true; text: string } | { ok: false; message: string };

type ThemeModule = WasmModule & { _tessera_theme_last_error(): number };

let loading: Promise<ThemeModule> | null = null;

async function load(): Promise<ThemeModule> {
  const imported = (await import(/* @vite-ignore */ wasmModuleUrl("tessera_theme_gen.js"))) as {
    default?: () => Promise<ThemeModule>;
  };
  if (typeof imported.default !== "function") {
    throw new Error("the module did not export a factory");
  }
  return imported.default();
}

/** Generates the Instrument token set from `seed`; the answer carries the generator's own sentence on a refusal. */
export async function generateTheme(seed: string, prefix: string): Promise<GenerateAnswer> {
  loading ??= load();
  let module: ThemeModule;
  try {
    module = await loading;
  } catch (error) {
    loading = null;
    throw error;
  }
  try {
    return { ok: true, text: callExport(module, "_tessera_theme_generate", [seed, prefix]) };
  } catch {
    return { ok: false, message: module.UTF8ToString(module._tessera_theme_last_error()) };
  }
}
