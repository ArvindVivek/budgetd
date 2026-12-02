// Scene 2, live on QNX. The loop next to eight busy threads (hog.cast), then the cap (cap.cast) with the strip
// beside it and the /dev/budget file. (The written worst-case bound is not shown: see video/README.md.)
import React from 'react';
import { AbsoluteFill, useCurrentFrame } from 'remotion';
import { clips, numbers, scene, targetCaption } from '../data';
import { Counter } from '../kit/Charts';
import { Terminal } from '../kit/Terminal';
import { color, contentW, onTick, space, tw, type } from '../kit/theme';
import { cue } from '../kit/timing';
import { Chip } from '../kit/UI';
import { WindowStrip } from '../kit/WindowStrip';
import { CHIP_Y, S2 } from './layout';
import { BigNumber, Cap, Show, panel } from './parts';

const s = scene('live');
const TERM_TITLE = 'host terminal, driving the QNX 8.0 guest over ssh';
const cEight = cue(s, 'when eight busy');
const cGrant = onTick(cue(s, 'An operator then'));
const cReads = cue(s, 'Budgetd reads');
const c2909 = cue(s, '2909');

export const S2Live: React.FC = () => {
  const frame = useCurrentFrame();
  const hogA = frame < cGrant ? 1 : 0;
  const capA = frame >= cGrant ? 1 : 0;
  return (
    <AbsoluteFill>
      <Show from={-30} d={4} style={{ left: space.margin, top: S2.term.y }}>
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
            ]}
            highlights={[
              { from: cGrant + 64, to: cGrant + 140, match: 'budget create hungry -w 10ms -b 2ms', dim: false, label: '2 ms of CPU in every 10 ms' },
              { from: cReads + 30, to: cReads + 400, match: '0 missed the deadline', tone: 'pass', label: 'the loop, next to the capped neighbour', labelPos: 'below' },
            ]}
          />
        </div>
      </Show>

      {/* the strip beside the file card */}
      <Show from={-30} d={4} style={{ left: S2.strip.x, top: S2.strip.y }}>
        <WindowStrip width={S2.strip.w} start={0} w0={4.0} windows={4} hogFrom={onTick(cEight)} capFrom={cGrant} legend={false} />
      </Show>

      {/* the card beside the strip: the loop alone, then next to the neighbour, then with the cap, then the file */}
      <Show from={-30} to={onTick(cEight)} d={4} style={{ left: S2.card.x, top: S2.card.y }}>
        <div style={panel({ width: S2.card.w, height: S2.card.h, borderColor: color.pass })}>
          <BigNumber tone={color.pass}>
            0 missed
          </BigNumber>
          <Cap size={type.body} weight={600}>of 500 deadlines · the loop alone</Cap>
        </div>
      </Show>
      <Show from={onTick(cEight)} to={c2909 - 30} d={4} style={{ left: S2.card.x, top: S2.card.y }}>
        <div style={panel({ width: S2.card.w, height: S2.card.h, borderColor: color.accent })}>
          <BigNumber tone={color.accent} size={72}>8 busy threads</BigNumber>
          <Cap size={type.body} weight={600}>no limit on them · priority 30</Cap>
        </div>
      </Show>
      <Show from={c2909 - 30} to={cGrant + 16} style={{ left: S2.card.x, top: S2.card.y }}>
        <div style={panel({ width: S2.card.w, height: S2.card.h })}>
          <BigNumber tone={color.fail}>
            <Counter value={numbers.hog.missed} start={0} by={c2909} dur={28} />
          </BigNumber>
          <Cap size={type.body} weight={600}>of {numbers.hog.releases.toLocaleString('en-US')} deadlines missed</Cap>
        </div>
      </Show>
      <Show from={cGrant + 40} to={cReads} style={{ left: S2.card.x, top: S2.card.y }}>
        <div style={panel({ width: S2.card.w, height: S2.card.h, borderColor: color.pass })}>
          <BigNumber tone={color.pass}>
            <Counter value={numbers.cap.missed} start={cGrant + 40} dur={20} />
            <span style={{ fontSize: 48 }}> of {numbers.cap.releases.toLocaleString('en-US')}</span>
          </BigNumber>
          <Cap size={type.body} weight={600}>missed, with the cap</Cap>
        </div>
      </Show>
      <Show from={cReads + 16} d={4} style={{ left: S2.card.x, top: S2.card.y }}>
        <div style={panel({ width: S2.card.w, height: S2.card.h })}>
          <Cap size={type.small} tone={color.accent} weight={700}>the cap, as budgetd holds it</Cap>
          {[
            ['window', '10 ms'],
            ['budget', '2 ms'],
            ['background priority', '5'],
          ].map(([k, v], i) => (
            <Cap key={k} size={type.body} weight={500} style={{ opacity: tw(frame, cReads + 24 + i * 6, 10) }}>
              {k}: {v}
            </Cap>
          ))}
          <Cap size={type.body} weight={700} tone={color.accent} style={{ opacity: tw(frame, cReads + 42, 10) }}>
            times lowered: <Counter value={10579} start={cReads + 30} dur={30} />
          </Cap>
        </div>
      </Show>

      <div style={{ position: 'absolute', left: space.margin, top: CHIP_Y }}>
        <Chip mono start={-20} tone={color.muted}>{targetCaption}</Chip>
      </div>
    </AbsoluteFill>
  );
};
