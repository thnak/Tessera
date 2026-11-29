// SPDX-License-Identifier: MIT
//
// The `assets` service gate (#581, ADR-060, docs/specs/studio-services-v1.md section 17): the worker that wraps
// `asset-info.js` (references, the rename plan, inspect, the replace plan, the budget hint) and the protocol around
// it (handshake, snapshot and delta, version checks, malformed payloads as error codes). Runs under plain Node
// with no UI and no build:
//
//   node scripts/ci/preview_asset_service.mjs

import { readFileSync } from 'node:fs';
import { Worker } from 'node:worker_threads';

import { assetServiceSource } from '../../designer/web/services/asset-service.js';
import { ServiceClient } from '../../designer/web/services/client.js';
import { assert, finish, test } from './mock_test_support.mjs';

const infoText = readFileSync(new URL('../../designer/web/asset-info.js', import.meta.url), 'utf8');
const source = assetServiceSource(infoText);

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

const be32 = (n) => [(n >>> 24) & 255, (n >>> 16) & 255, (n >>> 8) & 255, n & 255];
const png = (w, h) => Uint8Array.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, ...be32(13), 0x49, 0x48, 0x44, 0x52, ...be32(w), ...be32(h), 8, 6, 0, 0, 0]);
const buf = (bytes) => bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength);

const SAMPLE = [
  [1, 'const a = <Image src="../assets/logo.png" />;\nconst b = "assets/logo.png";\n', 'ui/App.tsx'],
  [2, '.a { background: url(../assets/logo.png); }\n', 'ui/app.css'],
  [3, '{ "assets": { "images": ["assets/logo.png"] } }', 'tessera.json'],
];
const ALL = ['assets/logo.png', 'assets/icons.svg', 'ui/App.tsx', 'ui/app.css', 'tessera.json'];

async function started(entries = SAMPLE) {
  const client = new ServiceClient({ name: 'assets', createWorker: () => nodeServiceWorker(source) });
  await client.start();
  await client.setSnapshot(entries);
  return client;
}
const codeOf = (promise) => promise.then(() => null, (e) => e.code);
const apply = (text, edits) =>
  edits.slice().sort((a, b) => b.offset - a.offset).reduce((t, e) => t.slice(0, e.offset) + e.newText + t.slice(e.offset + e.length), text);

await test('worker: the handshake names the assets service and its features', async () => {
  const client = new ServiceClient({ name: 'assets', createWorker: () => nodeServiceWorker(source) });
  assert.deepEqual(await client.start(), { name: 'assets', protocol: 1, features: ['references', 'renamePlan', 'inspect', 'replacePlan', 'budget'] });
  client.dispose();
});

await test('worker: references carry file ids, paths, UTF-16 offsets and 1-based line and column', async () => {
  const client = await started();
  const r = await client.request('references', { path: 'assets/logo.png' });
  assert.deepEqual(r.references.map((x) => [x.path, x.file, x.line, x.column, x.kind]),
    [['tessera.json', 3, 1, 27, 'string'], ['ui/App.tsx', 1, 1, 23, 'string'], ['ui/App.tsx', 1, 2, 12, 'string'], ['ui/app.css', 2, 1, 22, 'url']]);
  const first = r.references.find((x) => x.path === 'ui/App.tsx');
  assert.equal(SAMPLE[0][1].slice(first.offset, first.offset + first.length), first.specifier);
  assert.deepEqual((await client.request('references', { path: 'assets/none.png' })).references, []);
  client.dispose();
});

await test('worker: a rename plan rewrites every reference, keeps the specifier style and refuses collisions', async () => {
  const client = await started();
  const plan = await client.request('renamePlan', { path: 'assets/logo.png', to: 'assets/brand.png', allPaths: ALL });
  assert.equal(plan.ok, true);
  assert.equal(plan.references, 4);
  const byFile = (id) => plan.edits.filter((e) => e.file === id);
  assert.equal(apply(SAMPLE[0][1], byFile(1)), 'const a = <Image src="../assets/brand.png" />;\nconst b = "assets/brand.png";\n');
  assert.equal(apply(SAMPLE[1][1], byFile(2)), '.a { background: url(../assets/brand.png); }\n');
  const taken = await client.request('renamePlan', { path: 'assets/logo.png', to: 'assets/icons.svg', allPaths: ALL });
  assert.deepEqual([taken.ok, taken.reason], [false, 'assets/icons.svg is already taken']);
  const ext = await client.request('renamePlan', { path: 'assets/logo.png', to: 'assets/logo.jpg', allPaths: ALL });
  assert.match(ext.warnings[0], /extension changes/);
  client.dispose();
});

await test('worker: a delta is seen by the next references request', async () => {
  const client = await started();
  await client.applyEdits([{ file: 3, offset: 0, length: 0, newText: '// "assets/logo.png"\n' }]);
  const r = await client.request('references', { path: 'assets/logo.png' });
  assert.equal(r.references.filter((x) => x.path === 'tessera.json').length, 2);
  assert.equal(await codeOf(client.request('references', { path: 1 })), 'TESSERA_STUDIO_MALFORMED');
  client.dispose();
});

await test('worker: inspect reads dimensions from the bytes that travel with the request', async () => {
  const client = await started();
  const r = await client.request('inspect', { path: 'assets/logo.png', bytes: buf(png(64, 32)) });
  assert.deepEqual([r.info.class, r.info.format, r.info.width, r.info.height, r.info.bytes, r.references], ['image', 'png', 64, 32, 29, 4]);
  assert.equal(await codeOf(client.request('inspect', { path: 'a.png', bytes: [1, 2] })), 'TESSERA_STUDIO_MALFORMED');
  client.dispose();
});

await test('worker: a replace plan warns about a size change and refuses an unreadable or oversized file', async () => {
  const client = await started();
  const ok = await client.request('replacePlan', { path: 'assets/logo.png', oldBytes: buf(png(64, 32)), newBytes: buf(png(128, 64)) });
  assert.equal(ok.ok, true);
  assert.deepEqual(ok.warnings, ['size changes from 64x32 to 128x64']);
  const bad = await client.request('replacePlan', { path: 'assets/logo.png', oldBytes: buf(png(1, 1)), newBytes: Uint8Array.from([1, 2, 3]).buffer });
  assert.deepEqual([bad.ok, bad.reason], [false, 'not a readable png image']);
  const big = await client.request('replacePlan', { path: 'assets/logo.png', oldBytes: buf(png(1, 1)), newBytes: buf(png(2, 2)), maxBytes: 10 });
  assert.match(big.reason, /over the 10 byte limit/);
  const other = await client.request('replacePlan', { path: 'notes.md', oldBytes: new ArrayBuffer(1), newBytes: new ArrayBuffer(1) });
  assert.match(other.reason, /not an image or a font/);
  client.dispose();
});

await test('worker: the budget hint and the protocol refusals', async () => {
  const client = await started();
  assert.equal((await client.request('budget', { assetBytes: 900, budgetBytes: 1000 })).level, 'warn');
  assert.equal(await codeOf(client.request('budget', { assetBytes: 'x', budgetBytes: 1 })), 'TESSERA_STUDIO_MALFORMED');
  assert.equal(await codeOf(client.request('nope', {})), 'TESSERA_STUDIO_UNKNOWN_TYPE');
  client.dispose();
  const cold = new ServiceClient({ name: 'assets', createWorker: () => nodeServiceWorker(source) });
  await cold.start();
  assert.equal(await codeOf(cold.request('budget', { assetBytes: 1, budgetBytes: 1 })), 'TESSERA_STUDIO_NO_SNAPSHOT');
  cold.dispose();
});

finish('preview_asset_service');
