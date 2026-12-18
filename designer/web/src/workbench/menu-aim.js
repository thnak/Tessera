// SPDX-License-Identifier: MIT

// Hover intent for the Studio menu bar (issue #1890, docs/specs/use-menu-aim-v1.md): the same
// dynamic triangle geometry as the engine `useMenuAim` behavior, as pure ES modules so the Node
// gate can drive every trace with a manual clock and no DOM. The React renderer only supplies
// pointer points and DOM boxes; all decisions live here.
//
// Geometry: the apex is the pointer sample that opened the submenu or last rested on its anchor
// item; the two near corners of the panel rect are picked by squared distance (ties break in
// top-left, top-right, bottom-right, bottom-left order); containment is a cross-product test in
// double precision with closed edges and no square root. The state machine holds while the pointer
// is on the anchor, on the panel or inside the triangle, leaves immediately outside it, and
// reports idle after `idleMs` (150 ms default) of resting inside the triangle away from the anchor
// and panel.

export const DEFAULT_MENU_AIM_IDLE_MS = 150;

/** Any rect-like box (`DOMRect` or a plain `{x, y, width, height}`). */
export function aimRect(rect) {
  if (rect === null || rect === undefined) {
    return null;
  }
  const x = Number(rect.x ?? rect.left ?? 0);
  const y = Number(rect.y ?? rect.top ?? 0);
  const width = Number(rect.width ?? 0);
  const height = Number(rect.height ?? 0);
  return { x, y, width, height };
}

function distanceSquared(a, b) {
  const dx = a.x - b.x;
  const dy = a.y - b.y;
  return dx * dx + dy * dy;
}

/** The two corners of `panel` nearest `apex`, in deterministic tie-break order. */
export function menuAimNearCorners(apex, panel) {
  const r = aimRect(panel);
  if (r === null || apex === null || apex === undefined) {
    return null;
  }
  const corners = [
    { x: r.x, y: r.y },
    { x: r.x + r.width, y: r.y },
    { x: r.x + r.width, y: r.y + r.height },
    { x: r.x, y: r.y + r.height },
  ];
  const distances = corners.map((corner) => distanceSquared(apex, corner));
  const order = [0, 1, 2, 3];
  for (let i = 1; i < 4; i += 1) {
    const key = order[i];
    let j = i;
    while (j > 0 && (distances[order[j - 1]] > distances[key] || (distances[order[j - 1]] === distances[key] && order[j - 1] > key))) {
      order[j] = order[j - 1];
      j -= 1;
    }
    order[j] = key;
  }
  return [corners[order[0]], corners[order[1]]];
}

/** The aim triangle from `apex` to the two near corners of `panel`. */
export function menuAimTriangle(apex, panel) {
  const r = aimRect(panel);
  const near = menuAimNearCorners(apex, r);
  if (near === null || apex === null || apex === undefined) {
    return null;
  }
  return { apex: { x: apex.x, y: apex.y }, nearA: near[0], nearB: near[1] };
}

function cross(a, b, p) {
  return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
}

/** Closed triangle test in double precision; a degenerate triangle contains nothing. */
export function menuAimInTriangle(point, triangle) {
  if (point === null || point === undefined || triangle === null || triangle === undefined) {
    return false;
  }
  const area = cross(triangle.apex, triangle.nearA, triangle.nearB);
  if (area === 0 || !Number.isFinite(area)) {
    return false;
  }
  const d0 = cross(triangle.apex, triangle.nearA, point);
  const d1 = cross(triangle.nearA, triangle.nearB, point);
  const d2 = cross(triangle.nearB, triangle.apex, point);
  const negative = d0 < 0 || d1 < 0 || d2 < 0;
  const positive = d0 > 0 || d1 > 0 || d2 > 0;
  return !(negative && positive);
}

/** Inclusive panel rect test; a zero-area rect contains nothing. */
export function menuAimInRect(point, rect) {
  const r = aimRect(rect);
  if (point === null || point === undefined || r === null || !(r.width > 0) || !(r.height > 0)) {
    return false;
  }
  return point.x >= r.x && point.x <= r.x + r.width && point.y >= r.y && point.y <= r.y + r.height;
}

export function menuAimOnRectEdge(point, rect) {
  const r = aimRect(rect);
  if (!menuAimInRect(point, r)) {
    return false;
  }
  return point.x === r.x || point.x === r.x + r.width || point.y === r.y || point.y === r.y + r.height;
}

/**
 * The per-open-submenu state machine. `start(key, point)` activates an aim at `point`; `sample`
 * feeds one pointer sample with the live anchor and panel boxes and returns `{ holding, leaving,
 * idle, deadline }`; `tick(nowMs)` reports the idle threshold once it has passed. Every method is
 * pure with respect to the caller's clock: `nowMs` is passed in, so tests use a manual clock.
 */
export function createMenuAimState({ idleMs = DEFAULT_MENU_AIM_IDLE_MS } = {}) {
  const threshold = Number.isFinite(idleMs) && idleMs >= 0 ? idleMs : DEFAULT_MENU_AIM_IDLE_MS;
  let activeKey = null;
  let apex = null;
  let idleTracking = false;
  let idleReached = false;
  let deadline = null;

  const copyPoint = (point) => (point === null || point === undefined ? null : { x: Number(point.x), y: Number(point.y) });

  function clearIdle() {
    idleTracking = false;
    idleReached = false;
    deadline = null;
  }

  function start(key, point) {
    activeKey = key;
    apex = copyPoint(point);
    clearIdle();
  }

  function stop() {
    activeKey = null;
    apex = null;
    clearIdle();
  }

  function holds(point, rects = {}) {
    if (activeKey === null || apex === null || point === null || point === undefined) {
      return false;
    }
    const p = copyPoint(point);
    const panel = aimRect(rects.panelRect);
    const anchor = aimRect(rects.anchorRect);
    if (panel !== null && menuAimInRect(p, panel)) {
      return true;
    }
    if (anchor !== null && menuAimInRect(p, anchor)) {
      return true;
    }
    if (panel === null) {
      return false;
    }
    const anchorPoint = anchor !== null && menuAimInRect(p, anchor) ? p : apex;
    const triangle = menuAimTriangle(anchorPoint, panel);
    return triangle !== null && menuAimInTriangle(p, triangle);
  }

  function sample(point, rects = {}, nowMs = 0) {
    const result = { holding: false, leaving: false, idle: false, deadline: null };
    if (activeKey === null || apex === null || point === null || point === undefined) {
      clearIdle();
      return result;
    }
    const p = copyPoint(point);
    const panel = aimRect(rects.panelRect);
    const anchor = aimRect(rects.anchorRect);
    const inAnchor = anchor !== null && menuAimInRect(p, anchor);
    if (inAnchor) {
      apex = p;
    }
    const inPanel = panel !== null && menuAimInRect(p, panel);
    let holding = inAnchor || inPanel;
    if (!holding && panel !== null) {
      const triangle = menuAimTriangle(apex, panel);
      holding = triangle !== null && menuAimInTriangle(p, triangle);
    }
    result.holding = holding;
    result.leaving = !holding;
    if (!holding) {
      clearIdle();
      return result;
    }
    const candidate = !inAnchor && !inPanel;
    if (candidate) {
      // Each pointer sample restarts the idle clock, exactly as the engine behavior does when the
      // sample sequence advances.
      idleTracking = true;
      idleReached = false;
      deadline = Number(nowMs) + threshold;
    } else {
      clearIdle();
    }
    result.deadline = deadline;
    return result;
  }

  function tick(nowMs) {
    if (idleTracking && !idleReached && deadline !== null && Number(nowMs) >= deadline) {
      idleReached = true;
      deadline = null;
    }
    return { idle: idleReached, deadline };
  }

  return {
    start,
    stop,
    holds,
    sample,
    tick,
    activeKey: () => activeKey,
    apex: () => (apex === null ? null : { ...apex }),
    deadline: () => deadline,
    idleMs: () => threshold,
  };
}
