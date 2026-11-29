// SPDX-License-Identifier: MIT

// The `assets` service worker (#581, ADR-060, docs/specs/studio-services-v1.md section 17).
//
// Classic-script source like the search and format workers, so one handle drives it in a page (blob Worker) and in
// Node (worker_threads). The logic is `asset-info.js` itself: the page and the gate hand its text to
// `assetServiceSource` (a Vite `?raw` import in the page, `fs` in Node), and the worker evaluates it with the
// `export` keywords removed, so what the gate checks is what ships. The snapshot holds the project's text files
// (the references live there); asset bytes travel inside the request that needs them, so the worker never keeps a
// copy of a font or an image.

const CORE = String.raw`
const PROTOCOL = 1;
let version = -1;
let haveSnapshot = false;
const files = new Map();
const paths = new Map();
const decoder = new TextDecoder();
const reply = (req, result, error) =>
  postMessage({ v: PROTOCOL, kind: 'response', service: req.service, type: req.type, id: req.id, version: req.version,
    payload: error ? { error } : { result } });
const fail = (req, code, message) => reply(req, null, { code, message });
const malformed = (req, message) => fail(req, 'TESSERA_STUDIO_MALFORMED', req.type + '.' + message);

const textFiles = () => [...files].map(([id, text]) => ({ path: paths.get(id) ?? ('#' + id), text }));
const idOf = (path) => { for (const [id, p] of paths) if (p === path) return id; return -1; };
const isBytes = (v) => v instanceof ArrayBuffer;
const isPathList = (v) => Array.isArray(v) && v.every((p) => typeof p === 'string');

function lineColumn(text, offset) {
  let line = 1;
  let start = 0;
  for (let i = text.indexOf('\n'); i !== -1 && i < offset; i = text.indexOf('\n', i + 1)) { line += 1; start = i + 1; }
  return { line, column: offset - start + 1 };
}

function referencesOf(path) {
  const byPath = new Map(textFiles().map((f) => [f.path, f.text]));
  return findAssetReferences(textFiles(), path).map((r) => ({
    file: idOf(r.file), path: r.file, offset: r.offset, length: r.length, specifier: r.specifier, kind: r.kind,
    ...lineColumn(byPath.get(r.file) ?? '', r.offset),
  }));
}

function handle(req) {
  const p = req.payload;
  if (req.type === 'references') {
    if (typeof p.path !== 'string') return malformed(req, 'path must be a string');
    return reply(req, { path: p.path, references: referencesOf(p.path) });
  }
  if (req.type === 'renamePlan') {
    if (typeof p.path !== 'string' || typeof p.to !== 'string') return malformed(req, 'path and to must be strings');
    if (!isPathList(p.allPaths)) return malformed(req, 'allPaths must be a list of strings');
    const plan = planAssetRename(textFiles(), p.allPaths, p.path, p.to);
    if (!plan.ok) return reply(req, { ok: false, reason: plan.reason });
    return reply(req, {
      ok: true, from: plan.from, to: plan.to, references: plan.references, warnings: plan.warnings,
      edits: plan.edits.map((e) => ({ file: idOf(e.file), path: e.file, offset: e.offset, length: e.length, newText: e.newText })),
    });
  }
  if (req.type === 'inspect') {
    if (typeof p.path !== 'string' || !isBytes(p.bytes)) return malformed(req, 'needs a path and bytes (an ArrayBuffer)');
    const info = inspectAsset(p.path, new Uint8Array(p.bytes));
    return reply(req, { path: p.path, info, references: referencesOf(p.path).length });
  }
  if (req.type === 'replacePlan') {
    if (typeof p.path !== 'string' || !isBytes(p.oldBytes) || !isBytes(p.newBytes)) return malformed(req, 'needs a path, oldBytes and newBytes (ArrayBuffers)');
    const max = Number.isFinite(p.maxBytes) && p.maxBytes > 0 ? p.maxBytes : 16 * 1024 * 1024;
    const plan = planAssetReplace(p.path, new Uint8Array(p.oldBytes), new Uint8Array(p.newBytes), max);
    return reply(req, plan);
  }
  if (req.type === 'budget') {
    if (!Number.isFinite(p.assetBytes) || !Number.isFinite(p.budgetBytes)) return malformed(req, 'assetBytes and budgetBytes must be numbers');
    return reply(req, budgetHint(p.assetBytes, p.budgetBytes));
  }
  return fail(req, 'TESSERA_STUDIO_UNKNOWN_TYPE', req.type);
}

addEventListener('message', ({ data: req }) => {
  if (req.type === 'cancel') return;
  if (req.type === 'capabilities') {
    return reply(req, { name: 'assets', protocol: PROTOCOL, features: ['references', 'renamePlan', 'inspect', 'replacePlan', 'budget'] });
  }
  if (req.type === 'snapshot') {
    files.clear();
    paths.clear();
    for (const f of req.payload.files) {
      files.set(f.file, decoder.decode(f.bytes));
      if (typeof f.path === 'string') paths.set(f.file, f.path);
    }
    version = req.version; haveSnapshot = true;
    return reply(req, { files: files.size });
  }
  if (!haveSnapshot) return fail(req, 'TESSERA_STUDIO_NO_SNAPSHOT', 'no snapshot yet');
  if (req.type === 'delta') {
    if (req.payload.baseVersion !== version) return fail(req, 'TESSERA_STUDIO_VERSION', 'delta base ' + req.payload.baseVersion + ' != ' + version);
    if (!req.payload.edits.every((e) => files.has(e.file))) return fail(req, 'TESSERA_STUDIO_VERSION', 'an edit names a file the cache does not hold; send a snapshot');
    for (const e of req.payload.edits) {
      const t = files.get(e.file);
      files.set(e.file, t.slice(0, e.offset) + e.newText + t.slice(e.offset + e.length));
    }
    version = req.version;
    return reply(req, { version });
  }
  if (req.version > version) return fail(req, 'TESSERA_STUDIO_VERSION', 'request is newer than the cache');
  handle(req);
});
`;

/**
 * The worker source.
 * @param {string} assetInfoText the text of `asset-info.js`
 */
export function assetServiceSource(assetInfoText) {
  return assetInfoText.replace(/^export /gm, '') + '\n' + CORE;
}
