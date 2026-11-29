// SPDX-License-Identifier: MIT
//
// The Scene view's no-GPU box picture (issue #378): one <rect> per painted node, tied to the snapshot
// JSON, in plain Node against a minimal fake SVG DOM.
//
//   node scripts/ci/preview_scene_boxes.mjs
//
// Needs the SSR build (`npm run build:chrome --prefix designer/web`).

import assert from "node:assert/strict";
import { dirname, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const DIST = resolve(dirname(fileURLToPath(import.meta.url)), "..", "..", "designer", "web", "dist-ssr");
let mod;
try {
  mod = await import(pathToFileURL(resolve(DIST, "scene-boxes.js")).href);
} catch {
  process.stderr.write(`SETUP ERROR: ${DIST}/scene-boxes.js is missing. Build the page first:\n  npm ci --prefix designer/web && npm run build:chrome --prefix designer/web\n`);
  process.exit(2);
}
const { layoutBoxes, renderSceneBoxes } = mod;

class El {
  constructor(tag) { this.tag = tag; this.children = []; this.attrs = {}; this.hidden = false; this.textContent = ""; }
  setAttribute(k, v) { this.attrs[k] = v; }
  append(...c) { this.children.push(...c); }
  replaceChildren(...c) { this.children = c; }
  all(tag) { return this.children.flatMap((c) => (c instanceof El ? [...(c.tag === tag ? [c] : []), ...c.all(tag)] : [])); }
}
const fake = { createElementNS: (_n, t) => new El(t), createElement: (t) => new El(t) };

// The sample's snapshot shape (scene_preview.cpp): View > Text, Button; plus a node without bounds.
const doc = { nodes: [
  { kind: "View", path: "0", depth: 0, bounds: { x: 0, y: 0, width: 320, height: 240 } },
  { kind: "Text", path: "0/0", depth: 1, text: "Count: 0", bounds: { x: 0, y: 0, width: 80, height: 20 } },
  { kind: "Button", path: "0/1", depth: 1, uiId: "101", bounds: { x: 0, y: 20, width: 60, height: 24 } },
] };

let failures = 0;
function test(name, body) {
  try { body(); process.stdout.write(`ok   ${name}\n`); } catch (e) { failures++; process.stderr.write(`FAIL ${name}: ${e.message}\n`); }
}

test("one rect per node (plus the viewport frame)", () => {
  const host = new El("div");
  const n = renderSceneBoxes(host, doc, { width: 320, height: 240 }, fake);
  assert.equal(n, doc.nodes.length);
  const groups = host.all("g");
  assert.equal(groups.length, doc.nodes.length);
  assert.deepEqual(groups.map((g) => g.attrs["data-path"]), doc.nodes.map((x) => x.path));
  assert.equal(host.all("rect").length, doc.nodes.length + 1);
  assert.equal(host.hidden, false);
});

test("text nodes carry their text, others none", () => {
  const host = new El("div");
  renderSceneBoxes(host, doc, { width: 320, height: 240 }, fake);
  assert.deepEqual(host.all("text").map((t) => t.textContent), ["Count: 0"]);
});

test("rect geometry is the snapshot bounds, unscaled", () => {
  const [, text] = layoutBoxes(doc);
  assert.deepEqual([text.x, text.y, text.width, text.height], [0, 0, 80, 20]);
});

test("nodes without finite bounds are skipped, not guessed", () => {
  const boxes = layoutBoxes({ nodes: [{ kind: "X", path: "0" }, { kind: "Y", path: "1", bounds: { x: 0, y: 0, width: "?", height: 1 } }] });
  assert.equal(boxes.length, 0);
});

test("an empty or errored document hides the host and draws nothing", () => {
  const host = new El("div");
  assert.equal(renderSceneBoxes(host, { error: "unsupported" }, { width: 1, height: 1 }, fake), 0);
  assert.equal(host.hidden, true);
  assert.equal(host.children.length, 0);
});

test("re-render replaces rather than appends (viewport toggle redraws)", () => {
  const host = new El("div");
  renderSceneBoxes(host, doc, { width: 320, height: 240 }, fake);
  renderSceneBoxes(host, doc, { width: 640, height: 480 }, fake);
  assert.equal(host.all("g").length, 3);
  assert.equal(host.all("svg")[0].attrs.viewBox, "0 0 640 480");
});

process.exit(failures === 0 ? 0 : 1);
