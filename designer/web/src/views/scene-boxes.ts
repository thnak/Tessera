// SPDX-License-Identifier: MIT

// The Scene view's no-GPU picture (issue #378): the laid-out snapshot drawn as boxes in an inline SVG.
//
// It works in every browser because it needs neither WebGPU nor a font pipeline. It is a **layout
// preview, not the GPU render**: it draws what the snapshot carries (bounds, kind, text) and nothing
// the snapshot does not. A background, border or radius belongs in the scene JSON
// (`wasm_scene_entry.cpp`) before it belongs here; this file never guesses one.
//
// The geometry is a pure function (`layoutBoxes`) so a Node gate can test it without a DOM; the
// SVG builder only maps each box to one `<rect>` (plus a `<text>` for a text node).

import type { SceneDocument, SceneNode } from "./scene-render";

const SVG_NS = "http://www.w3.org/2000/svg";

export interface SceneBox {
  path: string;
  kind: string;
  depth: number;
  x: number;
  y: number;
  width: number;
  height: number;
  text: string;
}

/** One box per snapshot node that carries finite bounds, in document (preorder) order. */
export function layoutBoxes(document_: SceneDocument): SceneBox[] {
  const nodes: SceneNode[] = Array.isArray(document_.nodes) ? document_.nodes : [];
  const boxes: SceneBox[] = [];
  for (const node of nodes) {
    const b = node.bounds;
    if (!b || typeof b !== "object") {
      continue;
    }
    const [x, y, width, height] = [b.x, b.y, b.width, b.height].map(Number);
    if (![x, y, width, height].every(Number.isFinite) || width < 0 || height < 0) {
      continue;
    }
    boxes.push({
      path: String(node.path ?? ""),
      kind: String(node.kind ?? ""),
      depth: Number(node.depth) || 0,
      x,
      y,
      width,
      height,
      text: node.text ? String(node.text) : "",
    });
  }
  return boxes;
}

function svg<K extends keyof SVGElementTagNameMap>(
  doc: Document,
  tag: K,
  attributes: Record<string, string>,
): SVGElementTagNameMap[K] {
  const node = doc.createElementNS(SVG_NS, tag);
  for (const [name, value] of Object.entries(attributes)) {
    node.setAttribute(name, value);
  }
  return node;
}

/**
 * Replaces `host`'s children with the SVG picture of `document_` at `viewport` (CSS pixels; the
 * layout already applied the DPR, so the user-space unit is one CSS pixel). Returns the number of
 * boxes drawn, which equals the node count for a document whose nodes all carry bounds.
 */
export function renderSceneBoxes(
  host: HTMLElement,
  document_: SceneDocument,
  viewport: { width: number; height: number },
  doc: Document = host.ownerDocument,
): number {
  host.replaceChildren();
  const boxes = layoutBoxes(document_);
  if (boxes.length === 0) {
    host.hidden = true;
    return 0;
  }
  host.hidden = false;
  const root = svg(doc, "svg", {
    class: "scene-svg",
    viewBox: `0 0 ${viewport.width} ${viewport.height}`,
    role: "img",
    "aria-label": "Layout preview of the evaluated scene, not the GPU render",
  });
  root.append(
    svg(doc, "rect", {
      class: "scene-viewport",
      x: "0",
      y: "0",
      width: String(viewport.width),
      height: String(viewport.height),
    }),
  );
  for (const box of boxes) {
    const group = svg(doc, "g", { class: "scene-box", "data-path": box.path, "data-kind": box.kind });
    const title = svg(doc, "title", {});
    title.textContent = `${box.kind} ${box.path}`;
    group.append(
      title,
      svg(doc, "rect", {
        x: String(box.x),
        y: String(box.y),
        width: String(box.width),
        height: String(box.height),
      }),
    );
    if (box.text) {
      const label = svg(doc, "text", { x: String(box.x + 2), y: String(box.y + 12), class: "scene-text" });
      label.textContent = box.text;
      group.append(label);
    }
    root.append(group);
  }
  host.append(
    root,
    Object.assign(doc.createElement("p"), {
      className: "scene-boxes-note",
      textContent: "Layout preview, not the GPU render.",
    }),
  );
  return boxes.length;
}
