// SPDX-License-Identifier: MIT

// The startup-phase control of the Studio (issue #435, slice D-S9): which stage the viewer's startup pipeline is
// frozen at, and what that stage shows. The stage ids are the stable `stage` values of
// docs/specs/startup-api-v1.md section 5.2, so the control, the diagnostics pane and the app's own metrics speak
// one vocabulary. This is the pure stage machine the preview reduces to (the framework chrome plus loading
// subtree at P2, the app UI at P4): no Wasm and no DOM, so the same input gives the same snapshot and node can
// check it. Rendering the layers is the engine's job and needs the startup pipeline compiled to Wasm.

/** The previewable stages, in pipeline order (P1, P3 and P5 produce no new visible content). */
export const STAGES = Object.freeze([
  Object.freeze({ id: 'launch', phase: 'P0', label: 'Launch screen' }),
  Object.freeze({ id: 'first_frame', phase: 'P2', label: 'First frame (loading)' }),
  Object.freeze({ id: 'interactive', phase: 'P4', label: 'Interactive (app UI)' }),
]);

export const DEFAULT_STAGE = 'interactive';

/** The stage for a phase name (`P2`, `p2`) or a stage id (`first_frame`), or null. */
export function parseStage(text) {
  const wanted = String(text).trim().toLowerCase();
  const found = STAGES.find((stage) => stage.id === wanted || stage.phase.toLowerCase() === wanted);
  return found === undefined ? null : found;
}

/**
 * What a frozen stage presents. P0 is the platform launch artifact only (a hidden window on desktop), so nothing
 * of the app or the framework is drawn; P2 is the loading subtree, never app UI (guarantee G2); P4 is the app UI
 * with the loading screen gone. Framework `WindowChrome` is drawn at P2 and P4 exactly when `titleBar` is
 * `custom`, so a custom title bar is never frameless.
 */
export function layersAt(stageId, titleBar) {
  const stage = parseStage(stageId);
  if (stage === null) {
    throw new RangeError('unknown startup stage: ' + stageId);
  }
  const custom = titleBar === 'custom';
  const shown = stage.id !== 'launch';
  return { chrome: shown && custom, loading: stage.id === 'first_frame', app: stage.id === 'interactive' };
}

/** The deterministic snapshot of a frozen stage, with the diagnostics lines the pane shows for it. */
export function snapshotAt(stageId, titleBar) {
  const stage = parseStage(stageId);
  const layers = layersAt(stageId, titleBar);
  const index = STAGES.indexOf(stage);
  const diagnostics = STAGES.slice(0, index + 1).map((entered) => 'stage ' + entered.id + ' (' + entered.phase + ') entered');
  return { stage: stage.id, phase: stage.phase, titleBar: titleBar === 'custom' ? 'custom' : 'system', layers, diagnostics };
}
