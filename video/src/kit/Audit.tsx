// Layout audit: after every frame is drawn, look at the real DOM and report rule violations.
// Only active when the composition is rendered with {"audit": true} (npm run audit); a normal render pays nothing.
//   - text smaller than 28 px
//   - text outside the 80 px side margins, or (outside header, captions and rule) outside y 116..900
//   - text that spills out of its own box (a line that did not fit)
//   - two visible texts that overlap
// Add data-audit="skip" to a subtree that is deliberately clipped or layered (a terminal, a scrolling ledger),
// and data-audit="chrome" to the header, captions and rule, which sit outside the content band. Text inside
// data-audit="take" (overlays on the take) is held to the stage instead: y 0..886, the side margins as usual.
import React, { useEffect } from 'react';
import { useCurrentFrame } from 'remotion';
import { band, space, W } from './theme';

type R = { l: number; t: number; r: number; b: number };

const opacityOf = (start: Element | null) => {
  let o = 1;
  let el: Element | null = start;
  while (el && el instanceof HTMLElement) {
    o *= Number(getComputedStyle(el).opacity);
    el = el.parentElement;
  }
  return o;
};
const skipped = (el: Element) => !!el.closest('[data-audit="skip"]');
const chrome = (el: Element) => !!el.closest('[data-audit="chrome"]');
const onTake = (el: Element) => !!el.closest('[data-audit="take"]');

function textRect(el: Element, o: DOMRect): R | null {
  let rect: R | null = null;
  for (const n of Array.from(el.childNodes)) {
    if (n.nodeType !== 3 || !(n.textContent ?? '').trim()) continue;
    const range = document.createRange();
    range.selectNodeContents(n);
    for (const q of Array.from(range.getClientRects())) {
      if (q.width < 1) continue;
      const l = q.left - o.left;
      const t = q.top - o.top;
      const r = q.right - o.left;
      const b = q.bottom - o.top;
      rect = rect ? { l: Math.min(rect.l, l), t: Math.min(rect.t, t), r: Math.max(rect.r, r), b: Math.max(rect.b, b) } : { l, t, r, b };
    }
  }
  return rect;
}

export function auditFrame(root: HTMLElement, frame: number): string[] {
  const out: string[] = [];
  const origin = root.getBoundingClientRect();
  const items: { el: Element; r: R; txt: string }[] = [];
  for (const el of Array.from(root.querySelectorAll('*'))) {
    if (skipped(el)) continue;
    const r = textRect(el, origin);
    if (!r) continue;
    if (opacityOf(el) < 0.7) continue;
    const txt = (el.textContent ?? '').trim().slice(0, 40);
    const cs = getComputedStyle(el);
    if (parseFloat(cs.fontSize) < 28 - 0.01) out.push(`small text ${cs.fontSize}: "${txt}"`);
    if (r.l < space.margin - 2 || r.r > W - space.margin + 2) out.push(`outside the side margins (${Math.round(r.l)}..${Math.round(r.r)}): "${txt}"`);
    if (onTake(el)) {
      if (r.t < -2 || r.b > band.stageBottom + 2) out.push(`outside the stage (y ${Math.round(r.t)}..${Math.round(r.b)}): "${txt}"`);
    } else if (!chrome(el) && (r.t < band.contentTop - 2 || r.b > band.contentBottom + 2)) out.push(`outside the content band (y ${Math.round(r.t)}..${Math.round(r.b)}): "${txt}"`);
    if (el instanceof HTMLElement && cs.display !== 'inline' && el.scrollWidth > el.clientWidth + 1 && cs.overflow === 'visible') out.push(`text spills out of its box (${el.scrollWidth} > ${el.clientWidth}): "${txt}"`);
    items.push({ el, r, txt });
  }
  for (let i = 0; i < items.length; i++) {
    for (let j = i + 1; j < items.length; j++) {
      const a = items[i];
      const b = items[j];
      if (a.el.contains(b.el) || b.el.contains(a.el)) continue;
      const w = Math.min(a.r.r, b.r.r) - Math.max(a.r.l, b.r.l);
      const h = Math.min(a.r.b, b.r.b) - Math.max(a.r.t, b.r.t);
      if (w > 3 && h > 3) out.push(`overlap: "${a.txt}" and "${b.txt}"`);
    }
  }
  return out.map((m) => `AUDIT f${frame} ${m}`);
}

export const LayoutAudit: React.FC<{ rootId: string }> = ({ rootId }) => {
  const frame = useCurrentFrame();
  useEffect(() => {
    const root = document.getElementById(rootId);
    if (!root) return;
    for (const line of auditFrame(root, frame)) console.log(line);
  });
  return null;
};
