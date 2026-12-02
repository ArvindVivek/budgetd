// Scene 4, what is specific to QNX: three interfaces QNX already provides, and the kernel timer that fires late.
import React from 'react';
import { AbsoluteFill, useCurrentFrame } from 'remotion';
import { numbers, scene } from '../data';
import { FitCheck } from '../kit/fit';
import { TimeAxis } from '../kit/TimeAxis';
import { color, contentW, font, onTick, space, tw, type } from '../kit/theme';
import { cue } from '../kit/timing';
import { Rise, SceneTitle } from '../kit/UI';
import { Cap, Show, Source, panel } from './parts';

const s = scene('qnx');
const cClock = onTick(cue(s, 'the clock of another'));
const cPrio = onTick(cue(s, 'the setting of'));
const cNote = onTick(cue(s, 'and notification'));
const cFirst = cue(s, 'The first design');
const cLate = cue(s, 'but QNX can');
const cNow = cue(s, 'so Budgetd now');

const CARDS = [
  { at: cClock, head: "another process's clock", sub: 'the processor time a program has used, read from outside' },
  { at: cPrio, head: "set a thread's priority from outside", sub: 'lower every thread of a program, then put it back' },
  { at: cNote, head: 'process start and end notification', sub: 'new programs and exits are seen as they happen' },
];

export const S4Qnx: React.FC = () => {
  const frame = useCurrentFrame();
  const w = (contentW - 80) / 3;
  const T = numbers.timer;
  const axisW = contentW;
  return (
    <AbsoluteFill>
      <div style={{ position: 'absolute', left: space.margin, top: 116 }}>
        <SceneTitle title="No kernel module. No change to the program." start={-10} ruleW={640} />
      </div>
      {/* the three interfaces, below, each in as it is spoken */}
      <div style={{ position: 'absolute', left: space.margin, top: 640, width: contentW, display: 'flex', gap: 40 }}>
        {CARDS.map((c, i) => (
          <Show key={i} from={-6} style={{ position: 'relative' }}>
            <div style={panel({ width: w, height: 260, borderColor: color.accent2, opacity: 0.3 + 0.7 * tw(frame, c.at, 12) })}>
              <Cap mono size={type.small} tone={color.accent2} weight={700}>QNX provides · {i + 1} of 3</Cap>
              <Cap size={type.body} weight={700} style={{ marginTop: 4, minHeight: 88 }}>{c.head}</Cap>
              <Cap size={type.small} weight={400} tone={color.muted}>{c.sub}</Cap>
            </div>
          </Show>
        ))}
      </div>
      <FitCheck text="process start and end notification" width={w - 56} size={type.body} weight={700} wrap />
      <FitCheck text="the processor time a program has used, read from outside" width={w - 56} size={type.small} wrap />

      <Show from={-6} style={{ left: space.margin, top: 232, width: contentW }}>
        <div style={{ opacity: 0.32 + 0.68 * tw(frame, cFirst - 4, 14) }}>
        <Cap size={type.lead} weight={700} style={{ fontFamily: font.title, textTransform: 'uppercase', letterSpacing: 1, whiteSpace: 'nowrap' }}>
          after the budget is spent: how long until budgetd reacts?
        </Cap>
        <FitCheck text="AFTER THE BUDGET IS SPENT: HOW LONG UNTIL BUDGETD REACTS?" width={contentW} size={type.lead} weight={700} family={font.title} />
        <div style={{ marginTop: 14 }}>
          <TimeAxis
            from={0}
            to={3}
            unit="ms"
            width={axisW}
            height={140}
            ticks={[0, 1, 2, 3]}
            start={0}
            labelW={1300}
            markers={[{ at: 0, label: 'budget spent', tone: color.accent, start: cFirst + 6 }]}
            events={[
              { at: T.lateMs, label: `the kernel timer: fired ${T.lateMs.toFixed(2)} ms late, worst of 300`, tone: color.fail, start: cLate, row: 0, side: 'left' },
              { at: T.reactionCapMs, label: `budgetd now: reads the clock on every ${T.tickMs.toFixed(0)} ms tick, reacts within ${T.reactionCapMs.toFixed(1)} ms`, tone: color.pass, start: cNow, row: 1 },
            ]}
            cursor={{ fromFrame: cLate, toFrame: cLate + 36, to: T.lateMs, tone: color.fail }}
          />
        </div>
        <FitCheck text={`the kernel timer: fired ${T.lateMs.toFixed(2)} ms late, worst of 300`} width={1300} size={type.body} weight={700} />
        <FitCheck text={`budgetd now: reads the clock on every ${T.tickMs.toFixed(0)} ms tick, reacts within ${T.reactionCapMs.toFixed(1)} ms`} width={1300} size={type.body} weight={700} />
        </div>
      </Show>
    </AbsoluteFill>
  );
};
