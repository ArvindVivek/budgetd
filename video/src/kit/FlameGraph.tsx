// Draws a real ntoflame flame graph (frames and palette read from the .svg by scripts/prep.mjs)
// so it can be built up by depth, zoomed to a subtree, dimmed around a set of frames and annotated.
import React from 'react';
import { useCurrentFrame } from 'remotion';
import { clamp, color, easeInOut, fade, font, lerp, tw } from './theme';

export type FlameFrame = { x: number; w: number; d: number; n: string; m: string; c: string };
export type FlameData = { id: string; source: string; title: string; sub: string; total: number; depth: number; palette: Record<string, string>; frames: FlameFrame[] };

export type FlameView = {
  /** Frame at which the view starts moving to this state. */
  at: number;
  /** Visible range in samples. */
  x0: number;
  x1: number;
  /** Depth drawn on the bottom row. */
  d0: number;
  rowH: number;
  ease?: number;
};

export type FlameFocus = { from: number; to: number; pick: (f: FlameFrame) => boolean };

export type FlameNote = {
  from: number;
  to: number;
  /** The frame the note points at (first match). */
  pick: (f: FlameFrame) => boolean;
  text: string;
  sub?: string;
  side?: 'above' | 'right' | 'left';
};

/** View that shows the subtree under one frame. */
export const viewOf = (f: FlameFrame, at: number, rowH: number, pad = 0.02, below = 0): FlameView => ({
  at,
  x0: f.x - f.w * pad,
  x1: f.x + f.w * (1 + pad),
  d0: Math.max(0, f.d - below),
  rowH,
});

export const FlameGraph: React.FC<{
  data: FlameData;
  width: number;
  height: number;
  views: FlameView[];
  /** Frames appear from the root upward: `start` frame, `perDepth` frames between rows. */
  reveal?: { start: number; perDepth: number };
  focus?: FlameFocus[];
  notes?: FlameNote[];
  fontSize?: number;
  style?: React.CSSProperties;
}> = ({ data, width, height, views, reveal, focus = [], notes = [], fontSize, style }) => {
  const frame = useCurrentFrame();
  const vs = [...views].sort((a, b) => a.at - b.at);
  let v = { x0: vs[0].x0, x1: vs[0].x1, d0: vs[0].d0, rowH: vs[0].rowH };
  for (let i = 1; i < vs.length; i++) {
    if (frame < vs[i].at) break;
    const p = tw(frame, vs[i].at, vs[i].ease ?? 30, easeInOut);
    v = { x0: lerp(v.x0, vs[i].x0, p), x1: lerp(v.x1, vs[i].x1, p), d0: lerp(v.d0, vs[i].d0, p), rowH: lerp(v.rowH, vs[i].rowH, p) };
  }
  const fs = fontSize ?? Math.min(36, Math.round(v.rowH * 0.62));
  const charW = fs * 0.6;
  const scale = width / (v.x1 - v.x0);
  const rect = (f: FlameFrame) => {
    const xa = (f.x - v.x0) * scale;
    const xb = (f.x + f.w - v.x0) * scale;
    return { xa, xb, y: height - (f.d - v.d0 + 1) * v.rowH };
  };

  const activeFocus = focus.map((f) => ({ f, a: fade(frame, f.from, f.to, 12) })).filter((x) => x.a > 0);
  const dim = Math.max(0, ...activeFocus.map((x) => x.a));

  const boxes: React.ReactNode[] = [];
  data.frames.forEach((f, i) => {
    const { xa, xb, y } = rect(f);
    const left = Math.max(xa, 0);
    const right = Math.min(xb, width);
    const w = right - left - 1.5;
    if (w < 1 || y > height || y + v.rowH < 0) return;
    const appear = reveal ? tw(frame, reveal.start + f.d * reveal.perDepth, 10) : 1;
    if (appear <= 0) return;
    const picked = activeFocus.some((x) => x.f.pick(f));
    const isWait = f.c === 'wait';
    const bg = isWait
      ? `repeating-linear-gradient(45deg, ${data.palette['wait-bg']} 0 6px, ${data.palette['wait-line']} 6px 9px)`
      : (data.palette[f.c] ?? data.palette.unres ?? '#a39a8f');
    const chars = Math.floor((w - 14) / charW);
    const label = chars >= f.n.length ? f.n : chars >= 4 ? f.n.slice(0, chars - 1) + '…' : '';
    boxes.push(
      <div
        key={i}
        style={{
          position: 'absolute',
          left,
          top: y + 1 + (1 - appear) * 10,
          width: w,
          height: v.rowH - 2.5,
          borderRadius: 4,
          background: bg,
          opacity: appear * (picked ? 1 : lerp(1, 0.2, dim)),
          outline: picked ? `${lerp(0, 3, dim)}px solid ${color.ink}` : undefined,
          overflow: 'hidden',
          whiteSpace: 'pre',
          fontFamily: font.mono,
          fontSize: fs,
          fontWeight: isWait ? 700 : 400,
          lineHeight: `${v.rowH - 2.5}px`,
          color: color.accentInk,
          paddingLeft: 7,
          boxSizing: 'border-box',
        }}
      >
        {label}
      </div>,
    );
  });

  const callouts = notes.map((n, k) => {
    const a = fade(frame, n.from, n.to, 10);
    if (a <= 0) return null;
    const f = data.frames.find(n.pick);
    if (!f) throw new Error(`flame note "${n.text}": no frame matches`);
    const { xa, xb, y } = rect(f);
    const cx = clamp((Math.max(xa, 0) + Math.min(xb, width)) / 2, 0, width);
    const side = n.side ?? 'above';
    const boxW = Math.max(n.text.length * 19 + 48, (n.sub?.length ?? 0) * 15.5 + 48);
    const boxH = n.sub ? 104 : 62;
    const gap = 34;
    let bx: number;
    let by: number;
    if (side === 'above') {
      bx = clamp(cx - boxW / 2, 0, width - boxW);
      by = y - gap - boxH;
    } else if (side === 'right') {
      bx = Math.min(xb, width) + gap;
      by = y + v.rowH / 2 - boxH / 2;
    } else {
      bx = Math.max(xa, 0) - gap - boxW;
      by = y + v.rowH / 2 - boxH / 2;
    }
    const line =
      side === 'above'
        ? { left: cx - 1.5, top: by + boxH, width: 3, height: gap * a }
        : side === 'right'
          ? { left: Math.min(xb, width), top: y + v.rowH / 2 - 1.5, width: gap * a, height: 3 }
          : { left: Math.max(xa, 0) - gap * a, top: y + v.rowH / 2 - 1.5, width: gap * a, height: 3 };
    return (
      <React.Fragment key={`n${k}`}>
        <div style={{ position: 'absolute', background: color.ink, ...line, opacity: a }} />
        <div
          style={{
            position: 'absolute',
            left: bx,
            top: by + (1 - a) * 8,
            width: boxW,
            height: boxH,
            boxSizing: 'border-box',
            padding: '10px 22px',
            borderRadius: 12,
            background: color.ink,
            color: color.accentInk,
            fontFamily: font.sans,
            opacity: a,
            boxShadow: '0 10px 40px rgba(0,0,0,0.5)',
          }}
        >
          <div style={{ fontSize: 34, fontWeight: 700, lineHeight: '42px', whiteSpace: 'nowrap' }}>{n.text}</div>
          {n.sub ? <div style={{ fontSize: 28, fontWeight: 500, lineHeight: '40px', whiteSpace: 'nowrap', opacity: 0.8 }}>{n.sub}</div> : null}
        </div>
      </React.Fragment>
    );
  });

  return (
    <div style={{ position: 'relative', width, height, ...style }}>
      <div style={{ position: 'absolute', inset: 0, overflow: 'hidden' }}>{boxes}</div>
      {callouts}
    </div>
  );
};
