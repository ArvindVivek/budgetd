// Scene 3, the result: 60,000 releases and no miss; the shared-server attack (flood.cast) and the strip reused for
// it; the three rows of the attack; the journal restoring lowered threads after kill -9 (restore.cast).
import React from 'react';
import { AbsoluteFill, useCurrentFrame } from 'remotion';
import { clips, numbers, scene, targetCaption } from '../data';
import { ArchDiagram } from '../kit/ArchDiagram';
import { BarChart, Counter } from '../kit/Charts';
import { FitCheck } from '../kit/fit';
import { Terminal } from '../kit/Terminal';
import { color, contentW, easeOut, font, onTick, space, tw, type } from '../kit/theme';
import { cue } from '../kit/timing';
import { Chip, SceneTitle } from '../kit/UI';
import { WindowStrip } from '../kit/WindowStrip';
import { CHIP_Y, S3, TOP } from './layout';
import { BigNumber, Cap, Show, Source, panel } from './parts';

const s = scene('result');
const TERM_TITLE = 'host terminal, driving the QNX 8.0 guest over ssh';
const cCap = cue(s, 'With the cap');
const cDelay = cue(s, 'its longest delay');
const cHardest = onTick(cue(s, 'The hardest case'));
const cLimit = cue(s, 'Limiting the program');
const cInherit = cue(s, 'because each message');
const cLower = cue(s, 'Lowering the waiting');
const cNone = cue(s, 'the task then');
const cJournal = cue(s, 'A journal restores');

const P1_OUT = cHardest - 4;
const BARS = onTick(cNone + 12); // the three rows of the attack
const BARS_OUT = cJournal + 4;

const DIAG_H = S3.diag.h;
const TERM_Y = S3.term.y;

const R = numbers.restore;
const STEPS = [
  { head: 'A program spends its budget', big: '5f', sub: `${R.before} threads at priority 5f` },
  { head: 'kill -9 budgetd', big: '5f', sub: `still ${R.afterKill} threads at 5f: nobody is left to restore them` },
  { head: 'budgetd starts again', big: `restored=${R.restored}`, sub: 'event=replay, read from the journal in /dev/shmem' },
  { head: 'after the replay', big: '30f', sub: `${R.restored} threads back at their saved priority 30f` },
];

export const S3Result: React.FC = () => {
  const frame = useCurrentFrame();
  const cardW = (contentW - 2 * 40) / 3;
    const A = numbers.attack;
  return (
    <AbsoluteFill>
      {/* 1. the headline result, with the strip capped underneath */}
      <Show from={-10} to={P1_OUT + 4} d={4} style={{ left: space.margin, top: TOP, width: contentW }}>
        <div style={{ display: 'flex', gap: 40 }}>
          <div style={panel({ width: cardW, height: 216 })}>
            <BigNumber tone={color.accent2}>
              <Counter value={numbers.cap.releases} start={cCap + 4} dur={40} />
            </BigNumber>
            <Cap>releases of the control loop</Cap>
          </div>
          <div style={panel({ width: cardW, height: 216, borderColor: color.pass })}>
            <BigNumber tone={color.pass}>
              <Counter value={numbers.cap.missed} start={cCap + 4} dur={10} />
            </BigNumber>
            <Cap>missed deadlines</Cap>
          </div>
          <div style={panel({ width: cardW, height: 216, opacity: tw(frame, cDelay - 12, 14) })}>
            <BigNumber tone={color.accent}>
              <Counter value={numbers.cap.maxDelayMs} decimals={2} suffix=" ms" start={cDelay} dur={30} />
            </BigNumber>
            <Cap>longest start delay</Cap>
          </div>
        </div>
        <Source style={{ marginTop: 14 }}>evidence/final/summary.csv, row S2 (max_delay_ns {numbers.cap.maxDelayNs.toLocaleString('en-US')})</Source>
        <div style={{ marginTop: 14 }}>
          <WindowStrip width={contentW} start={0} w0={5.0} capFrom={0} legend={false} counterLabel="deadlines met, with the cap" />
        </div>
      </Show>

      {/* 2. the server attack: diagram on top, the real recording below */}
      <Show from={cHardest} to={BARS + 6} d={4} style={{ left: space.margin, top: TOP, width: contentW, height: DIAG_H }}>
        <ArchDiagram
          width={contentW}
          height={DIAG_H}
          nodes={[
            { id: 'n', x: 0, y: 90, w: 460, h: 140, title: 'the neighbour', sub: 'two threads, no work itself', tone: 'accent', at: cHardest },
            { id: 'srv', x: 650, y: 90, w: 460, h: 140, title: 'budsrv', sub: 'does the work for it', mono: true, at: cHardest + 16 },
            { id: 'loop', x: 1300, y: 90, w: 460, h: 140, title: 'the control loop', sub: 'every 10 ms', tone: 'wait', at: cHardest + 32 },
          ]}
          edges={[
            { from: 'n', to: 'srv', at: cHardest + 20, label: 'messages', tone: 'accent', packets: { from: cHardest + 30, to: cLower + 60 } },
            { from: 'srv', to: 'loop', at: cInherit, label: 'outranks', tone: 'plain', dashed: true, until: cLower },
          ]}
        />
        <Show from={cLimit} style={{ left: 0, top: 24 }}>
          <Chip start={cLimit} until={cInherit + 20}>cap: 0.5 ms in every 10 ms</Chip>
        </Show>
        <Show from={cLimit + 24} style={{ left: 650, top: 24 }}>
          <Chip start={cLimit + 24} until={cInherit + 20}>cap: 0.5 ms in every 10 ms</Chip>
        </Show>
        <Show from={cInherit} to={cLower + 6} style={{ left: 650, top: 238, width: 1110 }}>
          <Cap tone={color.accent} size={type.small} weight={700} style={{ whiteSpace: 'nowrap' }}>↑ priority inheritance: each message lifts the server to its sender's priority</Cap>
          <FitCheck text="↑ priority inheritance: each message lifts the server to its sender's priority" width={1110} size={type.small} weight={700} />
        </Show>
        <Show from={cLimit + 156} to={cInherit + 30} style={{ left: 1190, top: 24 }}>
          <Chip start={cLimit + 156} until={cInherit + 30} tone={color.fail}>limiting both does not help</Chip>
        </Show>
        <Show from={cLower} style={{ left: 0, top: 24 }}>
          <Chip start={cLower} filled tone={color.pass}>senders lowered to the background priority</Chip>
        </Show>
      </Show>

      <Show from={cHardest + 24} to={BARS + 6} d={4} style={{ left: space.margin, top: TERM_Y }}>
        <Terminal
          clip={clips.flood}
          width={contentW}
          height={S3.term.h}
          title={TERM_TITLE}
          badge="real recording"
          timeMap={[
            [cHardest + 20, 0.15],
            [cLimit - 14, 0.2],
            [cLimit, 2.125],
            [cLimit + 36, 3.13],
            [cLimit + 66, 5.23],
            [cLimit + 150, 62.77],
            [cLower - 40, 62.8],
            [cLower, 64.81],
            [cLower + 30, 65.82],
            [cLower + 80, 75.91],
            [cLower + 700, 76],
          ]}
          camera={[{ at: 0, top: 'follow', fontSize: 28 }]}
          highlights={[
            { from: cLimit + 156, to: cInherit + 30, match: 'jobs, 1000 missed', tone: 'fail' },
            { from: cLower + 86, to: BARS - 10, match: 'jobs, 0 missed', tone: 'pass' },
          ]}
        />
      </Show>

      {/* 3. the three rows of the attack */}
      <Show from={BARS - 4} to={BARS_OUT} d={4} style={{ left: space.margin, top: TOP, width: contentW, height: 704, background: color.bg }}>
        <SceneTitle title="Missed, of 12,000 deadlines" start={BARS} size={60} ruleW={520} />
        <div style={{ marginTop: 26 }}>
          <BarChart
            width={contentW}
            labelW={600}
            valueW={560}
            max={A.releases}
            start={BARS + 10}
            stagger={18}
            rows={A.rows.map((r) => ({
              label: r.label,
              sub: r.id,
              value: r.missed,
              tone: r.missed ? color.fail : color.pass,
              tag: `of ${A.releases.toLocaleString('en-US')}`,
            }))}
          />
        </div>
        <Source style={{ marginTop: 10 }}>{A.source}</Source>
      </Show>

      {/* 4. the journal */}
      <Show from={cJournal - 4} d={4} style={{ left: space.margin, top: TOP, width: contentW, height: 704, background: color.bg }}>
        <SceneTitle title="A journal restores every lowered thread" start={cJournal} size={60} ruleW={520} />
        <div style={{ display: 'flex', gap: 40, marginTop: 40 }}>
          {STEPS.map((st, i) => {
            const at = cJournal + 15 + i * 36;
            const a = easeOut(tw(frame, at, 14));
            return (
              <div key={i} style={panel({ width: (contentW - 120) / 4, height: 360, opacity: a, transform: `translateY(${(1 - a) * 18}px)`, borderColor: i === 3 ? color.pass : color.line })}>
                <Cap mono size={type.small} tone={color.accent} weight={700}>step {i + 1}</Cap>
                <Cap size={type.small} weight={700} style={{ marginTop: 6, minHeight: 72 }}>{st.head}</Cap>
                <div style={{ fontFamily: font.mono, fontWeight: 700, fontSize: 48, lineHeight: '62px', color: i === 3 ? color.pass : color.ink, marginTop: 10, whiteSpace: 'nowrap' }}>{st.big}</div>
                <Cap size={type.small} weight={400} tone={color.muted} style={{ marginTop: 8 }}>{st.sub}</Cap>
              </div>
            );
          })}
        </div>
        <FitCheck text="restored=3" width={(contentW - 120) / 4 - 60} size={48} weight={700} family={font.mono} />
        <FitCheck text="A program spends its budget" width={(contentW - 120) / 4 - 60} size={type.small} weight={700} wrap />
        <Source style={{ marginTop: 14 }}>{R.source}</Source>
      </Show>

      <div style={{ position: 'absolute', left: space.margin, top: CHIP_Y }}>
        <Chip mono start={-20} tone={color.muted}>{targetCaption}</Chip>
      </div>
    </AbsoluteFill>
  );
};
