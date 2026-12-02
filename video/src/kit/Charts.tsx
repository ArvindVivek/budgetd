// Numbers on screen: counters, stat cards, bars, a stacked share bar and a measured-vs-truth range chart.
// Every component animates from a `start` frame and takes its values from the entry's data file.
import React from 'react';
import { useCurrentFrame } from 'remotion';
import { color, font, lerp, space, tw, type } from './theme';

export const fmt = (v: number, decimals = 0) => v.toLocaleString('en-US', { minimumFractionDigits: decimals, maximumFractionDigits: decimals });

export const Counter: React.FC<{ value: number; decimals?: number; start: number; /** Frame by which the count has landed on the true value (the cue of its spoken word); overrides `start`. */ by?: number; dur?: number; prefix?: string; suffix?: string; style?: React.CSSProperties }> = ({ value, decimals = 0, start, by, dur = 28, prefix = '', suffix = '', style }) => {
  const frame = useCurrentFrame();
  const p = tw(frame, by === undefined ? start : by - dur, dur);
  return (
    <span style={{ fontVariantNumeric: 'tabular-nums', ...style }}>
      {prefix}
      {fmt(value * p, decimals)}
      {suffix}
    </span>
  );
};

export const SourceLine: React.FC<{ children: React.ReactNode; start?: number; style?: React.CSSProperties }> = ({ children, start = 0, style }) => {
  const frame = useCurrentFrame();
  return <div style={{ fontFamily: font.mono, fontSize: type.small, color: color.faint, opacity: tw(frame, start, 14), whiteSpace: 'nowrap', ...style }}>{children}</div>;
};

export const StatCard: React.FC<{
  value: number;
  decimals?: number;
  suffix?: string;
  label: string;
  detail?: string;
  start: number;
  width: number;
  height?: number;
  tone?: string;
}> = ({ value, decimals = 0, suffix = '', label, detail, start, width, height, tone = color.accent }) => {
  const frame = useCurrentFrame();
  const a = tw(frame, start, 16);
  return (
    <div style={{ width, height, boxSizing: 'border-box', padding: '26px 30px', background: color.panel, border: `2px solid ${color.line}`, borderRadius: space.radius, opacity: a, transform: `translateY(${(1 - a) * 18}px)`, fontFamily: font.sans }}>
      <div style={{ fontSize: 92, fontWeight: 700, color: tone, lineHeight: '96px', letterSpacing: -2 }}>
        <Counter value={value} decimals={decimals} suffix={suffix} start={start + 4} />
      </div>
      <div style={{ fontSize: type.body, fontWeight: 600, color: color.ink, marginTop: 12, lineHeight: '42px' }}>{label}</div>
      {detail ? <div style={{ fontSize: type.small, color: color.muted, marginTop: 6, lineHeight: '38px' }}>{detail}</div> : null}
    </div>
  );
};

export type BarRow = { label: string; sub?: string; value: number; decimals?: number; suffix?: string; tone?: string; tag?: string };

export const BarChart: React.FC<{ rows: BarRow[]; max: number; width: number; labelW: number; start: number; stagger?: number; rowH?: number; starts?: number[]; valueW?: number; countDur?: number }> = ({ rows, max, width, labelW, start, stagger = 14, rowH = 112, starts, valueW = 340, countDur = 30 }) => {
  const frame = useCurrentFrame();
  const barMax = width - labelW - valueW;
  return (
    <div style={{ width, fontFamily: font.sans }}>
      {rows.map((r, i) => {
        const s = starts ? starts[i] : start + i * stagger;
        const a = tw(frame, s, 14);
        const g = tw(frame, s + 4, 30);
        const tone = r.tone ?? color.accent;
        return (
          <div key={i} style={{ display: 'flex', alignItems: 'center', height: rowH, opacity: a }}>
            <div style={{ width: labelW, boxSizing: 'border-box', paddingRight: 28 }}>
              <div style={{ fontSize: type.body, fontWeight: 600, color: color.ink, lineHeight: '42px' }}>{r.label}</div>
              {r.sub ? <div style={{ fontFamily: font.mono, fontSize: type.small, color: color.muted, lineHeight: '36px' }}>{r.sub}</div> : null}
            </div>
            <div style={{ width: barMax, height: 60, background: color.panelHi, borderRadius: 8, overflow: 'hidden' }}>
              <div style={{ width: (r.value / max) * barMax * g, height: '100%', background: tone, borderRadius: 8 }} />
            </div>
            <div style={{ width: valueW, boxSizing: 'border-box', paddingLeft: 26, display: 'flex', alignItems: 'baseline', gap: 16 }}>
              <span style={{ fontSize: 54, fontWeight: 700, color: tone, fontVariantNumeric: 'tabular-nums' }}>
                <Counter value={r.value} decimals={r.decimals ?? 0} suffix={r.suffix ?? ''} start={s + 4} dur={countDur} />
              </span>
              {r.tag ? <span style={{ fontFamily: font.mono, fontSize: type.small, fontWeight: 700, color: tone }}>{r.tag}</span> : null}
            </div>
          </div>
        );
      })}
    </div>
  );
};

export type Segment = { label: string; value: number; tone: string; hatch?: boolean };

export type Marker = { at: number; label: string; dashed?: boolean; tone?: string };
export type Compare = { value: number; label: string; tone: string };

/**
 * One bar split into shares of a whole. `emphasis` picks the segment that gets the big number.
 * `markers` draw vertical lines at values on the bar's own scale (a dashed deadline, for example) with a
 * label above; `compare` draws a second, thinner bar directly beneath on the same scale. With `labels`
 * false the percentage row is left out and the scene places its own labels (children, positioned from the
 * bar's left edge, are drawn below the bars).
 */
export const StackedBar: React.FC<{
  segments: Segment[];
  width: number;
  start: number;
  emphasis?: { index: number; from: number; to: number }[];
  height?: number;
  labels?: boolean;
  markers?: Marker[];
  compare?: Compare;
  children?: React.ReactNode;
}> = ({ segments, width, start, emphasis = [], height = 56, labels = true, markers = [], compare, children }) => {
  const frame = useCurrentFrame();
  const total = segments.reduce((n, s) => n + s.value, 0);
  const grow = tw(frame, start, 34);
  const emph = (i: number) => Math.max(0, ...emphasis.filter((e) => e.index === i).map((e) => Math.min(tw(frame, e.from, 12), 1 - tw(frame, e.to - 12, 12))));
  const anyEmph = Math.max(0, ...segments.map((_, i) => emph(i)));
  let acc = 0;
  return (
    <div style={{ position: 'relative', width, fontFamily: font.sans, opacity: tw(frame, start, 12) }}>
      <div style={{ position: 'relative', height, borderRadius: 10, overflow: 'hidden', background: color.panelHi }}>
        {segments.map((s, i) => {
          const x = (acc / total) * width * grow;
          acc += s.value;
          const w = (s.value / total) * width * grow;
          const e = emph(i);
          return (
            <div
              key={i}
              style={{
                position: 'absolute',
                left: x,
                width: Math.max(0, w - 3),
                top: 0,
                bottom: 0,
                background: s.hatch ? `repeating-linear-gradient(45deg, ${s.tone} 0 6px, ${s.tone}cc 6px 9px)` : s.tone,
                opacity: lerp(1, 0.3, anyEmph) + e * 0.7,
              }}
            />
          );
        })}
      </div>
      {markers.map((m, i) => {
        const x = (m.at / total) * width;
        const tone = m.tone ?? color.ink;
        return (
          <React.Fragment key={`m${i}`}>
            <div style={{ position: 'absolute', left: x - 2, top: -16, height: height + 32 + (compare ? 64 : 0), width: 0, borderLeft: `4px ${m.dashed ? 'dashed' : 'solid'} ${tone}`, opacity: tw(frame, start + 30, 14) }} />
            <div style={{ position: 'absolute', left: x - 300, width: 600, top: -62, textAlign: 'center', fontSize: type.small, fontWeight: 700, color: tone, whiteSpace: 'nowrap', opacity: tw(frame, start + 30, 14) }}>{m.label}</div>
          </React.Fragment>
        );
      })}
      {compare ? (
        <div style={{ position: 'absolute', left: 0, top: height + 28, height: 40, width: (compare.value / total) * width * tw(frame, start + 40, 26), background: compare.tone, borderRadius: 8, opacity: tw(frame, start + 40, 12) }} />
      ) : null}
      {labels ? (
        <div style={{ position: 'relative', height: 86, marginTop: 6 }}>
          {(() => {
            let a2 = 0;
            return segments.map((s, i) => {
              const x = (a2 / total) * width;
              a2 += s.value;
              const w = (s.value / total) * width;
              if (w < 90) return null;
              const e = emph(i);
              return (
                <div key={i} style={{ position: 'absolute', left: x, width: w, opacity: tw(frame, start + 14 + i * 5, 12) * (lerp(1, 0.45, anyEmph) + e * 0.55) }}>
                  <div style={{ fontSize: lerp(38, 46, e), fontWeight: 700, color: color.ink, lineHeight: '50px', fontVariantNumeric: 'tabular-nums' }}>
                    <Counter value={s.value} decimals={1} suffix="%" start={start + 14 + i * 5} />
                  </div>
                  <div style={{ fontSize: type.small, fontWeight: 500, color: color.muted, lineHeight: '36px', whiteSpace: 'nowrap' }}>{s.label}</div>
                </div>
              );
            });
          })()}
        </div>
      ) : null}
      {children}
    </div>
  );
};

export type RangeRow = { label: string; value: number; lo: number; hi: number; detail?: string };

/** Measured values with their ranges against a known true value. */
export const RangeChart: React.FC<{ rows: RangeRow[]; min: number; max: number; truth: number; truthLabel: string; width: number; labelW: number; start: number; suffix?: string; ticks?: number[] }> = ({ rows, min, max, truth, truthLabel, width, labelW, start, suffix = '%', ticks = [] }) => {
  const frame = useCurrentFrame();
  const valueW = 230;
  const plotW = width - labelW - valueW;
  const px = (v: number) => ((v - min) / (max - min)) * plotW;
  const rowH = 104;
  const plotH = rows.length * rowH;
  const tA = tw(frame, start, 16);
  return (
    <div style={{ position: 'relative', width, height: plotH + 108, fontFamily: font.sans }}>
      {/* truth line */}
      <div style={{ position: 'absolute', left: labelW + px(truth) - 2, top: 52, width: 4, height: plotH * tA, background: color.ink, borderRadius: 2 }} />
      <div style={{ position: 'absolute', left: labelW + px(truth) - 300, width: 600, top: 0, textAlign: 'center', fontSize: type.small, fontWeight: 600, color: color.ink, opacity: tA, lineHeight: '44px' }}>{truthLabel}</div>
      {ticks.map((t) => (
        <React.Fragment key={t}>
          <div style={{ position: 'absolute', left: labelW + px(t) - 1, top: 52, width: 2, height: plotH, background: color.line, opacity: tA }} />
          <div style={{ position: 'absolute', left: labelW + px(t) - 60, width: 120, top: 52 + plotH + 6, textAlign: 'center', fontFamily: font.mono, fontSize: type.small, color: color.faint, opacity: tA }}>
            {t}
            {suffix}
          </div>
        </React.Fragment>
      ))}
      {rows.map((r, i) => {
        const s = start + 14 + i * 16;
        const a = tw(frame, s, 14);
        const g = tw(frame, s, 26);
        const y = 52 + i * rowH;
        const mid = px(r.value);
        return (
          <div key={i} style={{ position: 'absolute', left: 0, top: y, width, height: rowH, opacity: a }}>
            <div style={{ position: 'absolute', left: 0, top: 0, width: labelW, height: rowH, display: 'flex', flexDirection: 'column', justifyContent: 'center' }}>
              <div style={{ fontSize: type.body, fontWeight: 600, color: color.ink, lineHeight: '42px' }}>{r.label}</div>
              {r.detail ? <div style={{ fontFamily: font.mono, fontSize: type.small, color: color.muted, lineHeight: '36px' }}>{r.detail}</div> : null}
            </div>
            {/* range whisker */}
            <div style={{ position: 'absolute', left: labelW + mid - (mid - px(r.lo)) * g, width: (px(r.hi) - px(r.lo)) * g, top: rowH / 2 - 4, height: 8, background: color.accent, opacity: 0.45, borderRadius: 4 }} />
            <div style={{ position: 'absolute', left: labelW + mid - 15, top: rowH / 2 - 15, width: 30, height: 30, borderRadius: 15, background: color.accent, border: `4px solid ${color.bg}`, boxSizing: 'border-box' }} />
            <div style={{ position: 'absolute', left: labelW + plotW + 26, top: 0, height: rowH, display: 'flex', alignItems: 'center', fontSize: 58, fontWeight: 700, color: color.accent, fontVariantNumeric: 'tabular-nums' }}>
              <Counter value={r.value} decimals={1} suffix={suffix} start={s} dur={26} />
            </div>
          </div>
        );
      })}
    </div>
  );
};
