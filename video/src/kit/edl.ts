// The edit decision list (EDL) for a film built on one continuous real recording of the app (the "take").
// footage/EDL.json maps each demo scene (its id in src/data.ts, "demo") to stretches of the take; fitSegments decides
// how fast each stretch plays so the footage fills the narrated scene exactly.
// From hackathon-kit/templates/video/motion/src/edl.ts, plus Replug additions: a mark may carry a `value` read
// from the screen (a log timestamp), a time may be a mark plus an offset ("result1+4"), and a segment may be
// `fixed` (always 1.0x, never cut or sped up; `until` and `since` say how far it may run on or start earlier).
// Pure, erasable TypeScript (no enums,
// namespaces or parameter properties): the tests run it directly in Node, scripts/take.mjs transpiles it with
// the TypeScript compiler (any Node 20+), and Remotion bundles it for the scenes.

export type TakeEvent =
  | { t: number; kind: "move"; x: number; y: number } // pointer position, take pixels, throttled to ~30/s
  | { t: number; kind: "click"; x: number; y: number }
  | { t: number; kind: "key"; x: number; y: number; w: number; h: number } // typing into the focused field (its box)
  | { t: number; kind: "mark"; id: string; label?: string; box?: [number, number, number, number]; value?: string }; // named moment; value: text read from the screen at the mark

/** footage/take.events.json. t is seconds from the first frame of take.mp4; coordinates are take-video pixels. */
export type TakeEvents = { take: "take.mp4"; width: number; height: number; seconds: number; events: TakeEvent[] };

/**
 * fixed: the stretch plays at exactly 1.0x whatever the scene length (no speed-up, no slow-down, no badge).
 * until: with fixed, the stretch may run on past `to` (at 1.0x) up to this time to fill a longer scene.
 * since: with fixed, the stretch may start before `from` (at 1.0x), back to this time, when `until` is used up.
 * freeze: hold the stretch's last frame for this many seconds (at most MAX_FREEZE, 12 frames) before the next
 *   stretch: a beat on the frame where the result appears. It counts as fixed time, and becomes a piece with
 *   rate 0 (takeFrom = takeTo).
 */
export type Segment = { from: number | string; to: number | string; kind: "action" | "wait"; audio?: boolean; fixed?: boolean; until?: number | string; since?: number | string; freeze?: number };
/** footage/EDL.json, written by hand after recording. Key = scene id as in src/data.ts ("demo"). */
export type Edl = { scenes: Record<string, Segment[]> };

/** One stretch of the take placed in the scene. All times in seconds. rate 0: a freeze on takeFrom (= takeTo). */
export type Piece = { takeFrom: number; takeTo: number; rate: number; sceneFrom: number; sceneTo: number; kind: "action" | "wait"; audio: boolean };
export type Fit = { pieces: Piece[]; holdSeconds: number; ok: boolean; problem?: string };

// Tuning. Each limit is where the footage stops looking honest or natural.
export const MAX_ACTION_RATE = 1.15; // a click or typing sped up more than 15% looks fake
export const MIN_ACTION_RATE = 0.9; // slowed more than 10% the cursor looks sluggish
export const MAX_WAIT_RATE = 12; // waiting (a spinner, a model thinking) may be squeezed hard, but past 12x it flickers
export const MAX_HOLD = 1.5; // a freeze on the last frame longer than this reads as a stalled video
export const MAX_FREEZE = 0.4; // a beat inside the footage: 12 frames at 30 fps

/** A take time in seconds, or the time of a named mark from take.events.json, optionally offset in seconds ("result1+4", "ready2-0.5"). */
export function resolveTime(v: number | string, events: TakeEvents): number {
  if (typeof v === "number") return v;
  const o = /^(.*?)([+-]\d+(?:\.\d+)?)$/.exec(v);
  const id = o ? o[1] : v;
  const m = events.events.find((e) => e.kind === "mark" && e.id === id);
  if (!m) {
    const known = events.events.flatMap((e) => (e.kind === "mark" ? [e.id] : []));
    throw new Error(`unknown mark "${id}" (take.events.json has: ${known.length ? known.join(", ") : "no marks"})`);
  }
  return Math.min(events.seconds, Math.max(0, m.t + (o ? Number(o[2]) : 0)));
}

const r3 = (n: number) => Math.round(n * 1000) / 1000;

/**
 * Fits a scene's EDL segments to its narrated length. In order:
 *  1. actions play at 1x;
 *  2. if the actions alone overflow the scene, they speed up to at most 1.15x (and no wait fits then);
 *  3. waits absorb the remaining time (never below 1x, never above 12x);
 *  4. if the footage is still short with waits at 1x, actions slow to no less than 0.9x;
 *  5. any time left is a freeze on the last frame (holdSeconds), at most 1.5 s.
 * Fixed segments are taken out first: they play at 1.0x, and when the scene is longer than all the footage at
 * 1x they run on toward their `until` (last segment first), then start earlier toward their `since` (first
 * segment first), before any other rule applies.
 * `id` only names the scene in problem messages.
 */
export function fitSegments(segs: Segment[], sceneSeconds: number, events: TakeEvents, id = "this scene"): Fit {
  const bad = (problem: string): Fit => ({ pieces: [], holdSeconds: 0, ok: false, problem });
  if (segs.length === 0) return bad(`scene ${id} has no EDL segments`);
  const spans: { from: number; to: number; kind: "action" | "wait"; audio: boolean; fixed: boolean; until: number; since: number; freeze: number }[] = [];
  for (const s of segs) {
    let from: number;
    let to: number;
    let until: number;
    let since: number;
    try {
      from = resolveTime(s.from, events);
      to = resolveTime(s.to, events);
      until = s.until === undefined ? to : resolveTime(s.until, events);
      since = s.since === undefined ? from : resolveTime(s.since, events);
    } catch (e) {
      return bad(`scene ${id}: ${(e as Error).message}`);
    }
    if (!(to > from)) return bad(`scene ${id}: segment ${JSON.stringify(s.from)} to ${JSON.stringify(s.to)} does not move forward (${from} s to ${to} s)`);
    if (from < 0 || to > events.seconds + 0.05) return bad(`scene ${id}: segment ${from} s to ${to} s is outside the ${events.seconds.toFixed(2)} s take`);
    if (s.until !== undefined && !s.fixed) return bad(`scene ${id}: "until" needs "fixed"`);
    if (until < to) return bad(`scene ${id}: segment until ${until} s is before its end ${to} s`);
    if (s.since !== undefined && !s.fixed) return bad(`scene ${id}: "since" needs "fixed"`);
    if (since > from) return bad(`scene ${id}: segment since ${since} s is after its start ${from} s`);
    const fz = s.freeze ?? 0;
    if (!(fz >= 0 && fz <= MAX_FREEZE + 1e-9)) return bad(`scene ${id}: a freeze of ${fz} s is outside 0 to ${MAX_FREEZE} s (12 frames)`);
    if (fz > 0 && s.until !== undefined) return bad(`scene ${id}: a segment with a freeze cannot have "until" (the frozen frame would move)`);
    const end = Math.min(to, events.seconds);
    spans.push({ from, to: end, kind: s.kind, audio: s.audio === true, fixed: s.fixed === true, until: Math.max(end, Math.min(until, events.seconds)), since: Math.max(0, since), freeze: fz });
  }
  const Z = spans.reduce((a, s) => a + s.freeze, 0); // freezes: fixed time with no footage
  const S = sceneSeconds - Z;
  const flex = spans.filter((s) => !s.fixed);
  const F0 = spans.filter((s) => s.fixed).reduce((a, s) => a + s.to - s.from, 0);
  const A = flex.filter((s) => s.kind === "action").reduce((a, s) => a + s.to - s.from, 0);
  const W = flex.filter((s) => s.kind === "wait").reduce((a, s) => a + s.to - s.from, 0);
  if (F0 > S + 1e-6) return bad(`scene ${id} has ${(F0 - S).toFixed(1)} s more fixed (1.0x) footage than its length: lengthen the paragraph or cut the EDL`);
  // Fixed stretches run on toward `until` to take up slack before anything else is slowed or frozen.
  let slack = S - F0 - A - W;
  for (let i = spans.length - 1; i >= 0 && slack > 0; i--) {
    const sp = spans[i];
    if (!sp.fixed) continue;
    const more = Math.min(slack, sp.until - sp.to);
    sp.to += more;
    slack -= more;
  }
  for (let i = 0; i < spans.length && slack > 0; i++) {
    const sp = spans[i];
    if (!sp.fixed) continue;
    const more = Math.min(slack, sp.from - sp.since);
    sp.from -= more;
    slack -= more;
  }
  const F = spans.filter((s) => s.fixed).reduce((a, s) => a + s.to - s.from, 0);
  const SF = S - F; // what the flexible stretches must fill

  let actionRate = 1;
  let waitRate = 1;
  let hold = 0;
  if (flex.length === 0) {
    hold = Math.max(0, SF);
    if (hold < 1e-6) hold = 0;
    if (hold > MAX_HOLD) return { ...bad(`scene ${id} is ${hold.toFixed(1)} s longer than its fixed footage: move its "until" later or its "since" earlier, or shorten the paragraph`), holdSeconds: r3(hold) };
  } else if (A > SF) {
    // Rule 2: the actions alone overflow the scene.
    actionRate = SF > 0 ? A / SF : Infinity;
    if (!(actionRate <= MAX_ACTION_RATE))
      return bad(`scene ${id} has ${(A / MAX_ACTION_RATE - SF).toFixed(1)} s too much action footage even at ${MAX_ACTION_RATE}x: cut take time from the EDL or lengthen the paragraph`);
    if (W > 0) return bad(`scene ${id}: the actions fill the whole scene, so its waits would need more than ${MAX_WAIT_RATE}x: cut the waits or lengthen the paragraph`);
  } else if (A + W > SF) {
    // Rule 3: actions at 1x, the waits absorb what is left.
    waitRate = W / (SF - A);
    if (!(waitRate <= MAX_WAIT_RATE))
      return bad(`scene ${id}: its waits would play at ${Number.isFinite(waitRate) ? waitRate.toFixed(1) : "unlimited"}x, over the ${MAX_WAIT_RATE}x limit: cut wait time from the EDL or lengthen the paragraph`);
  } else {
    // Rule 4 and 5: the footage at 1x is shorter than the scene.
    if (A > 0) actionRate = Math.max(MIN_ACTION_RATE, A / (SF - W));
    hold = Math.max(0, SF - W - A / actionRate);
    if (hold < 1e-6) hold = 0;
    if (hold > MAX_HOLD)
      return { ...bad(`scene ${id} is ${hold.toFixed(1)} s longer than its footage: add take time to EDL or shorten the paragraph`), holdSeconds: r3(hold) };
  }

  const pieces: Piece[] = [];
  let t = 0;
  for (const s of spans) {
    const rate = s.fixed ? 1 : s.kind === "action" ? actionRate : waitRate;
    const d = (s.to - s.from) / rate;
    pieces.push({ takeFrom: r3(s.from), takeTo: r3(s.to), rate: r3(rate), sceneFrom: r3(t), sceneTo: r3(t + d), kind: s.kind, audio: s.audio });
    t += d;
    if (s.freeze > 0) {
      pieces.push({ takeFrom: r3(s.to), takeTo: r3(s.to), rate: 0, sceneFrom: r3(t), sceneTo: r3(t + s.freeze), kind: s.kind, audio: false });
      t += s.freeze;
    }
  }
  // Snap the last piece so the pieces cover [0, scene - hold] exactly despite rounding.
  pieces[pieces.length - 1].sceneTo = r3(sceneSeconds - hold);
  return { pieces, holdSeconds: r3(hold), ok: true };
}
