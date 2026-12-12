// The six scenes on the take (doc 15, section 2.3: paragraphs 2, 3, 4, 6, 7 and 8). footage/EDL.json says which
// stretch of the take each one shows and scripts/take.mjs fits it to the voice; everything here is placed by take
// time or mark, so it stays on its moment. Boxes come from the marks (take/demo.sh); a terminal row is 49 take
// px and a character 24. The panes: A, the control loop, across the top (rows 0 to 9); B, the operator, lower
// left; C, the neighbour's busy threads and their priority now, lower right.
// Numbers on screen are the take's own: the scoreboard reads the missed counts at the marks (takeParts.tsx).
import React from 'react';
import { captions } from '../data';
import { ArchPip, Callout, Camera, DemoTake, LatencyTimer, SpeedBadge } from '../kit/demo';
import { color } from '../kit/theme';
import { BADGE_POS, Between, FlipStrip, Sweep, TakeChip, TakeScoreboard, TIMER_POS, mark } from './takeParts';

type Box = [number, number, number, number];
const box = (id: string): Box | undefined => mark(id)?.box;
/** A sweep over a mark's line, or nothing before a take exists. */
const SweepAt: React.FC<{ at: string; line: string; tone: string; hold?: number }> = ({ at, line, tone, hold }) => {
  const b = box(line);
  return b ? <Sweep at={at} box={b} tone={tone} hold={hold} /> : null;
};

// The scoreboard's cells: [row, column, when]. Rows: neighbour, guard killed, server flood; column 1 is without
// the cap (or the guard), column 2 with it.
const CELLS: [number, number, string][] = [
  [0, 1, 'r1-done'],
  [0, 2, 'r1b-done'],
  [1, 1, 'stuck'],
  [1, 2, 'restored'],
  [2, 1, 'r2-done'],
  [2, 2, 'r2b-done'],
];
// Pane C's one line ("8 threads at priority 5f"). The stuck and restored marks box the whole pane, which is too
// tall to zoom on or to point at.
const PANE_C_LINE: Box = [1630, 661, 600, 49];
const Timer: React.FC<{ from: string; to: string; hide: string }> = ({ from, to, hide }) => <LatencyTimer from={from} to={to} hide={hide} label="Real time" pos={TIMER_POS} />;

/** Paragraph 2: the task alone, then beside eight busy threads. */
export const Neighbour: React.FC = () => (
  <DemoTake scene="neighbour">
    <Camera
      zooms={[
        { at: 'base-done', box: box('base-done'), scale: 1.7, hold: 2.6 },
        { at: 'r1-done', box: box('r1-line'), scale: 1.7, hold: 2.8 },
      ]}
    />
    <SpeedBadge pos={BADGE_POS} />
    <TakeChip at={0} dur={4.4} text={captions.target} />
    <Callout at="hog-prio" text="eight threads at 30" hold={2.2} />
    <Timer from="r1-loop" to="r1-done" hide="r1-done+0.3" />
    <SweepAt at="r1-done" line="r1-line" tone={color.fail} hold={2.6} />
    <TakeScoreboard cells={CELLS} from="r1-done" />
  </DemoTake>
);

/** Paragraph 3: the cap. Two milliseconds in every ten; the task misses nothing. */
export const Cap: React.FC = () => (
  <DemoTake scene="cap">
    <Camera zooms={[{ at: 'cap-create', scale: 1.8, hold: 2.8 }]} />
    <SpeedBadge pos={BADGE_POS} />
    <Callout at="cap-create" side="bottom" text="2 ms in every 10" hold={2.6} />
    <Callout at="cap-run+1.2" box={box('hog-prio')} text="lowered to 5" hold={2.2} />
    <Timer from="r1b-loop" to="r1b-done" hide="r1b-done+0.3" />
    {/* Over the empty lower rows of pane C while the loop runs; the scoreboard takes that corner after it. */}
    <Between from="r1b-loop+0.4" to="r1b-done-0.2">
      <ArchPip
        title="Every tick"
        corner="bottom-right"
        steps={[
          { id: 'clock', label: 'read its clock', at: 'r1b-loop+1' },
          { id: 'lower', label: 'spent: lower to 5', at: 'r1b-loop+2' },
          { id: 'restore', label: 'new window: 30', at: 'r1b-loop+3' },
        ]}
      />
    </Between>
    <SweepAt at="r1b-done" line="r1b-line" tone={color.pass} hold={2.6} />
    <TakeScoreboard cells={CELLS} from="r1b-done" />
  </DemoTake>
);

/** Paragraph 4: the status, then the window stretched to one second with the flips live in pane C. */
export const Window: React.FC = () => (
  <DemoTake scene="window">
    <Camera
      zooms={[
        { at: 'status', scale: 1.8, hold: 3.2 },
        { at: 'slow-create', scale: 1.8, hold: 2.6 },
        { at: 'slow-flip', scale: 1.6, hold: 6 },
      ]}
    />
    <SpeedBadge pos={BADGE_POS} />
    <Callout at="status-dem" side="bottom" text="lowered, not stopped" hold={2.6} />
    <Callout at="slow-create" side="bottom" text="window stretched to 1 s" hold={2.4} />
    <FlipStrip from="slow-flip" to="kill9" left={420} top={600} width={1080} />
  </DemoTake>
);

/** Paragraph 6: the guard is killed while the program is lowered; the journal restores the threads. */
export const Kill: React.FC = () => (
  <DemoTake scene="kill">
    <Camera
      zooms={[
        // one hold on pane C from the moment it stays at 5f until it is back at 30f, about 7 s of film
        { at: 'stuck', box: PANE_C_LINE, scale: 1.6, hold: 7.2 },
        { at: 'no-group', scale: 1.7, hold: 2.6 },
      ]}
    />
    <SpeedBadge pos={BADGE_POS} />
    <Callout at="stuck" box={PANE_C_LINE} side="top" text="stuck at background priority" tone={color.fail} hold={2.6} />
    <Callout at="restored" box={PANE_C_LINE} side="top" text="journal restores them" tone={color.pass} hold={2.4} />
    <Callout at="no-group" side="bottom" text="group must be recreated" hold={2.6} />
    <TakeScoreboard cells={CELLS} from={0} to="no-group-0.3" />
  </DemoTake>
);

/** Paragraph 7: the flood. A program that sends its work to a shared server. */
export const Flood: React.FC = () => (
  <DemoTake scene="flood">
    <Camera
      zooms={[
        { at: 'flood-file', scale: 1.8, hold: 3 },
        { at: 'r2-done', box: box('r2-line'), scale: 1.7, hold: 2.8 },
      ]}
    />
    <SpeedBadge pos={BADGE_POS} />
    <Callout at="flood-file" side="bottom" text="work sent to a server" hold={2.8} />
    <Timer from="r2-loop" to="r2-done" hide="r2-done+0.3" />
    <SweepAt at="r2-done" line="r2-line" tone={color.fail} hold={2.6} />
    <TakeScoreboard cells={CELLS} from="r2-loop" />
  </DemoTake>
);

/** Paragraph 8: the waiting senders are lowered too. */
export const Senders: React.FC = () => (
  <DemoTake scene="senders">
    <Camera
      zooms={[
        { at: 'senders', scale: 1.8, hold: 2.8 },
        { at: 'r2b-done', box: box('r2b-line'), scale: 1.7, hold: 2.8 },
      ]}
    />
    <SpeedBadge pos={BADGE_POS} />
    <SweepAt at="senders" line="senders" tone={color.accent} hold={2.6} />
    <Callout at="senders+0.4" side="bottom" box={box('senders')} text="lower the senders too" hold={2.4} />
    <Timer from="r2b-loop" to="r2b-done" hide="r2b-done+0.3" />
    <SweepAt at="r2b-done" line="r2b-line" tone={color.pass} hold={2.6} />
    <TakeScoreboard cells={CELLS} from={0} />
  </DemoTake>
);
