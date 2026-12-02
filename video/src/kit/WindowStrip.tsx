// The metronome: consecutive 10 ms budget windows scrolling left, one window per second on screen.
// Above the windows the control loop's releases land as blue ticks (on time, or sliding late and red when a
// neighbour hogs the processor); inside each window the neighbour's amber fill runs 0 to the budget, then the
// window greys and a "demoted" tag drops in. Below, a running counter of deadlines met.
import React from 'react';
import { useCurrentFrame } from 'remotion';
import { FitCheck } from './fit';
import { clamp, color, font, motion, type } from './theme';

export type WindowStripProps = {
  width: number;
  /** Scene-local frame at which window time `w0` starts. */
  start: number;
  /** Window time at `start`, so the strip is already running at the first frame. */
  w0?: number;
  windows?: number;
  windowMs?: number;
  budgetMs?: number;
  /** Frame at which a neighbour begins to hog the processor (no cap yet). */
  hogFrom?: number;
  /** Frame (a window boundary) from which the cap holds the neighbour to its budget. */
  capFrom?: number;
  /** Text in the grey, demoted part of a window. */
  demoteLabel?: string;
  hogLabel?: string;
  showCounter?: boolean;
  counterLabel?: string;
  /** Show the one-line legend under the windows. */
  legend?: boolean;
  /** A still: every visible window is shown spent and every tick landed (for the thumbnail). */
  preview?: boolean;
  style?: React.CSSProperties;
};

const ROW_TOP = 104;
const ROW_H = 84;
export const stripHeight = (counter = true, legend = true) => ROW_TOP + ROW_H + 14 + (legend ? 48 : 0) + (counter ? 84 : 0);

export const WindowStrip: React.FC<WindowStripProps> = ({
  width,
  start,
  w0 = 1.0,
  windows = 6,
  windowMs = 10,
  budgetMs = 2,
  hogFrom,
  capFrom,
  demoteLabel = 'demoted → 5',
  hogLabel = '8 busy threads, no limit',
  showCounter = true,
  counterLabel = 'deadlines met',
  legend = true,
  preview = false,
  style,
}) => {
  const frame = useCurrentFrame();
  const F = motion.window;
  const winW = width / windows;
  const nowX = width * 0.8; // history to the left, the windows still to come on the right
  const wNow = w0 + (frame - start) / F;
  const wHog = hogFrom === undefined ? Infinity : w0 + (hogFrom - start) / F;
  const wCap = capFrom === undefined ? Infinity : w0 + (capFrom - start) / F;
  const frac = budgetMs / windowMs;
  const X = (w: number) => nowX + (w - wNow) * winW;

  // How late the tick of window k is, in windows: zero before the neighbour arrives and once the cap holds.
  const lateOf = (k: number) => (k < wHog || k >= wCap ? 0 : clamp((k - wHog + 1) * 0.28, 0, 0.92));

  let onTime = 0;
  let late = 0;
  for (let k = 1; k <= Math.floor(wNow + 1); k++) {
    if (k + lateOf(k) <= wNow) {
      if (lateOf(k) > 0.2) late++;
      else onTime++;
    }
  }

  const kMin = Math.floor(wNow - nowX / winW) - 1;
  const kMax = Math.ceil(wNow + (width - nowX) / winW) + 1;
  const cells: React.ReactNode[] = [];
  const ticks: React.ReactNode[] = [];
  for (let k = kMin; k <= kMax; k++) {
    const x = X(k);
    const age = preview ? 100 : (wNow - k) * F; // frames since this window began
    const capped = k >= wCap && age > 0;
    const spent = capped && age > motion.fill;
    const tagP = spent ? clamp((age - motion.fill) / motion.tag, 0, 1) : 0;
    const inner = winW - 4;
    cells.push(
      <div key={`c${k}`} style={{ position: 'absolute', left: x, top: ROW_TOP, width: winW, height: ROW_H, boxSizing: 'border-box', border: `2px solid ${color.line}`, background: color.panel, overflow: 'hidden' }}>
        {capped ? <div style={{ position: 'absolute', left: 0, top: 0, bottom: 0, width: clamp(age / motion.fill, 0, 1) * frac * inner, background: color.accent }} /> : null}
        {spent ? <div style={{ position: 'absolute', left: frac * inner, right: 0, top: 0, bottom: 0, background: 'repeating-linear-gradient(45deg, #343434 0 6px, #2a2a2a 6px 12px)' }} /> : null}
        {spent && x + frac * inner + 10 > 20 ? (
          <div style={{ position: 'absolute', left: frac * inner + 10, top: 0, height: ROW_H - 4, display: 'flex', alignItems: 'center', fontSize: type.small, fontWeight: 600, color: color.ink, whiteSpace: 'nowrap', opacity: tagP, transform: `translateY(${(1 - tagP) * -26}px)` }}>
            {demoteLabel}
          </div>
        ) : null}
      </div>,
    );
    const L = lateOf(k);
    const tx = X(k + L);
    if ((preview || wNow >= k + L) && tx > -80 && tx < width + 80) {
      const tAge = preview ? 100 : (wNow - (k + L)) * F;
      const isLate = L > 0.2;
      const tone = isLate ? color.fail : color.accent2;
      const flash = tAge < motion.flash ? 1 - tAge / motion.flash : 0;
      ticks.push(
        <React.Fragment key={`t${k}`}>
          {isLate ? <div style={{ position: 'absolute', left: x, top: ROW_TOP - 14, width: tx - x, height: 0, borderTop: `3px dashed ${color.fail}` }} /> : null}
          <div style={{ position: 'absolute', left: tx - 3 - flash * 3, top: 44, width: 6 + flash * 6, height: ROW_TOP - 44 + 14, background: tone, boxShadow: flash ? `0 0 ${26 * flash}px ${tone}` : 'none' }} />
          <div style={{ position: 'absolute', left: tx - 80, width: 160, top: 0, opacity: tx > 110 && tx < width - 110 && !(isLate && Math.abs(X(k + 1 + lateOf(k + 1)) - tx) < 170) ? 1 : 0, height: 40, textAlign: 'center', fontSize: type.small, fontWeight: 600, lineHeight: '40px', color: tone, whiteSpace: 'nowrap' }}>{isLate ? 'late' : '✓ on time'}</div>
        </React.Fragment>,
      );
    }
  }

  // The neighbour before the cap: one amber block growing across the windows.
  const hogEnd = Math.min(wNow, wCap);
  const hog = wNow > wHog ? <div style={{ position: 'absolute', left: X(wHog), top: ROW_TOP + 2, width: Math.max(0, X(hogEnd) - X(wHog)), height: ROW_H - 4, background: color.accent }} /> : null;
  const hogLeft = Math.max(X(wHog) + 16, 20);
  const hogText =
    wNow < wCap && wNow > wHog && X(hogEnd) - hogLeft > 400 ? (
      <div style={{ position: 'absolute', left: hogLeft, top: ROW_TOP + 2, height: ROW_H - 4, display: 'flex', alignItems: 'center', fontSize: type.small, fontWeight: 700, color: color.accentInk, whiteSpace: 'nowrap' }}>{hogLabel}</div>
    ) : null;

  const h = stripHeight(showCounter, legend);
  return (
    <div style={{ position: 'relative', width, height: h, fontFamily: font.sans, ...style }}>
      <FitCheck text={demoteLabel} width={(1 - frac) * (winW - 4) - 16} size={type.small} weight={600} />
      <div style={{ position: 'absolute', left: 0, top: 0, width, height: ROW_TOP + ROW_H + 8, overflow: 'hidden', maskImage: 'linear-gradient(90deg, transparent 0, #000 5%, #000 95%, transparent 100%)', WebkitMaskImage: 'linear-gradient(90deg, transparent 0, #000 5%, #000 95%, transparent 100%)' }}>
        {cells}
        {hog}
        {hogText}
        {ticks}
      </div>
      {legend ? (
        <div style={{ position: 'absolute', left: 0, top: ROW_TOP + ROW_H + 14, width, fontFamily: font.mono, fontSize: type.small, color: color.faint, whiteSpace: 'nowrap' }}>
          one window = {windowMs} ms, shown as 1 s · budget {budgetMs} ms
        </div>
      ) : null}
      {showCounter ? (
        <div style={{ position: 'absolute', left: 0, top: ROW_TOP + ROW_H + 14 + (legend ? 48 : 0), display: 'flex', alignItems: 'baseline', gap: 20, whiteSpace: 'nowrap' }}>
          <span style={{ fontFamily: font.title, fontWeight: 700, fontSize: 64, lineHeight: '70px', color: color.accent2, fontVariantNumeric: 'tabular-nums' }}>{onTime.toLocaleString('en-US')}</span>
          <span style={{ fontSize: type.body, fontWeight: 600, color: color.ink }}>{counterLabel}</span>
          {late > 0 ? (
            <>
              <span style={{ fontFamily: font.title, fontWeight: 700, fontSize: 64, lineHeight: '70px', color: color.fail, fontVariantNumeric: 'tabular-nums', marginLeft: 36 }}>{late.toLocaleString('en-US')}</span>
              <span style={{ fontSize: type.body, fontWeight: 600, color: color.fail }}>late</span>
            </>
          ) : null}
        </div>
      ) : null}
    </div>
  );
};
