// Scene 2, live on QNX. The loop next to eight busy threads (hog.cast), then the cap (cap.cast) with the strip
// beside it, the /dev/budget file, and at the `budget bound` line the ledger that explains it.
import React from 'react';
import { AbsoluteFill, useCurrentFrame } from 'remotion';
import { clips, numbers, scene, targetCaption } from '../data';
import { Counter } from '../kit/Charts';
import { Terminal } from '../kit/Terminal';
import { color, contentW, onTick, space, tw, type } from '../kit/theme';
import { cue } from '../kit/timing';
import { Chip } from '../kit/UI';
import { WindowStrip } from '../kit/WindowStrip';
import { BoundLedger } from './BoundLedger';
import { CHIP_Y, S2 } from './layout';
import { BigNumber, Cap, Show, Source, panel } from './parts';

const s = scene('live');
const TERM_TITLE = 'host terminal, driving the QNX 8.0 guest over ssh';
const cEight = cue(s, 'when eight busy');
const cMiss = cue(s, 'it misses');
const cGrant = onTick(cue(s, 'An operator then'));
const cReads = cue(s, 'Budgetd reads');
const LEDGER = onTick(32 * 30 - 12) + 0; // 32 s: the bound lines have been in view for 2 s
const PAN = LEDGER - 78; // the camera reaches the `budget bound` lines
const TERM_OUT = LEDGER + 6;

export const S2Live: React.FC = () => {
  const frame = useCurrentFrame();
  const hogA = frame < cGrant ? 1 : 0;
  const capA = frame >= cGrant ? 1 : 0;
  return (
    <AbsoluteFill>
      <Show from={-30} to={LEDGER + 4} d={4} style={{ left: space.margin, top: S2.term.y }}>
        {/* hog.cast: the loop alone, then the neighbour arrives */}
        <div style={{ position: 'absolute', opacity: hogA }}>
          <Terminal
            clip={clips.hog}
            width={contentW}
            height={S2.term.h}
            title={TERM_TITLE}
            badge="real recording"
            timeMap={[
              [0, 0.2],
              [cEight - 14, 0.25],
              [cEight - 10, 5.19],
              [cEight + 10, 5.3],
              [cEight + 40, 6.25],
              [cEight + 600, 6.4],
            ]}
            camera={[{ at: 0, top: 'follow', fontSize: 28 }]}
            highlights={[{ from: cEight - 4, to: cEight + 70, match: 'hog hog8.hog', dim: false, label: 'the neighbour: 8 busy threads' }]}
          />
        </div>
        {/* cap.cast: grant the budget, run the loop, read what budgetd did, the bound */}
        <div style={{ position: 'absolute', opacity: capA }}>
          <Terminal
            clip={clips.cap}
            width={contentW}
            height={S2.term.h}
            title={TERM_TITLE}
            badge="real recording"
            timeMap={[
              [cGrant, 0.15],
              [cGrant + 60, 1.115],
              [cGrant + 150, 2.125],
              [cReads + 8, 12.215],
              [cReads + 700, 12.4],
            ]}
            camera={[
              { at: 0, top: 'follow', fontSize: 28 },
              { at: cReads + 8, top: 'loop: 1000 jobs, 0 missed', lead: 2, fontSize: 28, ease: 14 },
              { at: PAN, top: 'tick P', lead: 1, fontSize: 28, ease: 24 },
            ]}
            highlights={[
              { from: cGrant + 64, to: cGrant + 140, match: 'budget create hungry -w 10ms -b 2ms', dim: false, label: '2 ms of CPU in every 10 ms' },
              { from: cReads + 30, to: PAN - 10, match: '0 missed the deadline', tone: 'pass', label: 'the loop, next to the capped neighbour', labelPos: 'below' },
              { from: PAN + 30, to: TERM_OUT, match: 'MISSES the deadline', dim: false, label: 'a worst case, not a measurement', labelPos: 'right' },
            ]}
          />
        </div>
      </Show>

      {/* the strip beside the file card */}
      <Show from={-30} to={LEDGER + 4} d={4} style={{ left: S2.strip.x, top: S2.strip.y }}>
        <WindowStrip width={S2.strip.w} start={0} w0={4.0} windows={4} hogFrom={onTick(cEight)} capFrom={cGrant} legend={false} />
      </Show>

      <Show from={cMiss} to={cGrant + 16} style={{ left: S2.card.x, top: S2.card.y }}>
        <div style={panel({ width: S2.card.w, height: S2.card.h })}>
          <BigNumber tone={color.fail}>
            <Counter value={numbers.hog.missed} start={cMiss} dur={30} />
          </BigNumber>
          <Cap size={type.body} weight={600}>of {numbers.hog.releases.toLocaleString('en-US')} deadlines missed</Cap>
          <Source>evidence/final/summary.csv</Source>
          <Source style={{ marginTop: -6 }}>row S1</Source>
        </div>
      </Show>
      <Show from={cGrant + 40} to={cReads} style={{ left: S2.card.x, top: S2.card.y }}>
        <div style={panel({ width: S2.card.w, height: S2.card.h, borderColor: color.pass })}>
          <BigNumber tone={color.pass}>
            <Counter value={numbers.cap.missed} start={cGrant + 40} dur={20} />
            <span style={{ fontSize: 48 }}> of {numbers.cap.releases.toLocaleString('en-US')}</span>
          </BigNumber>
          <Cap size={type.body} weight={600}>missed, with the cap</Cap>
          <Source>evidence/final/summary.csv</Source>
          <Source style={{ marginTop: -6 }}>row S2</Source>
        </div>
      </Show>
      <Show from={cReads + 16} to={LEDGER + 4} d={4} style={{ left: S2.card.x, top: S2.card.y }}>
        <div style={panel({ width: S2.card.w, height: S2.card.h })}>
          <Cap mono size={type.small} tone={color.accent} weight={700}>/dev/budget/hungry</Cap>
          {['window_us=10000', 'budget_us=2000', 'bg_prio=5', 'demotions=10579'].map((l, i) => (
            <Cap key={l} mono size={type.small} weight={400} style={{ opacity: tw(frame, cReads + 24 + i * 6, 10) }}>
              {l}
            </Cap>
          ))}
          <Source style={{ marginTop: 6 }}>clips/cap.cast, a live re-run</Source>
        </div>
      </Show>

      <Show from={LEDGER} d={4} style={{ left: space.margin, top: S2.term.y, background: color.bg, width: contentW, height: 704 }}>
        <BoundLedger start={LEDGER} />
      </Show>

      <div style={{ position: 'absolute', left: space.margin, top: CHIP_Y }}>
        <Chip mono start={-20} tone={color.muted}>{targetCaption}</Chip>
      </div>
    </AbsoluteFill>
  );
};
