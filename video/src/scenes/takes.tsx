// The six scenes on the take (doc 15, section 2.3: paragraphs 2, 3, 4, 6, 7 and 8). footage/EDL.json says which
// stretch of the take each one shows and scripts/take.mjs fits it to the voice; everything here is placed by take
// time or mark, so it stays on its moment. Boxes come from the marks (take/demo.sh); a terminal row is 48 take
// px and a character 22. The panes: A, the control loop, across the top (rows 0 to 9); B, the operator, lower
// left; C, the neighbour's busy threads and their priority now, lower right.
// Numbers on screen are the take's own: the scoreboard reads the missed counts at the marks (takeParts.tsx).
// Budgetd's one annotation is the row sweep with a flush-right tag (Sweep in takeParts.tsx).
import React from 'react';
import { captions } from '../data';
import { ArchPip, Camera, DemoTake, LatencyTimer, SpeedBadge } from '../kit/demo';
import { color } from '../kit/theme';
import { BADGE_POS, Between, FlipStrip, PaneDim, paneOf, Sweep, TakeChip, TakeScoreboard, TIMER_POS, mark } from './takeParts';

type Box = [number, number, number, number];
const box = (id: string): Box | undefined => mark(id)?.box;
/** A mark's box widened to start at its pane's column 0: what a left-anchored zoom keeps at the left edge. */
const row = (id: string): Box | undefined => {
  const b = box(id);
  if (!b) return undefined;
  const x0 = paneOf(b[0] + 1, b[1] + 1)[0] + 24;
  return [x0, b[1], b[0] + b[2] - x0, b[3]];
};
/** A sweep over a mark's line (or over `on`), or nothing before a take exists. */
const SweepAt: React.FC<{ at: string; line?: string; on?: Box; tone?: string; hold?: number; text?: string }> = ({ at, line, on, tone = color.accent, hold, text }) => {
  const b = on ?? box(line ?? at);
  return b ? <Sweep at={at} box={b} tone={tone} hold={hold} text={text} /> : null;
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
// tall to zoom on or to sweep.
const PANE_C_LINE: Box = [1630, 648, 600, 48];
// The output row of "ls /dev/budget" (the no-group mark boxes the command and that row).
const NO_GROUP_ROW: Box = [24, 1416, 240, 48];
const Timer: React.FC<{ from: string; to: string; hide: string }> = ({ from, to, hide }) => <LatencyTimer from={from} to={to} hide={hide} label="Real time" pos={TIMER_POS} />;

// Zooms on panes A and B are anchored at column 0, so the start of a line stays on screen and its tail is
// cropped. Pane C is the right edge of the take, so its zooms sit at the right; PaneDim dims the pane beside.

/** Paragraph 2: the task alone, then beside eight busy threads. */
export const Neighbour: React.FC = () => (
  <DemoTake scene="neighbour">
    <Camera
      zooms={[
        { at: 'base-done', box: row('base-done'), anchor: 'left', scale: 1.7, hold: 2.6 },
        { at: 'hog-prio', box: PANE_C_LINE, scale: 1.6, hold: 2.6 },
        { at: 'r1-done', box: row('r1-line'), anchor: 'left', scale: 1.7, hold: 2.8 },
      ]}
    />
    <PaneDim />
    <SpeedBadge pos={BADGE_POS} />
    <TakeChip at={0} dur={4.4} text={captions.target} />
    <SweepAt at="hog-prio" on={PANE_C_LINE} text="eight threads at 30" hold={2.4} />
    <Timer from="r1-loop" to="r1-done" hide="r1-done+0.3" />
    <SweepAt at="r1-done" line="r1-line" tone={color.fail} hold={2.6} />
    <TakeScoreboard cells={CELLS} from="r1-done" />
  </DemoTake>
);

/** Paragraph 3: the cap. Two milliseconds in every ten; the task misses nothing. */
export const Cap: React.FC = () => (
  <DemoTake scene="cap">
    <Camera
      zooms={[
        { at: 'cap-create', box: row('cap-create'), anchor: 'left', scale: 1.8, hold: 2.8 },
        { at: 'cap-run+1.2', box: PANE_C_LINE, scale: 1.6, hold: 2.5 },
        { at: 'r1b-done', box: row('r1b-line'), anchor: 'left', scale: 1.7, hold: 2.6 },
      ]}
    />
    <PaneDim />
    <SpeedBadge pos={BADGE_POS} />
    <SweepAt at="cap-create" text="2 ms in every 10" hold={2.6} />
    <SweepAt at="cap-run+1.2" on={PANE_C_LINE} text="lowered to 5" hold={2.2} />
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
        { at: 'status', box: row('status'), anchor: 'left', scale: 1.8, hold: 3.2 },
        { at: 'slow-create', box: row('slow-create'), anchor: 'left', scale: 1.8, hold: 2.6 },
        { at: 'slow-flip', box: PANE_C_LINE, scale: 1.6, hold: 6 },
      ]}
    />
    <PaneDim />
    <SpeedBadge pos={BADGE_POS} />
    <SweepAt at="status-dem" text="lowered, not stopped" hold={2.6} />
    <SweepAt at="slow-create" text="window stretched to 1 s" hold={2.4} />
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
        { at: 'no-group', box: NO_GROUP_ROW, anchor: 'left', scale: 1.7, hold: 2.6 },
      ]}
    />
    <PaneDim />
    <SpeedBadge pos={BADGE_POS} />
    <SweepAt at="stuck" on={PANE_C_LINE} tone={color.fail} text="stuck at background priority" hold={2.6} />
    <SweepAt at="restored" on={PANE_C_LINE} tone={color.pass} text="journal restores them" hold={2.4} />
    <SweepAt at="no-group" on={NO_GROUP_ROW} text="group must be recreated" hold={2.6} />
    <TakeScoreboard cells={CELLS} from={0} to="no-group-0.3" />
  </DemoTake>
);

/** Paragraph 7: the flood. A program that sends its work to a shared server. */
export const Flood: React.FC = () => (
  <DemoTake scene="flood">
    <Camera
      zooms={[
        { at: 'flood-file', box: row('flood-file'), anchor: 'left', scale: 1.8, hold: 3 },
        { at: 'r2-done', box: row('r2-line'), anchor: 'left', scale: 1.7, hold: 2.8 },
      ]}
    />
    <PaneDim />
    <SpeedBadge pos={BADGE_POS} />
    <SweepAt at="flood-file" text="work sent to a server" hold={2.8} />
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
        { at: 'senders', box: row('senders'), anchor: 'left', scale: 1.8, hold: 2.8 },
        { at: 'r2b-done', box: row('r2b-line'), anchor: 'left', scale: 1.7, hold: 2.8 },
      ]}
    />
    <PaneDim />
    <SpeedBadge pos={BADGE_POS} />
    <SweepAt at="senders" text="senders lowered" hold={2.6} />
    <Timer from="r2b-loop" to="r2b-done" hide="r2b-done+0.3" />
    <SweepAt at="r2b-done" line="r2b-line" tone={color.pass} hold={2.6} />
    <TakeScoreboard cells={CELLS} from={0} />
  </DemoTake>
);
