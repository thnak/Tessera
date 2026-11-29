// The combined acceptance for #390 x #444: **the author's stylesheet survives a live edit**.
//
// Each feature's own probe stops short of this. `author-css-390.mjs` changes the sheet and presses a
// button (a cold start, `#restart-app` after #444's rename); `preview_browser_live_edit.mjs` types into
// the source with the page's shipped comment-only sheet, so the built-in look is in force and a
// stylesheet regression on the edit path would be invisible to both.
//
// The failure this probe exists to catch is specific and silent: #444 replaced the stateless
// `tessera_canvas_frame(source, ..., stylesheet, ...)` with `tessera_canvas_apply(...)` then
// `tessera_canvas_draw()`. The sheet argument belongs on the **apply** (the call that re-evaluates);
// `draw` takes no strings. If the merge had put it on `draw` -- or dropped it from `apply` -- every
// subsequent keystroke would re-evaluate the source against the built-in sheet and repaint in the
// engine's default blue, with no error anywhere. So the assertion is a *colour read after a keystroke*,
// not a status string: the canvas must still be the author's red.
//
// **Why the colour is the resolved style and not a pixel.** Headless Chromium does not composite a presented
// WebGPU frame, so an element screenshot is flat white; the probe reads `tessera_canvas_style` (same seam as
// `preview_browser_author_css.mjs`).
//
// Not a repository test: run it from a directory whose node_modules has playwright.
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { extname, join, normalize } from 'node:path';
import { launchGpuBrowser } from './browser_gpu.mjs';
import { ENTRY, computedStyle, editEntry, editSheet, rgbOf, selectFile, tab, uiIdAt } from './studio_project.mjs';

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.wasm': 'application/wasm',
  '.ttf': 'font/ttf',
  '.txt': 'text/plain; charset=utf-8',
  '.tsx': 'text/plain; charset=utf-8',
};

const site = process.argv[2] ?? 'build/pages';

const server = createServer(async (request, response) => {
  const url = new URL(request.url, 'http://127.0.0.1');
  let path = normalize(decodeURIComponent(url.pathname));
  if (path === '/' || path === '\\') path = '/index.html';
  try {
    const body = await readFile(join(site, path));
    response.writeHead(200, {
      'content-type': MIME[extname(path).toLowerCase()] ?? 'application/octet-stream',
      'cache-control': 'no-store',
    });
    response.end(body);
  } catch {
    response.writeHead(404, { 'content-type': 'text/plain' });
    response.end('not found');
  }
});
await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
const base = `http://127.0.0.1:${server.address().port}`;

const browser = await launchGpuBrowser();
const page = await (await browser.newContext()).newPage();
const consoleErrors = [];
page.on('console', (message) => {
  if (message.type() === 'error') consoleErrors.push(message.text());
});
page.on('pageerror', (error) => consoleErrors.push(`pageerror: ${String(error)}`));
await page.goto(base, { waitUntil: 'load' });

let failures = 0;
function check(name, ok, detail) {
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}${detail ? '  -- ' + detail : ''}`);
  if (!ok) failures += 1;
}

const status = async () => (await page.locator('#canvas-status').textContent())?.trim();

// The colour the cascade resolved for a node of the evaluated scene, read through the canvas session's seam.
// A screenshot cannot carry this: headless Chromium does not composite a presented WebGPU frame (the image is a
// flat white/black whatever the frame holds), so the pixel read this probe used to do compared nothing. The sheet
// is the input under test, and the resolved style is the exact thing a dropped sheet would change.
async function canvasColour() {
  const node = await uiIdAt(page);
  const colour = node === null ? null : rgbOf(await computedStyle(page, node, 'background-color'));
  return colour ?? { r: 0, g: 0, b: 0 };
}

const describe = (colour) => `rgb(${colour.r}, ${colour.g}, ${colour.b})`;

// The debounce (150 ms) plus the apply and a frame, with margin. Same value the live-edit probe uses.
const settle = (extra = 900) => page.waitForTimeout(extra);

// Types one character at the caret and fires `input`, exactly as `preview_browser_live_edit.mjs` does:
// the page's live-edit trigger listens on `input`, not on a key event, so this is the hot path.
async function typeCharacter(character) {
  await page.evaluate((text) => {
    const editor = window.__tesseraEditor;
    editor.edit(editor.text() + text);
  }, character);
}

// Replaces `from` with `to` inside the source buffer and fires `input`. Every edit below goes through
// this rather than appending at the end: the source is a whole module, so a character after the closing
// brace would stop it parsing and the step would test the error path instead of the apply path.
async function editSource(from, to) {
  const changed = await page.evaluate(
    ([a, b]) => {
      const editor = window.__tesseraEditor;
      const text = editor.text();
      if (!text.includes(a)) {
        return false;
      }
      editor.edit(text.replace(a, b));
      return true;
    },
    [from, to],
  );
  if (!changed) {
    throw new Error(`the source did not contain ${JSON.stringify(from)}`);
  }
}

const SOURCE = `export function Screen(): Node {
  const [count, setCount] = useState<int>(5);
  return (
    <View className="page">
      <Text className="title">Author CSS {count}</Text>
      <Button onClick={() => setCount(count + 1)}>Go</Button>
    </View>
  );
}
`;

// The same sheet `author-css-390.mjs` calls case 2: an unmistakable red that no built-in default can
// produce (the engine's fallback measures rgb(18, 31, 53), blue-dominant).
const RED_CSS = `.page { display: flex; flex-direction: column; background-color: rgb(220, 30, 30); width: 320px; height: 240px; }
.title { color: rgb(255, 255, 255); height: 24px; font-size: 16px; }
Button { width: 300px; height: 200px; background-color: rgb(240, 20, 20); }
`;

await tab(page, 'canvas');
await page.waitForTimeout(600);

// --- 1. Apply author CSS through the cold start, and confirm it paints -------------------------------
await editEntry(page, SOURCE);
await editSheet(page, RED_CSS);
await page.locator('#restart-app').click();
await settle(2500);
check('author CSS applied: the canvas draws', /draw call/.test((await status()) ?? ''), await status());
const before = await canvasColour();
check(
  'author CSS applied: the frame is the author red, not the built-in blue',
  before.r > before.b + 60,
  describe(before),
);

// --- 2. The live edit: a source change with no button -------------------------------------------
// The edit changes the **initializer** and the text a person reads, which is a real re-evaluation.
// Changing the initializer is #444's own sharper test: a re-initialisation would visibly reset the
// cell, so the two facts below cannot both be satisfied by a cold start.
//
// It must NOT be a restart: the apply path is the only path #390's sheet now travels on.
const beforeEditState = (
  await page.evaluate(() => document.getElementById('stat-state')?.textContent ?? '')
).trim();
check(
  'the state row exists, so a carried cell is observable on the canvas pane',
  beforeEditState.length > 0,
  beforeEditState || '(no cells)',
);
const initial = /count=(-?\d+)/.exec(beforeEditState);
check(
  'a fresh document starts at its initializer (5)',
  initial !== null && Number(initial[1]) === 5,
  beforeEditState,
);

// The editor shows the stylesheet after the edit above; the live edit is a source edit.
await selectFile(page, ENTRY);
await page.evaluate(() => {
  const editor = window.__tesseraEditor;
  editor.edit(editor.text().replace('useState<int>(5)', 'useState<int>(0)').replace('Author CSS', 'Author CSS!'));
});
await settle();

const afterEdit = await canvasColour();
check(
  'the live edit kept the author stylesheet (the frame is still the author red)',
  afterEdit.r > afterEdit.b + 60,
  `${describe(before)} -> ${describe(afterEdit)}`,
);
check(
  'the live edit did not fall back to the built-in blue',
  !(afterEdit.b > afterEdit.r + 8),
  describe(afterEdit),
);

const stateAfterEdit = (
  await page.evaluate(() => document.getElementById('stat-state')?.textContent ?? '')
).trim();
const cellValue = (text) => {
  const match = /count=(-?\d+)/.exec(text);
  return match ? Number(match[1]) : null;
};
check(
  'the live edit carried the count (a restart would have re-initialised it to 0)',
  cellValue(stateAfterEdit) === 5,
  `${beforeEditState} -> ${stateAfterEdit}`,
);

// --- 4. The same edit, one more burst: the sheet still survives a second apply ----------------------
await editSource('Author CSS!', 'Author CSS!!');
await settle();
const afterSecond = await canvasColour();
check(
  'a second live edit still paints the author red',
  afterSecond.r > afterSecond.b + 60,
  `${describe(afterEdit)} -> ${describe(afterSecond)}`,
);

// --- 5. A stylesheet edited live also reaches the canvas ------------------------------------------
// This is the other direction of the same union: the sheet is an input to the apply, so changing it
// and then making one source edit -- no button -- must repaint in the new colour, and the sheet is part
// of the session's reuse tuple, so the new text re-resolves style rather than reusing the old cascade.
const GREEN_CSS = `.page, Button { display: flex; flex-direction: column; background-color: rgb(20, 160, 60); width: 320px; height: 240px; }
.title { color: rgb(0, 0, 0); height: 24px; }
`;
await editSheet(page, GREEN_CSS);
await selectFile(page, ENTRY);
// A real text edit inside the source, not an appended character: appending to the end of the module
// leaves the closing brace after the new text and the source stops parsing, which is a different test.
await editSource('Author CSS!!', 'Author CSS day');
await settle();
const afterCssEdit = await canvasColour();
check(
  'a stylesheet changed without pressing Restart reaches the canvas on the live apply',
  afterCssEdit.g > afterCssEdit.r + 40 && afterCssEdit.g > afterCssEdit.b + 40,
  describe(afterCssEdit),
);

check('No console errors', consoleErrors.length === 0, consoleErrors.slice(0, 3).join(' | ') || 'none');

console.log(
  `\n${failures === 0 ? 'all combined author-CSS x live-edit checks passed' : `${failures} check(s) failed`}`,
);
await browser.close();
server.close();
process.exit(failures === 0 ? 0 : 1);
