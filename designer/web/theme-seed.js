// SPDX-License-Identifier: MIT

// The seed-colour action of the Theme panel (#1017): one accent colour in, a regenerated token set out. The
// generator is the C++ one behind `tessera theme --seed` (docs/specs/theme-generation-v1.md), reached through
// a function the page injects, so this module has no Wasm and no DOM and runs under node.

const DEFAULT_PREFIX = 'instrument';

/**
 * The id prefix of an existing theme asset: the text before `-light` in its first theme id, so regenerating keeps
 * the names the app's `start` and `data-theme` already use. Falls back to `instrument`.
 */
export function prefixOf(text) {
  try {
    const themes = JSON.parse(text).themes;
    if (themes !== null && typeof themes === 'object') {
      for (const id of Object.keys(themes)) {
        const match = /^([a-z][a-z0-9-]*)-light$/.exec(id);
        if (match !== null) {
          return match[1];
        }
      }
    }
  } catch {
    // an unreadable file is replaced under the default prefix
  }
  return DEFAULT_PREFIX;
}

/**
 * Regenerates `currentText` from `seed`. `generate(seed, prefix)` answers `{ ok: true, text }` or
 * `{ ok: false, message }`, sync or promised; it may throw when the module is unavailable. The result is
 * `{ ok: true, text, prefix }` or `{ ok: false, message }`, never a throw.
 */
export async function regenerate(generate, seed, currentText) {
  const trimmed = String(seed).trim();
  if (trimmed === '') {
    return { ok: false, message: 'Enter a seed colour, for example #3c5fad.' };
  }
  const prefix = prefixOf(currentText);
  let answer;
  try {
    answer = await generate(trimmed, prefix);
  } catch (error) {
    return { ok: false, message: 'The theme generator is not available on this site: ' + (error && error.message ? error.message : String(error)) };
  }
  if (!answer.ok) {
    return { ok: false, message: answer.message };
  }
  return { ok: true, text: answer.text, prefix };
}
