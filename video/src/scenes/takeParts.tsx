// Overlays for the scenes on the take (doc 15, section 2.3). Times are take times or mark ids ("r1-done",
// "kill9+1.2"), so they stay on their moment whatever the fit does. Positions are take pixels (they follow the
// camera) or fixed film pixels over parts of the stage that stay empty in the take.
//   - the chip: lower left, over the empty lower rows of the operator pane (B);
//   - the scoreboard: lower right, over the empty lower rows of the priority pane (C);
//   - the speed badge and the timer: BADGE_POS and TIMER_POS, stacked over the empty right end of the loop pane (A).
import React from 'react';
import { AbsoluteFill, interpolate } from 'remotion';
import { DEMO, useTake } from '../kit/demo';
import { resolveTime } from '../kit/edl';
import type { TakeEvent } from '../kit/edl';
import { color, font, type, W as W_FILM } from '../kit/theme';

export const BADGE_POS = { left: 1440, top: 140 };
export const TIMER_POS = { left: 1440, top: 212 };
const CHIP = { left: 160, top: 846 };
export const INK = 'rgba(20,20,20,0.94)';
const clamp = (v: number, a: number, b: number) => Math.max(a, Math.min(b, v));
// Shorter ramps for a window shorter than two of them, so the input range stays strictly increasing.
const ramp = (t: number, a: number, b: number, r0 = 0.25) => {
  if (!(b > a)) return 0;
  const r = Math.min(r0, (b - a) / 3);
  return interpolate(t, [a, a + r, b - r, b], [0, 1, 1, 0], { extrapolateLeft: 'clamp', extrapolateRight: 'clamp' });
};

/** Scene seconds of a take time or mark in this scene, or null when it is not in the scene. */
export function useAt(at: number | string): number | null {
  const { events, sceneOf } = useTake();
  if (at === 0) return 0; // 0 is the start of the scene, not take time 0 (which lies before every scene's footage)
  return sceneOf(resolveTime(at, events));
}

type Mark = Extract<TakeEvent, { kind: 'mark' }>;
/** The marks of the recorded take (empty before a take exists). */
export const marks = (): Mark[] => (DEMO.events?.events ?? []).filter((e): e is Mark => e.kind === 'mark');
export const mark = (id: string): Mark | undefined => marks().find((m) => m.id === id);
/** The number in a mark's value ("2909 missed the deadline" gives 2909), or null without a take. */
export const markNumber = (id: string): number | null => {
  const v = mark(id)?.value;
  const m = v ? /\d+/.exec(v) : null;
  return m ? Number(m[0]) : null;
};

/** A disclosure chip, lower left. `at` may be 0 (the start of the scene); it stays `dur` seconds. */
export const TakeChip: React.FC<{ at: number | string; dur: number; text: string; tone?: string }> = ({ at, dur, text, tone = color.muted }) => {
  const { sceneTime } = useTake();
  const s = useAt(at);
  if (s === null) return null;
  const o = s < 0.05 ? (sceneTime < dur ? Math.min(1, (dur - sceneTime) / 0.3) : 0) : ramp(sceneTime, s, s + dur, 0.3);
  if (o <= 0) return null;
  return (
    <div style={{ position: 'absolute', ...CHIP, height: 56, padding: '0 24px', borderRadius: 28, display: 'flex', alignItems: 'center', boxSizing: 'border-box', border: `2px solid ${tone}`, background: INK, color: tone === color.muted ? color.ink : tone, fontFamily: font.mono, fontSize: type.small, fontWeight: 600, whiteSpace: 'nowrap', opacity: o, boxShadow: '0 8px 24px rgba(0,0,0,0.45)' }}>
      {text}
    </div>
  );
};

// ---------- panes and the annotation style: a row sweep with a flush-right tag ----------
type Box = [number, number, number, number];
/** The three tmux panes in take pixels (rows are 48 px from y 24, characters 22 px; column 0 is 24 px in). Pane A
 * starts below the status row (y 24 to 72), so a zoom on pane A dims that row too. */
export const PANES: Record<'A' | 'B' | 'C', Box> = { A: [0, 72, 2880, 528], B: [0, 600, 1606, 1020], C: [1606, 600, 1274, 1020] };
const inBox = (b: Box, x: number, y: number) => x >= b[0] && x < b[0] + b[2] && y >= b[1] && y < b[1] + b[3];
export const paneOf = (x: number, y: number): Box => (Object.values(PANES).find((b) => inBox(b, x, y)) ?? PANES.A);

/**
 * While the camera is zoomed, everything outside the pane it is zoomed on is dimmed, so no cut words from a
 * neighbouring pane compete with the line. It follows the camera: the pane is the one the camera is heading
 * for, the strength follows the current zoom. Put it first among a scene's overlays.
 */
export const PaneDim: React.FC = () => {
  const { cam, camTo, toScreen, area } = useTake();
  const k = clamp((cam.s - 1) / 0.35, 0, 1);
  if (camTo.s < 1.01 || k <= 0) return null;
  const p = paneOf(camTo.cx, camTo.cy);
  const [x0, y0] = toScreen(p[0], p[1]);
  const [x1, y1] = toScreen(p[0] + p[2], p[1] + p[3]);
  const L = area.x, T = area.y, R = area.x + area.w, B = area.y + area.h;
  const cx0 = clamp(x0, L, R), cx1 = clamp(x1, L, R), cy0 = clamp(y0, T, B), cy1 = clamp(y1, T, B);
  const shade: React.CSSProperties = { position: 'absolute', background: `rgba(12,12,12,${(0.74 * k).toFixed(3)})` };
  return (
    <AbsoluteFill>
      <div style={{ ...shade, left: L, top: T, width: R - L, height: cy0 - T }} />
      <div style={{ ...shade, left: L, top: cy1, width: R - L, height: B - cy1 }} />
      <div style={{ ...shade, left: L, top: cy0, width: cx0 - L, height: cy1 - cy0 }} />
      <div style={{ ...shade, left: cx1, top: cy0, width: R - cx1, height: cy1 - cy0 }} />
    </AbsoluteFill>
  );
};

/**
 * Budgetd's one annotation: a band sweeps along the row from the pane's column 0 (0.45 s, left to right), the
 * marked span is underlined, and, if there is `text`, a tag cuts in flush right in the pane (or at the edge of the
 * view) when the sweep arrives. The band is inset 3 px inside the row, so it never touches the rows around it.
 * It holds `hold` seconds (at least 1.8) and fades.
 */
export const Sweep: React.FC<{ at: number | string; box: Box; tone: string; hold?: number; text?: string }> = ({ at, box, tone, hold = 2.2, text }) => {
  const { sceneTime, toScreen, px, area } = useTake();
  const s = useAt(at);
  if (s === null) return null;
  const o = ramp(sceneTime, s, s + Math.max(1.8, hold), 0.2);
  if (o <= 0) return null;
  const pane = paneOf(box[0] + 1, box[1] + 1);
  const [x0, y] = toScreen(pane[0] + 18, box[1] + 3);
  const [bx] = toScreen(box[0], box[1]);
  const xr = Math.min(toScreen(pane[0] + pane[2], 0)[0], area.x + area.w) - 10;
  const h = (box[3] - 6) * px;
  const p = clamp((sceneTime - s) / 0.45, 0, 1);
  const left = Math.max(x0, area.x + 4);
  const sweepR = left + (xr - left) * p;
  return (
    <AbsoluteFill style={{ opacity: o }}>
      <div style={{ position: 'absolute', left, top: y, width: Math.max(0, sweepR - left), height: h, background: `${tone}2e` }} />
      <div style={{ position: 'absolute', left: bx, top: y + h - 4, width: Math.max(0, Math.min(box[2] * px, sweepR - bx)), height: 4, background: tone }} />
      {text && p >= 1 ? (
        <div style={{ position: 'absolute', right: W_FILM - xr, top: y + h / 2 - 22, height: 44, padding: '0 16px', display: 'flex', alignItems: 'center', background: tone, color: '#141414', fontFamily: font.sans, fontSize: type.small, fontWeight: 700, whiteSpace: 'nowrap', letterSpacing: 0.2 }}>
          {text}
        </div>
      ) : null}
    </AbsoluteFill>
  );
};

/** Shows its children from `from` to `to` (take times or marks), fading in and out over 0.3 s. */
export const Between: React.FC<{ from: number | string; to: number | string; children: React.ReactNode }> = ({ from, to, children }) => {
  const { sceneTime } = useTake();
  const a = useAt(from);
  const b = useAt(to);
  if (a === null || b === null) return null;
  const o = Math.min(clamp((sceneTime - a) / 0.3, 0, 1), clamp((b - sceneTime) / 0.3, 0, 1));
  if (o <= 0) return null;
  return <AbsoluteFill style={{ opacity: o }}>{children}</AbsoluteFill>;
};

// ---------- the scoreboard: three attacks, before and with budgetd ----------
export type Cell = { text: string; tone: string; note?: string };
export type ScoreRow = { attack: string; before?: Cell; after?: Cell };

/** The three rows. Missed counts are the take's own (values read at the marks); `null` before a take exists. */
export function scoreRows(): { attack: string; before: Cell; after: Cell }[] {
  const n = (id: string) => {
    const v = markNumber(id);
    return v === null ? '–' : v.toLocaleString('en-US');
  };
  return [
    { attack: 'neighbour', before: { text: `${n('r1-done')} missed`, tone: color.fail }, after: { text: `${n('r1b-done')} missed`, tone: color.pass } },
    { attack: 'guard killed', before: { text: 'stuck at 5', tone: color.fail }, after: { text: 'restored', tone: color.pass, note: 'group must be recreated' } },
    { attack: 'server flood', before: { text: `${n('r2-done')} missed`, tone: color.fail }, after: { text: `${n('r2b-done')} missed`, tone: color.pass } },
  ];
}

/** Column widths at k = 1: the attack's name, then the two value columns ("572 missed", "stuck at 5"). */
export const BOARD = { nameW: 196, cellW: 200, pad: 14 };
const NOTE_H = 32;
export const boardWidth = (k = 1) => (BOARD.nameW + 2 * BOARD.cellW + 2 * BOARD.pad) * k;

/**
 * The board itself. `k` scales it (1 = the compact take overlay, 624 px wide). Each cell has its own
 * appearance progress (0..1) in `show`: [row][0 = attack, 1 = before, 2 = after].
 */
export const Scoreboard: React.FC<{ rows: ScoreRow[]; show: number[][]; k?: number; style?: React.CSSProperties }> = ({ rows, show, k = 1, style }) => {
  const rowH = 52 * k;
  const nameW = BOARD.nameW * k;
  const cellW = BOARD.cellW * k;
  const size = Math.max(type.small, 28 * k);
  const pad = BOARD.pad * k;
  const noteSize = Math.max(type.small, 24 * k);
  const anyNote = rows.some((r, i) => r.after?.note && (show[i]?.[2] ?? 0) > 0);
  return (
    <div style={{ position: 'absolute', width: nameW + 2 * cellW + 2 * pad, padding: `${pad}px ${pad}px ${anyNote ? 4 * k : pad}px`, boxSizing: 'content-box', borderRadius: 14 * k, background: INK, boxShadow: '0 12px 32px rgba(0,0,0,0.45), inset 0 0 0 2px rgba(255,255,255,0.12)', fontFamily: font.sans, ...style }}>
      {rows.map((r, i) => {
        const [a = 0, b = 0, c = 0] = show[i] ?? [];
        if (a <= 0) return null;
        return (
          <div key={r.attack} style={{ position: 'relative', height: rowH + (r.after?.note && c > 0 ? (NOTE_H + 2) * k : 0), opacity: a, borderTop: i ? `2px solid rgba(255,255,255,0.1)` : undefined }}>
            <div style={{ position: 'absolute', left: 0, top: 0, width: nameW, height: rowH, display: 'flex', alignItems: 'center', fontSize: size, fontWeight: 600, color: color.muted, whiteSpace: 'nowrap' }}>{r.attack}</div>
            {r.before && b > 0 ? <Value cell={r.before} p={b} left={nameW} w={cellW} h={rowH} size={size} /> : null}
            {r.after && c > 0 ? <Value cell={r.after} p={c} left={nameW + cellW} w={cellW} h={rowH} size={size} /> : null}
            {r.after?.note && c > 0 ? (
              <div style={{ position: 'absolute', left: nameW, top: rowH - 4 * k, height: NOTE_H * k, lineHeight: `${NOTE_H * k}px`, fontSize: noteSize, fontWeight: 600, color: color.accent, whiteSpace: 'nowrap', opacity: c }}>{r.after.note}</div>
            ) : null}
          </div>
        );
      })}
    </div>
  );
};

const Value: React.FC<{ cell: Cell; p: number; left: number; w: number; h: number; size: number }> = ({ cell, p, left, w, h, size }) => (
  <div style={{ position: 'absolute', left, top: 0, width: w, height: h, display: 'flex', alignItems: 'center', fontFamily: font.mono, fontSize: size, fontWeight: 700, color: cell.tone, whiteSpace: 'nowrap', fontVariantNumeric: 'tabular-nums', opacity: p, transform: `translateY(${(1 - p) * 10}px)` }}>
    {cell.text}
  </div>
);

/**
 * The compact board on the take, lower right. `cells`: for each [row, column] the take time or mark at which the
 * cell appears (a row's name appears with its first cell). It fades in at `from` and out at `to`.
 */
export const TakeScoreboard: React.FC<{ cells: [number, number, number | string][]; from: number | string; to?: number | string }> = ({ cells, from, to }) => {
  const { takeTime, events, sceneTime } = useTake();
  const s0 = useAt(from);
  const sTo = useAt(to ?? 1e9);
  if (s0 === null) return null;
  const s1 = to === undefined ? Infinity : sTo ?? Infinity;
  const o = Math.min(clamp((sceneTime - s0) / 0.3, 0, 1), clamp((s1 - sceneTime) / 0.3, 0, 1));
  if (o <= 0) return null;
  const rows = scoreRows();
  const show = rows.map(() => [0, 0, 0]);
  for (const [r, c, at] of cells) {
    const p = clamp((takeTime - resolveTime(at, events)) / 0.3, 0, 1);
    show[r][c] = Math.max(show[r][c], p);
    show[r][0] = Math.max(show[r][0], p);
  }
  return <Scoreboard rows={rows} show={show} style={{ right: 150, bottom: 1080 - 914, opacity: o }} />;
};

// ---------- the signature: the stretched window, driven by the take's own priority flips ----------
/**
 * One-second windows in step with pane C. Every flip mark (flip1, flip2, ...) carries the priority pane C
 * showed; a window opens at each change to 30 (amber grows while the program runs at its own priority) and
 * greys from the change to 5 until the next 30. The strip scrolls so the newest window sits at the right.
 * The marks are sparse readings (one per change), so between two of them the strip holds the last priority, as
 * pane C does; the program starts at 30 (slow-run). The readings stop at `to` (the kill), where the strip fades
 * out instead of growing its last window on.
 */
export const FlipStrip: React.FC<{ from: number | string; to?: number | string; left: number; top: number; width: number }> = ({ from, to, left, top, width }) => {
  const { takeTime, events, sceneTime } = useTake();
  const s0 = useAt(from);
  const sTo = useAt(to ?? 1e9);
  if (s0 === null) return null;
  const s1 = to === undefined ? Infinity : sTo ?? Infinity;
  const o = Math.min(clamp((sceneTime - s0) / 0.3, 0, 1), clamp((s1 - sceneTime) / 0.3, 0, 1));
  if (o <= 0) return null;
  const run = mark('slow-run');
  const flips = [
    ...(run ? [{ t: run.t, p: '30f' }] : []),
    ...marks()
      .filter((m) => /^(slow-flip|flip\d+)$/.test(m.id))
      .map((m) => ({ t: m.t, p: /\d+f/.exec(m.value ?? '')?.[0] ?? '' })),
  ];
  // windows: [start (change to 30), spent (change to 5), end (next change to 30)]
  const wins: { a: number; b: number; c: number }[] = [];
  for (let i = 0; i < flips.length; i++) {
    if (flips[i].p !== '30f') continue;
    const spent = flips.slice(i + 1).find((f) => f.p === '5f');
    const next = flips.slice(i + 1).find((f) => f.p === '30f');
    wins.push({ a: flips[i].t, b: spent?.t ?? Infinity, c: next?.t ?? Infinity });
  }
  const pxPerS = width / 4.4; // about four windows on screen
  const now = takeTime;
  const x = (t: number) => width - 20 - (now - t) * pxPerS;
  const H0 = 84;
  const nShown = wins.filter((w) => w.a <= now).length;
  return (
    <div style={{ position: 'absolute', left, top, width, height: H0 + 58, opacity: o, fontFamily: font.sans }}>
      <div style={{ position: 'absolute', inset: 0, overflow: 'hidden', borderRadius: 12, background: INK, boxShadow: '0 12px 32px rgba(0,0,0,0.45), inset 0 0 0 2px rgba(255,255,255,0.12)' }}>
        {wins
          .filter((w) => w.a <= now && x(Math.min(w.c, now)) > -10)
          .map((w, i) => {
            const end = Math.min(w.c, now);
            const spentAt = Math.min(w.b, end);
            return (
              <React.Fragment key={i}>
                <div style={{ position: 'absolute', left: x(w.a), top: 14, width: Math.max(0, x(spentAt) - x(w.a)), height: H0 - 28, background: color.accent }} />
                {w.b < end ? <div style={{ position: 'absolute', left: x(w.b), top: 14, width: Math.max(0, x(end) - x(w.b)), height: H0 - 28, background: 'repeating-linear-gradient(45deg, #3a3a3a 0 6px, #2a2a2a 6px 12px)' }} /> : null}
                <div style={{ position: 'absolute', left: x(w.a) - 1, top: 6, width: 3, height: H0 - 12, background: color.ink, opacity: 0.8 }} />
              </React.Fragment>
            );
          })}
        <div style={{ position: 'absolute', left: 18, top: H0, fontSize: type.small, fontWeight: 600, color: color.muted, whiteSpace: 'nowrap', display: 'flex', gap: 18 }}>
          <span style={{ color: color.accent }}>■ priority 30</span>
          <span>▨ priority 5</span>
          <span style={{ color: color.ink, fontVariantNumeric: 'tabular-nums' }}>{`windows: ${nShown}`}</span>
        </div>
      </div>
    </div>
  );
};
