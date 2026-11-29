// SPDX-License-Identifier: MIT

// The studio's startup-phase stage machine (issue #435): stage ids match the startup spec, a custom title bar is
// never frameless at P2/P4, and the same input gives the same snapshot twice. No browser, no dependency.
//
//   node scripts/ci/studio_startup_phase.mjs

import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { STAGES, layersAt, parseStage, snapshotAt } from '../../designer/web/startup-phase.js';

let failures = 0;
async function check(name, fn) {
  try {
    await fn();
    console.log('ok   ' + name);
  } catch (error) {
    failures += 1;
    console.log('FAIL ' + name + ': ' + error.message);
  }
}

await check('stage ids and phases match the startup spec table', async () => {
  const spec = await readFile(new URL('../../docs/specs/startup-api-v1.md', import.meta.url), 'utf8');
  for (const stage of STAGES) {
    assert.ok(spec.includes('| `' + stage.id + '` (' + stage.phase + ') |'), stage.id + ' is not in the spec table');
  }
});

await check('parseStage takes a phase or an id and rejects the rest', () => {
  assert.equal(parseStage('P2').id, 'first_frame');
  assert.equal(parseStage(' interactive ').phase, 'P4');
  assert.equal(parseStage('p0').id, 'launch');
  assert.equal(parseStage('P3'), null);
});

await check('P0 draws nothing, P2 draws loading never app, P4 draws app never loading', () => {
  assert.deepEqual(layersAt('launch', 'custom'), { chrome: false, loading: false, app: false });
  assert.deepEqual(layersAt('first_frame', 'system'), { chrome: false, loading: true, app: false });
  assert.deepEqual(layersAt('interactive', 'system'), { chrome: false, loading: false, app: true });
});

await check('a custom title bar is never frameless at P2 and P4', () => {
  assert.equal(layersAt('first_frame', 'custom').chrome, true);
  assert.equal(layersAt('interactive', 'custom').chrome, true);
});

await check('the same input gives the same snapshot twice, with cumulative diagnostics', () => {
  const first = JSON.stringify(snapshotAt('first_frame', 'custom'));
  assert.equal(first, JSON.stringify(snapshotAt('first_frame', 'custom')));
  assert.deepEqual(snapshotAt('interactive', 'system').diagnostics, [
    'stage launch (P0) entered',
    'stage first_frame (P2) entered',
    'stage interactive (P4) entered',
  ]);
});

await check('an unknown stage throws', () => {
  assert.throws(() => layersAt('background_init', 'system'), RangeError);
});

process.exit(failures === 0 ? 0 : 1);
