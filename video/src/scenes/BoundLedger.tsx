// The bound, explained. The clip's `budget bound` prints "response bound = 16.039 ms -> MISSES the deadline".
// That is a worst-case promise fixed before any run, not a result. This ledger shows what it adds up to, against
// the 10 ms deadline, and directly beneath it, on the same scale, what was measured with the cap.
import React from 'react';
import { useCurrentFrame } from 'remotion';
import { numbers } from '../data';
import { StackedBar } from '../kit/Charts';
import { FitCheck } from '../kit/fit';
import { color, font, tw, type } from '../kit/theme';
import { Rise, SceneTitle } from '../kit/UI';
import { Cap, Source } from './parts';

const B = numbers.bound;
const SRC = 'evidence/final/summary.csv rows S0, S2 · clips/cap.cast · docs/design.md';

export const LEDGER_CAPTION = `The formula is a worst-case promise and was fixed before any run (commit ${B.commit}); its largest term is the virtual machine's own timer jitter, measured with budgetd absent. The cap itself held.`;

export const BoundLedger: React.FC<{ start: number }> = ({ start }) => {
  const frame = useCurrentFrame();
  const w = 1760;
  const scale = w / B.totalMs;
  const px = (ms: number) => ms * scale;
  const leakX = px(B.j0Ms);
  const leakW = px(B.leakMs * B.leaks);
  const eX = leakX + leakW;
  const barTop = 372 - 116; // relative to the ledger's top
  const labelsTop = barTop + 56 + 28 + 40 + 24; // under the compare bar
  const lab = (at: number) => tw(frame, start + at, 14);
  const measured = `with the cap · longest delay ${numbers.cap.maxDelayMs.toFixed(2)} ms · 0 of ${numbers.cap.releases.toLocaleString('en-US')} missed`;
  return (
    <div style={{ position: 'relative', width: w, height: 720 }}>
      <SceneTitle title="What the worst case could add up to" start={start} size={60} ruleW={520} />
      <Rise start={start + 8} style={{ position: 'absolute', top: 122 }}>
        <Cap mono weight={400} size={type.small} tone={color.muted} style={{ whiteSpace: 'nowrap' }}>
          budget bound: response bound = 16.039 ms → <span style={{ color: color.accent, fontWeight: 700 }}>MISSES the deadline</span>
        </Cap>
        <Cap mono weight={400} size={type.small} tone={color.muted} style={{ whiteSpace: 'nowrap', marginTop: 4 }}>
          J0 {B.j0Ms.toFixed(2)} + {B.leaks} × {B.leakMs.toFixed(1)} + e {B.eMs.toFixed(0)} = {B.totalMs.toFixed(2)} ms, drawn to scale below
        </Cap>
      </Rise>

      <div style={{ position: 'absolute', top: barTop, left: 0 }}>
        <StackedBar
          width={w}
          start={start + 12}
          labels={false}
          segments={[
            { label: 'J0', value: B.j0Ms, tone: color.accent2 },
            { label: 'leak 1', value: B.leakMs, tone: color.accent },
            { label: 'leak 2', value: B.leakMs, tone: color.accent },
            { label: 'leak 3', value: B.leakMs, tone: color.accent },
            { label: 'e', value: B.eMs, tone: '#8a8680' },
          ]}
          markers={[{ at: B.deadlineMs, label: `deadline ${B.deadlineMs} ms`, dashed: true, tone: color.ink }]}
        />
      </div>
      {/* the measured bar, on the same scale, directly beneath */}
      <div style={{ position: 'absolute', top: barTop + 56 + 28, left: 0, width: w, height: 40 }}>
        <div style={{ position: 'absolute', left: 0, top: 0, height: 40, width: px(numbers.cap.maxDelayMs) * tw(frame, start + 52, 26), background: color.pass, borderRadius: 8 }} />
        <div style={{ position: 'absolute', left: px(numbers.cap.maxDelayMs) + 24, top: 0, height: 40, display: 'flex', alignItems: 'center', fontSize: type.small, fontWeight: 700, color: color.pass, whiteSpace: 'nowrap', opacity: lab(66) }}>{measured}</div>
      </div>
      <FitCheck text={measured} width={px(B.deadlineMs) - px(numbers.cap.maxDelayMs) - 24 - 24} size={type.small} weight={700} />

      {/* labels, in fixed columns under the bars */}
      <div style={{ position: 'absolute', top: labelsTop, left: 0, width: px(B.j0Ms) - 20, opacity: lab(30) }}>
        <Cap size={type.small} tone={color.accent2} weight={700}>{B.j0Ms.toFixed(2)} ms · the machine's own jitter</Cap>
        <Cap size={type.small} tone={color.muted} weight={500}>the loop alone, no budgetd (S0), {numbers.cap.releases.toLocaleString('en-US')} releases</Cap>
      </div>
      <div style={{ position: 'absolute', top: labelsTop, left: leakX, width: leakW - 20, opacity: lab(40) }}>
        <Cap size={type.small} tone={color.accent} weight={700}>3 × {B.leakMs.toFixed(1)} ms · budgetd's worst case per window</Cap>
        <Cap size={type.small} tone={color.muted} weight={500}>what one window of the cap can leak, counted three times</Cap>
      </div>
      <div style={{ position: 'absolute', top: labelsTop, left: eX + 8, width: w - eX - 8, opacity: lab(48) }}>
        <Cap size={type.small} tone={color.muted} weight={700}>e {B.eMs.toFixed(0)} ms</Cap>
        <Cap size={type.small} tone={color.muted} weight={500}>loop work</Cap>
      </div>
      <FitCheck text={`${B.j0Ms.toFixed(2)} ms · the machine's own jitter`} width={px(B.j0Ms) - 20} size={type.small} weight={700} />
      <FitCheck text="3 × 3.5 ms · budgetd's worst case per window" width={leakW - 20} size={type.small} weight={700} />

      <Rise start={start + 80} style={{ position: 'absolute', top: labelsTop + 140, left: 0, width: w }}>
        <Cap size={type.body} weight={500} tone={color.ink} style={{ lineHeight: '48px', textWrap: 'balance' } as React.CSSProperties}>{LEDGER_CAPTION}</Cap>
        <Source style={{ marginTop: 6 }}>{SRC}</Source>
        <FitCheck text={SRC} width={w} size={type.small} family={font.mono} />
      </Rise>
    </div>
  );
};
