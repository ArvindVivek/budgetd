// A horizontal time axis with vertical markers and event pills; a linear cursor can sweep across it.
// Used here for "how late can a timer fire after the budget is spent".
import React from 'react';
import { useCurrentFrame } from 'remotion';
import { color, font, tw, type } from './theme';

export type AxisMarker = { at: number; label: string; tone?: string; dashed?: boolean; start?: number };
export type AxisEvent = { at: number; label: string; tone?: string; start: number; row?: number; strike?: boolean; /** label to the left of the point (for points near the right edge) */ side?: 'left' | 'right' };

export const TimeAxis: React.FC<{
  from: number;
  to: number;
  unit: string;
  width: number;
  /** Height of the plot area (between the labels above and the tick labels below). */
  height: number;
  ticks: number[];
  markers?: AxisMarker[];
  events?: AxisEvent[];
  /** A line that sweeps from `from` to the event value between these frames. */
  cursor?: { fromFrame: number; toFrame: number; to: number; tone?: string };
  start: number;
  /** Where a pill's label sits relative to its point: to the right by default. */
  labelW?: number;
}> = ({ from, to, unit, width, height, ticks, markers = [], events = [], cursor, start, labelW = 700 }) => {
  const frame = useCurrentFrame();
  const px = (v: number) => ((v - from) / (to - from)) * width;
  const a = tw(frame, start, 14);
  const rowH = 62;
  const top = 56;
  return (
    <div style={{ position: 'relative', width, height: top + height + 56, fontFamily: font.sans }}>
      <div style={{ position: 'absolute', left: 0, top: top + height, width: width * a, height: 4, background: color.line }} />
      {ticks.map((t, ti) => (
        <React.Fragment key={t}>
          <div style={{ position: 'absolute', left: px(t) - 1, top: top + height - 12, width: 2, height: 24, background: color.muted, opacity: a }} />
          <div style={{ position: 'absolute', left: ti === 0 ? px(t) : ti === ticks.length - 1 ? px(t) - 140 : px(t) - 70, width: 140, top: top + height + 16, textAlign: ti === 0 ? 'left' : ti === ticks.length - 1 ? 'right' : 'center', fontFamily: font.mono, fontSize: type.small, color: color.muted, opacity: a }}>
            {t} {unit}
          </div>
        </React.Fragment>
      ))}
      {markers.map((m, i) => {
        const o = tw(frame, m.start ?? start + 6, 14);
        const tone = m.tone ?? color.ink;
        return (
          <React.Fragment key={`m${i}`}>
            <div style={{ position: 'absolute', left: px(m.at) - 2, top: top - 8, height: height + 18, width: 0, borderLeft: `4px ${m.dashed ? 'dashed' : 'solid'} ${tone}`, opacity: o }} />
            <div style={{ position: 'absolute', left: px(m.at) < 200 ? px(m.at) + 14 : px(m.at) - 300, width: 600, top: 0, textAlign: px(m.at) < 200 ? 'left' : 'center', fontSize: type.small, fontWeight: 700, color: tone, whiteSpace: 'nowrap', opacity: o }}>{m.label}</div>
          </React.Fragment>
        );
      })}
      {cursor ? (
        <div style={{ position: 'absolute', left: px(from), top: top + 14 + 0, width: Math.max(0, px(cursor.to) - px(from)) * tw(frame, cursor.fromFrame, cursor.toFrame - cursor.fromFrame, (n) => n), height: 6, background: cursor.tone ?? color.fail, borderRadius: 3 }} />
      ) : null}
      {events.map((e, i) => {
        const o = tw(frame, e.start, 14);
        const tone = e.tone ?? color.accent;
        const y = top + 30 + (e.row ?? 0) * rowH;
        return (
          <div key={`e${i}`} style={{ position: 'absolute', left: e.side === 'left' ? px(e.at) + 14 - labelW - 44 : px(e.at) - 14, top: y, width: labelW + 44, opacity: o, display: 'flex', flexDirection: e.side === 'left' ? 'row-reverse' : 'row', alignItems: 'center', gap: 16, whiteSpace: 'nowrap' }}>
            <span style={{ width: 28, height: 28, borderRadius: 14, background: tone, flexShrink: 0 }} />
            <span style={{ width: labelW, textAlign: e.side === 'left' ? 'right' : 'left', fontSize: type.body, fontWeight: 700, color: tone, textDecoration: e.strike ? 'line-through' : 'none' }}>{e.label}</span>
          </div>
        );
      })}
    </div>
  );
};
