// Replays an asciinema recording (converted by scripts/prep.mjs) as crisp text.
// The scene decides the pacing (timeMap), where the camera looks, and what gets a highlight box.
import React, { useMemo } from 'react';
import { interpolate, useCurrentFrame } from 'remotion';
import { clamp, color, easeInOut, fade, font, holdTo, lerp, space, tw } from './theme';

export type Run = { t: string; fg?: number | string; b?: number; d?: number; inv?: number };
export type ClipEvent = { t: number; len: number; set: Record<string, Run[]> };
export type ClipData = { id: string; source: string; title: string; cols: number; events: ClipEvent[] };

export type TermCam = {
  /** Frame at which the camera starts moving to this state (it takes `ease` frames). */
  at: number;
  /** Top line: a line number, text found in a line, or 'follow' to keep the newest output in view. */
  top: number | string;
  /** Lines of context kept above a text match. */
  lead?: number;
  fontSize: number;
  /** First visible column, for panning right on long lines. */
  col?: number;
  ease?: number;
};

export type TermHighlight = {
  from: number;
  to: number;
  /** Text to box. The first line containing it is used (or the nth, counting from 0). */
  match: string;
  nth?: number;
  /** Box the whole line instead of only the match. */
  whole?: boolean;
  label?: string;
  labelPos?: 'right' | 'above' | 'below';
  tone?: 'accent' | 'pass' | 'fail' | 'wait';
  /** Dim every other line while this is up (default true). */
  dim?: boolean;
};

const ANSI = ['#3d3d3d', '#f0624d', '#ffb000', '#e8d254', '#6fa8dc', '#d9789b', '#8fb8c2', '#f3f1ec', '#8f8b84', '#f58a79', '#ffc54d', '#eddb78', '#9cc3e6', '#dd88a7', '#a8cdd5', '#ffffff'];
function fgColor(fg: Run['fg']): string {
  if (fg === undefined) return color.ink;
  if (typeof fg === 'string') return fg;
  if (fg < 16) return ANSI[fg];
  if (fg >= 232) {
    const v = 8 + (fg - 232) * 10;
    return `rgb(${v},${v},${v})`;
  }
  const n = fg - 16;
  const c = (k: number) => (k === 0 ? 0 : 55 + k * 40);
  return `rgb(${c(Math.floor(n / 36))},${c(Math.floor(n / 6) % 6)},${c(n % 6)})`;
}

const textOf = (runs: Run[]) => runs.map((r) => r.t).join('');

/** A comment line starts with '#'; its word-wrapped continuation lines (two-space indent) are comments too. */
function isCommentLine(lines: Run[][], i: number): boolean {
  for (let k = i; k >= 0; k--) {
    const t = textOf(lines[k] ?? []);
    if (t.startsWith('#')) return true;
    if (!t.startsWith('  ')) return false;
  }
  return false;
}

export function clipSnapshots(clip: ClipData): Run[][][] {
  const out: Run[][][] = [];
  let lines: Run[][] = [];
  for (const e of clip.events) {
    lines = lines.slice(0, e.len);
    while (lines.length < e.len) lines.push([]);
    for (const k of Object.keys(e.set)) if (Number(k) < e.len) lines[Number(k)] = e.set[k];
    out.push(lines);
  }
  return out;
}

/** The recording's time for the event that first prints `text`; handy for building a timeMap. */
export function clipTimeOf(clip: ClipData, text: string): number {
  for (const e of clip.events) for (const k of Object.keys(e.set)) if (textOf(e.set[k]).includes(text)) return e.t;
  throw new Error(`clip ${clip.id}: no line contains "${text}"`);
}

const toneColor = { accent: color.accent, pass: color.pass, fail: color.fail, wait: color.wait };

export const Terminal: React.FC<{
  clip: ClipData;
  width: number;
  height: number;
  /** [frame, recording seconds] pairs, increasing. Idle gaps are skipped simply by not giving them frames. */
  timeMap: [number, number][];
  camera: TermCam[];
  highlights?: TermHighlight[];
  title?: string;
  badge?: string;
  /** ANSI color index the recording uses for its narration comments (drawn muted and italic). */
  commentFg?: number;
  /** Type commands (lines that start with "$ ") instead of popping them in. */
  typing?: boolean;
  style?: React.CSSProperties;
}> = ({ clip, width, height, timeMap: timeMapRaw, camera, highlights = [], title, badge, typing = true, commentFg = 6, style }) => {
  const frame = useCurrentFrame();
  // Cues follow the real voice, so two keys can land out of order when it is quicker than the scene was drawn for:
  // keep the frames strictly increasing (interpolate requires it) rather than stopping the render.
  const timeMap = useMemo(() => timeMapRaw.reduce<[number, number][]>((acc, [f, t]) => (acc.push([acc.length ? Math.max(f, acc[acc.length - 1][0] + 1) : f, t]), acc), []), [timeMapRaw]);
  const snaps = useMemo(() => clipSnapshots(clip), [clip]);
  const finalLines = snaps[snaps.length - 1] ?? [];
  const finalText = useMemo(() => finalLines.map(textOf), [finalLines]);

  const mapF = timeMap.map((p) => p[0]);
  const mapT = timeMap.map((p) => p[1]);
  const castAt = (f: number) => (timeMap.length === 1 ? mapT[0] : interpolate(f, mapF, mapT, { extrapolateLeft: 'clamp', extrapolateRight: 'clamp' }));
  const eventAt = (f: number) => {
    const t = castAt(f) + 1e-6;
    let idx = -1;
    for (let i = 0; i < clip.events.length; i++) if (clip.events[i].t <= t) idx = i;
    return idx;
  };
  const frameOfEvent = (i: number) => {
    const t = clip.events[i].t;
    for (let k = 0; k < timeMap.length - 1; k++) {
      const [f0, t0] = timeMap[k];
      const [f1, t1] = timeMap[k + 1];
      if (t >= t0 && t <= t1 && t1 > t0) return Math.ceil(f0 + ((t - t0) / (t1 - t0)) * (f1 - f0));
    }
    return t <= mapT[0] ? mapF[0] : mapF[mapF.length - 1];
  };

  const barH = title || badge ? 60 : 0;
  const padX = 30;
  const padY = 20;
  const innerW = width - 2 * padX;
  const innerH = height - barH - 2 * padY;

  const idx = eventAt(frame);
  const lines = idx >= 0 ? snaps[idx] : [];
  const lineCountAt = (f: number) => {
    const i = eventAt(f);
    return i >= 0 ? clip.events[i].len : 0;
  };
  const findLine = (text: string, nth = 0) => {
    let seen = 0;
    for (let i = 0; i < finalText.length; i++) if (finalText[i].includes(text) && seen++ === nth) return i;
    throw new Error(`clip ${clip.id}: no line contains "${text}"`);
  };

  // Camera: blend from the previous keyframe's state to the current one.
  const cams = [...camera].sort((a, b) => a.at - b.at);
  const camState = (c: TermCam) => {
    const lineH = c.fontSize * 1.5;
    const rows = innerH / lineH;
    let top: number;
    if (c.top === 'follow') {
      // Average the target over a few frames so new output glides in instead of jumping.
      let s = 0;
      for (let k = 0; k < 8; k++) s += Math.max(0, lineCountAt(frame - k) - Math.floor(rows));
      top = s / 8;
    } else if (typeof c.top === 'string') top = Math.max(0, findLine(c.top) - (c.lead ?? 1));
    else top = c.top;
    return { top, fontSize: c.fontSize, col: c.col ?? 0 };
  };
  let cam = camState(cams[0]);
  for (let i = 1; i < cams.length; i++) {
    if (frame < cams[i].at) break;
    const next = camState(cams[i]);
    const p = tw(frame, cams[i].at, cams[i].ease ?? 20, easeInOut);
    cam = { top: lerp(cam.top, next.top, p), fontSize: lerp(cam.fontSize, next.fontSize, p), col: lerp(cam.col, next.col, p) };
  }
  const fs = cam.fontSize;
  const lineH = fs * 1.5;
  const charW = fs * 0.6;

  // Typing: the newest event's command lines are revealed character by character.
  let typed: { first: number; last: number; chars: number } | null = null;
  if (typing && idx >= 0) {
    const e = clip.events[idx];
    const keys = Object.keys(e.set).map(Number).sort((a, b) => a - b);
    if (keys.length && keys.length <= 3 && textOf(e.set[String(keys[0])]).startsWith('$ ')) {
      const f0 = frameOfEvent(idx);
      const f1 = idx + 1 < clip.events.length ? frameOfEvent(idx + 1) : f0 + 40;
      const total = keys.reduce((n, k) => n + textOf(e.set[String(k)]).length, 0);
      const dur = clamp(f1 - f0 - 5, 5, 22);
      typed = { first: keys[0], last: keys[keys.length - 1], chars: 2 + Math.ceil((total - 2) * clamp((frame - f0) / dur, 0, 1)) };
    }
  }

  const active = highlights
    .map((h) => ({ h, a: fade(frame, h.from, holdTo(h.from, h.to), 8), line: findLine(h.match, h.nth) }))
    .filter((x) => x.a > 0 && x.line < lines.length);
  const dimAmt = Math.max(0, ...active.filter((x) => x.h.dim !== false).map((x) => x.a));
  const lit = new Set(active.map((x) => x.line));

  const firstRow = Math.max(0, Math.floor(cam.top) - 1);
  const lastRow = Math.min(lines.length - 1, Math.ceil(cam.top + innerH / lineH) + 1);
  const rows: React.ReactNode[] = [];
  let budget = typed ? typed.chars : Infinity;
  for (let i = firstRow; i <= lastRow; i++) {
    let runs = lines[i];
    let cursor = false;
    if (typed && i >= typed.first && i <= typed.last) {
      const full = textOf(runs).length;
      if (budget < full) {
        let left = Math.max(0, budget);
        runs = runs.map((r) => {
          const t = r.t.slice(0, left);
          left -= t.length;
          return { ...r, t };
        });
        cursor = budget > 0 || i === typed.first;
      }
      budget -= full;
      if (budget < 0 && !cursor && i > typed.first) runs = [];
    }
    rows.push(
      <div
        key={i}
        style={{
          position: 'absolute',
          left: -cam.col * charW,
          top: (i - cam.top) * lineH,
          height: lineH,
          lineHeight: `${lineH}px`,
          whiteSpace: 'pre',
          opacity: lit.has(i) ? 1 : lerp(1, 0.38, dimAmt),
        }}
      >
        {runs.map((r, k) => {
          const isComment = r.fg === commentFg || (r.fg === undefined && isCommentLine(lines, i));
          const isCmd = r.fg === undefined && textOf(runs).startsWith('$ ');
          return (
          <span key={k} style={{ color: isComment ? color.muted : isCmd ? color.ink : fgColor(r.fg), fontWeight: isCmd || (r.b && !isComment) ? 700 : 400, fontStyle: isComment ? 'italic' : 'normal', opacity: r.d ? 0.6 : 1 }}>
            {r.t}
          </span>
          );
        })}
        {cursor ? <span style={{ background: color.accent, color: color.accent }}>{' '}</span> : null}
      </div>,
    );
  }

  const boxes = active.map(({ h, a, line }, k) => {
    const text = finalText[line];
    const c0 = h.whole ? 0 : text.indexOf(h.match);
    const len = h.whole ? text.length : h.match.length;
    const tone = toneColor[h.tone ?? 'accent'];
    const x = (c0 - cam.col) * charW - 8;
    const y = (line - cam.top) * lineH + 1;
    const w = len * charW + 16;
    const pos = h.labelPos ?? 'right';
    const labelStyle: React.CSSProperties =
      pos === 'right'
        ? { left: x + w + 14, top: y + (lineH - 44) / 2 }
        : pos === 'above'
          ? { left: x, top: y - 52 }
          : { left: x, top: y + lineH + 8 };
    return (
      <React.Fragment key={k}>
        <div
          style={{
            position: 'absolute',
            left: x,
            top: y,
            width: w,
            height: lineH - 2,
            borderRadius: 8,
            border: `3px solid ${tone}`,
            background: `${tone}22`,
            opacity: a,
            transform: `scale(${lerp(1.06, 1, a)})`,
          }}
        />
        {h.label ? (
          <div
            style={{
              position: 'absolute',
              ...labelStyle,
              height: 44,
              lineHeight: '44px',
              padding: '0 16px',
              borderRadius: 8,
              background: tone,
              color: color.accentInk,
              fontFamily: font.sans,
              fontSize: 28,
              fontWeight: 600,
              whiteSpace: 'nowrap',
              opacity: a,
            }}
          >
            {h.label}
          </div>
        ) : null}
      </React.Fragment>
    );
  });

  return (
    <div style={{ width, height, background: color.panel, border: `2px solid ${color.line}`, borderRadius: space.radius, overflow: 'hidden', boxSizing: 'border-box', ...style }}>
      {barH ? (
        <div style={{ height: barH, display: 'flex', alignItems: 'center', justifyContent: 'space-between', padding: `0 ${padX}px`, borderBottom: `2px solid ${color.line}`, background: color.panelHi, fontFamily: font.sans, fontSize: 28, boxSizing: 'border-box' }}>
          <span style={{ color: color.muted, fontWeight: 500 }}>{title}</span>
          {badge ? <span style={{ color: color.accent, fontWeight: 600 }}>{badge}</span> : null}
        </div>
      ) : null}
      <div style={{ position: 'relative', width: width - 4, height: height - barH - 4, overflow: 'hidden', fontFamily: font.mono, fontSize: fs, fontVariantLigatures: 'none', color: color.ink }}>
        <div style={{ position: 'absolute', left: padX, top: padY, width: innerW, height: innerH, clipPath: 'inset(-4px -16px 0px -16px)' }}>
          {rows}
          {boxes}
        </div>
      </div>
    </div>
  );
};
