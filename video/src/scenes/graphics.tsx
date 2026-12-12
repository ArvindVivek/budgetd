// The four graphic paragraphs of "Three attacks" (doc 15, section 2.4): the metronome (P1), the three QNX
// interfaces (P5), the full runs (P9) and the close with the take's scoreboard and the end card (P10).
// Every number here is an evidence number from data.ts (numbers), except the scoreboard, which is the take's own.
import React from 'react';
import { AbsoluteFill, useCurrentFrame } from 'remotion';
import { captions, numbers, product, scene } from '../data';
import { fmt } from '../kit/Charts';
import { useFit } from '../kit/fit';
import { TimeAxis } from '../kit/TimeAxis';
import { color, contentW, font, onTick, space, tw, type } from '../kit/theme';
import { cue } from '../kit/timing';
import { Chip, QnxLogo, Rise, SceneTitle } from '../kit/UI';
import { WindowStrip } from '../kit/WindowStrip';
import { CHIP_Y, IFACE, RUNS } from './layout';
import { BigNumber, Cap, Show, panel } from './parts';
import { BOARD, boardWidth, Scoreboard, scoreRows } from './takeParts';

// ---------- P1: the metronome ----------
export const Metronome: React.FC = () => {
  const s = scene('metronome');
  const cVision = onTick(cue(s, 'A vision package'));
  return (
    <AbsoluteFill>
      <div style={{ position: 'absolute', left: space.margin, top: 150 }}>
        <SceneTitle title="A control task. Every 10 ms." start={-20} ruleW={560} />
      </div>
      <div style={{ position: 'absolute', left: space.margin, top: 380 }}>
        <WindowStrip width={contentW} start={0} w0={5.0} hogFrom={cVision} hogLabel="vision package, no limit" legend={false} counterLabel="on time" />
      </div>
    </AbsoluteFill>
  );
};

// ---------- P5: three interfaces QNX already provides ----------
const NODE_W = 420;
const NODE_H = 150;
const ARROWS = [
  { phrase: "another process's clock", label: "another process's clock", dir: 1 },
  { phrase: 'priorities set from', label: 'priority set from outside', dir: -1 },
  { phrase: 'process start and', label: 'start and end events', dir: 1 },
];
export const Interfaces: React.FC = () => {
  const frame = useCurrentFrame();
  const s = scene('interfaces');
  const at = ARROWS.map((a) => onTick(cue(s, a.phrase)));
  const cTimer = onTick(cue(s, 'A timer on'));
  const cTick = cue(s, 'read on every tick');
  const T = numbers.timer;
  // The capped program's priority: 30, lowered to 5 once the priority arrow is lit, back to 30 a window later.
  const prio = frame >= at[1] + 15 && frame < at[1] + 45 ? 5 : 30;
  const diagA = 1 - 0.7 * tw(frame, cTimer - 6, 12);
  const gapX = contentW - 2 * NODE_W;
  const arrowY = (i: number) => 40 + i * 64;
  useFit("priority set from outside", gapX - 40, type.small, { weight: 600 });
  return (
    <AbsoluteFill>
      <div style={{ position: 'absolute', left: space.margin, top: 130 }}>
        <SceneTitle title="Three interfaces QNX provides" start={-10} ruleW={520} />
      </div>
      <div style={{ position: 'absolute', left: space.margin, top: IFACE.diag.y, width: contentW, height: IFACE.diag.h, opacity: diagA }}>
        <div style={{ ...panel({ position: 'absolute', left: 0, top: 30, width: NODE_W, height: NODE_H, borderColor: color.accent }) }}>
          <Cap size={type.body} weight={700}>capped program</Cap>
          <Cap mono size={type.lead} weight={700} tone={prio === 5 ? color.muted : color.accent} style={{ marginTop: 10 }}>{`priority ${prio}`}</Cap>
        </div>
        <div style={{ ...panel({ position: 'absolute', right: 0, top: 30, width: NODE_W, height: NODE_H, borderColor: color.accent2 }) }}>
          <Cap mono size={type.lead} weight={700} tone={color.accent}>budgetd</Cap>
          <Cap size={type.small} weight={500} tone={color.muted} style={{ marginTop: 10 }}>an ordinary process</Cap>
        </div>
        {ARROWS.map((a, i) => {
          const p = tw(frame, at[i], 12);
          const on = frame >= at[i];
          const y = 30 + arrowY(i);
          const tone = on ? color.ink : color.line;
          return (
            <div key={i} style={{ position: 'absolute', left: NODE_W + 20, top: y, width: gapX - 40, height: 56 }}>
              <svg width={gapX - 40} height={20} style={{ position: 'absolute', left: 0, top: 36 }}>
                <line x1={a.dir > 0 ? 0 : 14} y1={10} x2={a.dir > 0 ? (gapX - 54) * p : gapX - 40} y2={10} stroke={tone} strokeWidth={4} />
                {a.dir > 0 ? <polygon points={`${(gapX - 54) * p},2 ${(gapX - 54) * p + 14},10 ${(gapX - 54) * p},18`} fill={tone} /> : <polygon points="14,2 0,10 14,18" fill={tone} opacity={p} />}
              </svg>
              <div style={{ position: 'absolute', left: 0, width: gapX - 40, top: 0, textAlign: 'center', fontSize: type.small, fontWeight: 600, color: on ? color.ink : color.faint, opacity: 0.25 + 0.75 * p, whiteSpace: 'nowrap' }}>{a.label}</div>
            </div>
          );
        })}
      </div>
      <Show from={cTimer} style={{ left: space.margin, top: IFACE.axis.y, width: contentW }}>
        <TimeAxis
          from={0}
          to={3}
          unit="ms"
          width={contentW}
          height={120}
          ticks={[0, 1, 2, 3]}
          start={cTimer}
          labelW={900}
          markers={[{ at: 0, label: 'budget spent', tone: color.accent, start: cTimer }]}
          events={[
            { at: T.lateMs, label: `kernel timer: ${T.lateMs.toFixed(2)} ms late`, tone: color.fail, start: cTimer + 8, row: 0, side: 'left' },
            { at: T.tickMs, label: 'now: read on every tick', tone: color.pass, start: cTick, row: 1 },
          ]}
          cursor={{ fromFrame: cTimer + 4, toFrame: cTimer + 34, to: T.lateMs, tone: color.fail }}
        />
      </Show>
    </AbsoluteFill>
  );
};

// ---------- P9: the full runs ----------
const Stat: React.FC<{ value: React.ReactNode; label: string; tone: string; w: number; start: number }> = ({ value, label, tone, w, start }) => (
  <Rise start={start} style={{ width: w }}>
    <div style={panel({ width: w, height: RUNS.cards.h })}>
      <BigNumber tone={tone} size={96}>{value}</BigNumber>
      <Cap size={type.body} weight={600} style={{ marginTop: 22, whiteSpace: 'nowrap' }}>{label}</Cap>
    </div>
  </Rise>
);
export const Runs: React.FC = () => {
  const s = scene('runs');
  const c60 = onTick(cue(s, 'sixty thousand'));
  const cDelay = cue(s, 'longest start delay');
  const cCpu = onTick(cue(s, 'Budgetd used'));
  const cAttack = cue(s, 'twenty attack programs');
  const w = (contentW - 2 * 40) / 3;
  const N = numbers;
  const attackers = N.judged.model.programs + N.judged.random.programs;
  const breaches = N.judged.model.breaches + N.judged.random.breaches;
  return (
    <AbsoluteFill>
      <div style={{ position: 'absolute', left: space.margin, top: 130 }}>
        <SceneTitle title="The full runs" start={-10} ruleW={420} />
      </div>
      <div style={{ position: 'absolute', left: space.margin, top: RUNS.strip.y }}>
        <WindowStrip width={contentW} start={0} w0={40} windows={7} capFrom={-600} showCounter={false} legend={false} />
      </div>
      <Show from={c60 - 4} to={cCpu - 2} d={4} style={{ left: space.margin, top: RUNS.cards.y, width: contentW, display: 'flex', gap: 40 }}>
        <Stat start={c60} value={fmt(N.cap.releases)} label="releases" tone={color.accent2} w={w} />
        <Stat start={c60 + 8} value="0" label="missed" tone={color.pass} w={w} />
        <Stat start={cDelay} value={`${N.cap.maxDelayMs.toFixed(2)} ms`} label="longest start delay" tone={color.ink} w={w} />
      </Show>
      <Show from={cCpu} d={4} style={{ left: space.margin, top: RUNS.cards.y, width: contentW, display: 'flex', gap: 40 }}>
        <Stat start={cCpu} value={`${N.cpu.one.percent.toFixed(1)} %`} label="of one processor" tone={color.accent} w={w} />
        <Stat start={cAttack} value={`${attackers}`} label="attack programs" tone={color.fail} w={w} />
        <Stat start={cAttack + 8} value={`${breaches}`} label="escaped the cap" tone={color.pass} w={w} />
      </Show>
      <div style={{ position: 'absolute', left: space.margin, top: CHIP_Y }}>
        <Chip mono start={-10} tone={color.muted} style={{ color: color.ink }}>{captions.target}</Chip>
      </div>
    </AbsoluteFill>
  );
};

// ---------- P10: the scoreboard from the take, then a hard cut on a tick to the end card ----------
export const EndCard: React.FC<{ start?: number }> = ({ start = 0 }) => {
  const frame = useCurrentFrame();
  const a = tw(frame, start, 10);
  return (
    <div style={{ position: 'absolute', left: space.margin, top: 170, width: contentW, opacity: a }}>
      <div style={{ fontFamily: font.mono, fontSize: 176, fontWeight: 700, color: color.accent, letterSpacing: -6, lineHeight: '190px' }}>{product.name}</div>
      <div style={{ fontSize: 50, fontWeight: 600, lineHeight: '64px', marginTop: 30, maxWidth: 1400 }}>{product.tagline}</div>
      <div style={{ fontFamily: font.mono, fontSize: 54, fontWeight: 700, marginTop: 40, color: color.accent }}>{product.repo}</div>
      <div style={{ display: 'flex', gap: 18, marginTop: 34 }}>
        <Chip start={start}>{product.license}</Chip>
        <Chip start={start}>{product.category}</Chip>
        <Chip start={start} tone={color.muted} style={{ color: color.ink }}>{product.event}</Chip>
      </div>
      <div style={{ display: 'flex', alignItems: 'center', gap: 22, marginTop: 40, fontSize: type.lead, fontWeight: 600, color: color.muted }}>
        <span>built for and measured on</span>
        <QnxLogo height={60} />
        <span style={{ color: color.ink }}>8.0</span>
      </div>
    </div>
  );
};

export const Close: React.FC = () => {
  const frame = useCurrentFrame();
  const s = scene('close');
  const cEnd = onTick(cue(s, 'Each number shown'));
  if (frame >= cEnd) return <EndCard start={cEnd - 10} />;
  const rows = scoreRows();
  const show = rows.map((_, i) => [tw(frame, i * 6, 8), tw(frame, i * 6, 8), tw(frame, i * 6, 8)]);
  const k = 1.9;
  const boardW = boardWidth(k);
  return (
    <AbsoluteFill>
      <div style={{ position: 'absolute', left: space.margin, top: 130 }}>
        <SceneTitle title="Three attacks" start={-10} ruleW={420} />
      </div>
      <div style={{ position: 'absolute', left: space.margin + (BOARD.nameW + BOARD.pad) * k, top: 300, display: 'flex', fontSize: type.body, fontWeight: 600, color: color.muted, opacity: tw(frame, 0, 8) }}>
        <div style={{ width: BOARD.cellW * k }}>without</div>
        <div style={{ width: BOARD.cellW * k }}>with budgetd</div>
      </div>
      <Scoreboard rows={rows} show={show} k={k} style={{ left: space.margin, top: 350, width: boardW - 2 * BOARD.pad * k }} />
      <div style={{ position: 'absolute', left: space.margin, top: CHIP_Y }}>
        <Chip mono start={-10} tone={color.muted} style={{ color: color.ink }}>{captions.target}</Chip>
      </div>
    </AbsoluteFill>
  );
};
