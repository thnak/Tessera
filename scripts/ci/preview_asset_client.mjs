// SPDX-License-Identifier: MIT
//
// The page side of the asset editor (#581): the client around the `assets` worker (a refusal is a sentence, a
// superseded request is null, references and the rename plan come back as page data) and the panel's pure helpers.
// The client is imported from dist-ssr (the code the page ships; `npm run build:chrome` is a prerequisite and a
// missing build is exit code 2).
//
//   node scripts/ci/preview_asset_client.mjs

import { readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { Worker } from 'node:worker_threads';

import { assetServiceSource } from '../../designer/web/services/asset-service.js';
import { assert, finish, test } from './mock_test_support.mjs';

const DIST = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..', 'designer', 'web', 'dist-ssr');
let client;
try {
  client = await import(pathToFileURL(resolve(DIST, 'asset-client.js')).href);
} catch {
  process.stderr.write('preview_asset_client: ' + DIST + ' is missing; run npm run build:chrome --prefix designer/web first\n');
  process.exit(2);
}

const source = assetServiceSource(readFileSync(new URL('../../designer/web/asset-info.js', import.meta.url), 'utf8'));
function nodeServiceWorker(text) {
  const shim = [
    'const { parentPort } = require("node:worker_threads");',
    'globalThis.postMessage = (m) => parentPort.postMessage(m);',
    'globalThis.addEventListener = (t, f) => parentPort.on("message", (d) => f({ data: d }));',
  ].join('\n');
  const worker = new Worker(shim + '\n' + text, { eval: true });
  return {
    post: (m, transfer = []) => worker.postMessage(m, transfer),
    onMessage: (f) => worker.on('message', f),
    onError: (f) => worker.on('error', (e) => f(String((e && e.message) || e))),
    terminate: () => void worker.terminate(),
  };
}

const ENTRIES = [
  [0, 'const a = "../assets/logo.png";\n', 'ui/App.tsx'],
  [1, '.a { background: url(../assets/logo.png); }\n', 'ui/app.css'],
];
const make = () => client.createAssetClient(() => nodeServiceWorker(source));
const be32 = (n) => [(n >>> 24) & 255, (n >>> 16) & 255, (n >>> 8) & 255, n & 255];
const png = (w, h) => Uint8Array.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, ...be32(13), 0x49, 0x48, 0x44, 0x52, ...be32(w), ...be32(h), 8, 6, 0, 0, 0]).buffer;

await test('client: references come back as a list with paths and positions', async () => {
  const c = make();
  const outcome = await c.references(ENTRIES, 'assets/logo.png');
  assert.equal(outcome.ok, true);
  assert.deepEqual(outcome.value.map((r) => [r.path, r.line, r.kind]), [['ui/App.tsx', 1, 'string'], ['ui/app.css', 1, 'url']]);
  c.dispose();
});

await test('client: a rename plan, and a refusal as a sentence', async () => {
  const c = make();
  const all = ['assets/logo.png', 'assets/b.png', 'ui/App.tsx', 'ui/app.css'];
  const plan = await c.renamePlan(ENTRIES, 'assets/logo.png', 'assets/new.png', all);
  assert.deepEqual([plan.ok, plan.value.ok, plan.value.references], [true, true, 2]);
  const taken = await c.renamePlan(ENTRIES, 'assets/logo.png', 'assets/b.png', all);
  assert.equal(taken.value.reason, 'assets/b.png is already taken');
  const bad = await c.inspect(ENTRIES, 'a.png', 'not bytes');
  assert.equal(bad.ok, false);
  assert.match(bad.message, /bytes/);
  c.dispose();
});

await test('client: inspect and the replace plan', async () => {
  const c = make();
  const seen = await c.inspect(ENTRIES, 'assets/logo.png', png(10, 20));
  assert.deepEqual([seen.value.info.width, seen.value.info.height, seen.value.references], [10, 20, 2]);
  const plan = await c.replacePlan(ENTRIES, 'assets/logo.png', png(10, 20), png(20, 40));
  assert.deepEqual(plan.value.warnings, ['size changes from 10x20 to 20x40']);
  assert.deepEqual((await c.budget(ENTRIES, 100, 1000)).value.level, 'ok');
  c.dispose();
});

await test('client: a newer request of the same type supersedes an older one', async () => {
  const c = make();
  const first = c.references(ENTRIES, 'assets/logo.png');
  const second = c.references(ENTRIES, 'assets/other.png');
  assert.equal(await first, null);
  assert.deepEqual((await second).value, []);
  c.dispose();
});

finish('preview_asset_client');
