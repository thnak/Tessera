#!/usr/bin/env node
// SPDX-License-Identifier: MIT
/**
 * UA per-state audit (issue #606, ADR-063): what Chromium really paints for a control in each state.
 * Computed values say what Chrome's sheet declares; the pixel samples say what reaches the screen
 * (the `auto` focus ring is not what its computed value says). Both are written as JSON, and the
 * values the Tessera sheet copies are pinned in tests/unit/ua_stylesheet_tests.cpp.
 *
 *   node scripts/ua_audit/states.mjs [--chrome <chrome>] [--out out/ua_states]
 */
import { mkdirSync, writeFileSync } from 'node:fs';
import { resolve, join } from 'node:path';
import { createRequire } from 'node:module';

const arg = (n, d) => { const i = process.argv.indexOf(n); return i >= 0 && process.argv[i + 1] ? process.argv[i + 1] : d; };
const out = resolve(arg('--out', 'out/ua_states'));
const chromePath = arg('--chrome', null);
const require = createRequire(import.meta.url);
const { chromium } = require('playwright');
mkdirSync(out, { recursive: true });

const elements = {
  button: '<button id="t">Go</button>',
  input: '<input id="t" placeholder="Name">',
  textarea: '<textarea id="t" placeholder="Name"></textarea>',
  link: '<a id="t" href="https://example.invalid/">Text</a>',
  anchor: '<a id="t">Text</a>',
  box: '<div id="t" tabindex="0">Text</div>',
};
const properties = ['color', 'background-color', 'border-top-color', 'border-top-width', 'border-top-style',
  'border-top-left-radius', 'outline-color', 'outline-style', 'outline-width', 'outline-offset', 'cursor',
  'text-decoration-line', 'caret-color'];

const browser = await chromium.launch(chromePath ? { executablePath: chromePath } : {});
const page = await browser.newPage({ viewport: { width: 300, height: 120 }, deviceScaleFactor: 1 });
const results = {};
for (const [name, html] of Object.entries(elements)) {
  for (const state of ['default', 'hover', 'active', 'focus-visible', 'disabled']) {
    if (state === 'disabled' && ['link', 'anchor', 'box'].includes(name)) continue;
    // Leave the element before releasing, or releasing an `:active` link follows it.
    await page.mouse.move(299, 119);
    await page.mouse.up();
    await page.setContent(`<!doctype html><html><body style="margin:20px;background:#fff">${html}</body></html>`);
    const target = page.locator('#t');
    const box = await target.boundingBox();
    const center = [box.x + box.width / 2, box.y + box.height / 2];
    if (state === 'disabled') await target.evaluate((e) => { e.disabled = true; });
    if (state === 'hover' || state === 'active') await page.mouse.move(...center);
    if (state === 'active') await page.mouse.down();
    if (state === 'focus-visible') await page.keyboard.press('Tab');
    const computed = await target.evaluate((e, props) => {
      const cs = getComputedStyle(e);
      const values = Object.fromEntries(props.map((p) => [p, cs.getPropertyValue(p)]));
      if ('placeholder' in e && e.placeholder) values['placeholder-color'] = getComputedStyle(e, '::placeholder').color;
      return values;
    }, properties);
    const shot = await page.screenshot({ caret: 'initial' });
    writeFileSync(join(out, `${name}-${state}.png`), shot);
    // The pixel column through the middle of the box, from 5px outside the left edge to 4px inside:
    // ring, gap, border and face in the order they are painted.
    const column = await page.evaluate(async ([data, x, y]) => {
      const image = new Image();
      image.src = 'data:image/png;base64,' + data;
      await image.decode();
      const canvas = document.createElement('canvas');
      canvas.width = image.width;
      canvas.height = image.height;
      const context = canvas.getContext('2d');
      context.drawImage(image, 0, 0);
      return Array.from({ length: 9 }, (_, i) => {
        const [r, g, b] = context.getImageData(x - 5 + i, y, 1, 1).data;
        return '#' + [r, g, b].map((v) => v.toString(16).padStart(2, '0')).join('');
      });
    }, [shot.toString('base64'), Math.round(box.x), Math.round(center[1])]);
    results[`${name}:${state}`] = { box: [box.x, box.y, box.width, box.height], computed, pixels: column.join(' ') };
  }
}
// The default selection highlight, read from a painted selection over blank space in the glyph box.
await page.setContent('<!doctype html><html><body style="margin:20px;background:#fff"><div id="t" style="font:40px monospace;width:max-content">&nbsp;&nbsp;&nbsp;</div></body></html>');
await page.evaluate(() => window.getSelection().selectAllChildren(document.getElementById('t')));
const shot = await page.screenshot();
results.selection = { pixel: await page.evaluate(async (data) => {
  const image = new Image();
  image.src = 'data:image/png;base64,' + data;
  await image.decode();
  const canvas = document.createElement('canvas');
  canvas.width = image.width;
  canvas.height = image.height;
  const context = canvas.getContext('2d');
  context.drawImage(image, 0, 0);
  const [r, g, b] = context.getImageData(30, 40, 1, 1).data;
  return '#' + [r, g, b].map((v) => v.toString(16).padStart(2, '0')).join('');
}, shot.toString('base64')) };
await browser.close();
writeFileSync(join(out, 'states.json'), JSON.stringify(results, null, 2));
for (const [key, value] of Object.entries(results)) console.log(key, JSON.stringify(value));
