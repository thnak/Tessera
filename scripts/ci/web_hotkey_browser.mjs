// SPDX-License-Identifier: MIT
// Issue #1200: browser acceptance of the behavior route on the web driver. Boots the gallery's
// `hotkeys` page (a `useHotkeys` Ctrl+S that bumps a counter) in a real Chromium and checks what only
// a browser can show:
//   - Ctrl+S reaches the generated component through bind_behaviors (the counter repaints the canvas),
//   - the page cancels the browser's default for the chord the app owns (the save dialog),
//   - a chord nothing registered (Ctrl+K) is left to the browser and repaints nothing.
// Dev tooling next to run_web_app.mjs: CI has no WebGPU adapter, so it is run by hand on the Linux box
// (docs/design/web-target.md). Needs the `playwright` package and its Chromium.
//
//   node web_hotkey_browser.mjs <gallery_web dir with app.js>

import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';

const require = createRequire(import.meta.url);
const { chromium } = require('playwright');

const dir = path.resolve(process.argv[2] ?? '');
if (!process.argv[2] || !fs.existsSync(path.join(dir, 'app.js'))) {
  console.error('usage: web_hotkey_browser.mjs <app dir with app.js>');
  process.exit(2);
}

const types = { '.js': 'text/javascript', '.wasm': 'application/wasm', '.html': 'text/html' };
const server = http.createServer((req, res) => {
  const pathname = req.url.split('?')[0];
  if (pathname === '/favicon.ico') { res.statusCode = 204; return res.end(); }
  const name = path.join(dir, pathname === '/' ? 'index.html' : path.basename(pathname));
  if (!fs.existsSync(name)) { res.statusCode = 404; return res.end('missing'); }
  res.setHeader('Content-Type', types[path.extname(name)] ?? 'application/octet-stream');
  res.end(fs.readFileSync(name));
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const url = `http://127.0.0.1:${server.address().port}/?page=hotkeys`;

let failed = false;
const check = (ok, what) => { console.log((ok ? 'ok   ' : 'FAIL ') + what); failed ||= !ok; };

const browser = await chromium.launch({
  channel: 'chromium',
  args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan', '--use-angle=swiftshader',
    '--use-webgpu-adapter=swiftshader', '--ignore-gpu-blocklist'],
});
try {
  const page = await browser.newPage({ viewport: { width: 400, height: 300 }, deviceScaleFactor: 1 });
  const logs = [];
  page.on('console', (m) => logs.push(m.text()));
  page.on('pageerror', (e) => logs.push('pageerror: ' + e.message));
  // Runs after the canvas's own keydown handler (bubbling), so it sees what the page decided.
  await page.addInitScript(() => {
    window.__keys = [];
    window.addEventListener('keydown', (e) => window.__keys.push({ key: e.key, ctrl: e.ctrlKey, prevented: e.defaultPrevented }));
  });
  await page.goto(url);
  await page.waitForTimeout(2500);
  check(await page.evaluate(() => Boolean(navigator.gpu)), 'navigator.gpu present');
  check(!logs.some((l) => l.startsWith('pageerror') || l.includes('frame failed')), 'no page error or failed frame');

  const frames = () => logs.filter((l) => l.startsWith('web_gallery: canvas frame')).length;
  const settle = () => page.waitForTimeout(500);
  const lastKey = () => page.evaluate(() => window.__keys[window.__keys.length - 1]);

  await page.focus('#tessera-canvas');
  await settle();
  check(frames() >= 1, `the first canvas frame was submitted (${frames()})`);

  let count = frames();
  await page.keyboard.press('Control+K');
  await settle();
  const other = await lastKey();
  check(other?.key.toLowerCase() === 'k' && other.ctrl && other.prevented === false,
    'Ctrl+K (no app chord) is left to the browser: not default-prevented');
  check(frames() === count, `Ctrl+K repaints nothing (${frames() - count} frame(s))`);

  count = frames();
  await page.keyboard.press('Control+S');
  await settle();
  const save = await lastKey();
  check(save?.key.toLowerCase() === 's' && save.ctrl && save.prevented === true,
    'Ctrl+S (the app chord) is default-prevented: no browser save dialog');
  check(frames() - count === 1, `the useHotkeys callback ran and repainted once (${frames() - count} frame(s))`);

  count = frames();
  await page.keyboard.press('Control+S');
  await settle();
  check(frames() - count === 1, 'a second Ctrl+S runs the callback again');

  await page.waitForTimeout(1000);
  check(frames() === count + 1, 'an idle page repaints nothing');
  if (logs.length) console.log('page log:\n' + logs.join('\n'));
} finally {
  await browser.close();
  server.close();
}
process.exit(failed ? 1 : 0);
