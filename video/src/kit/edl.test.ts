// Pins each fitting rule of edl.ts. Run: npm test (node --test; on Node older than 22.18 the script passes
// --experimental-strip-types so Node strips the types itself).
import { test } from "node:test";
import assert from "node:assert/strict";
import { fitSegments, resolveTime } from "./edl.ts";
import type { Piece, Segment, TakeEvents } from "./edl.ts";

const take: TakeEvents = {
  take: "take.mp4",
  width: 2880,
  height: 1800,
  seconds: 120,
  events: [
    { t: 3.5, kind: "mark", id: "ai-start", label: "Ask" },
    { t: 9.25, kind: "mark", id: "ai-done", box: [10, 20, 300, 100] },
    { t: 4, kind: "click", x: 100, y: 200 },
  ],
};
const A = (from: number | string, to: number | string): Segment => ({ from, to, kind: "action" });
const Wt = (from: number | string, to: number | string): Segment => ({ from, to, kind: "wait" });
const close = (a: number, b: number, eps = 0.002) => assert.ok(Math.abs(a - b) <= eps, `${a} is not ${b}`);

function contiguous(pieces: Piece[], end: number) {
  close(pieces[0].sceneFrom, 0);
  for (let i = 1; i < pieces.length; i++) close(pieces[i].sceneFrom, pieces[i - 1].sceneTo);
  close(pieces[pieces.length - 1].sceneTo, end);
}

test("actions and waits that fit exactly play at 1x", () => {
  const f = fitSegments([A(0, 4), Wt(4, 7), A(7, 10)], 10, take);
  assert.equal(f.ok, true);
  assert.deepEqual(f.pieces.map((p) => p.rate), [1, 1, 1]);
  assert.equal(f.holdSeconds, 0);
  contiguous(f.pieces, 10);
});

test("waits are squeezed to fill the time the actions leave", () => {
  const f = fitSegments([A(0, 4), Wt(4, 34), A(34, 37)], 10, take);
  assert.equal(f.ok, true);
  assert.equal(f.pieces[0].rate, 1);
  assert.equal(f.pieces[2].rate, 1);
  close(f.pieces[1].rate, 10); // 30 s of waiting in the 3 s left
  contiguous(f.pieces, 10);
});

test("actions over the scene speed up, but never past 1.15x", () => {
  const ok = fitSegments([A(0, 11)], 10, take);
  assert.equal(ok.ok, true);
  close(ok.pieces[0].rate, 1.1);
  contiguous(ok.pieces, 10);
  const over = fitSegments([A(0, 13)], 10, take, "p2");
  assert.equal(over.ok, false);
  assert.match(over.problem!, /p2 has 1\.3 s too much action footage/);
});

test("waits that would need more than 12x fail", () => {
  const f = fitSegments([A(0, 8), Wt(8, 40)], 10, take, "p4");
  assert.equal(f.ok, false);
  assert.match(f.problem!, /12x/);
});

test("short footage slows the actions, but not below 0.9x", () => {
  const f = fitSegments([A(0, 9), Wt(9, 10)], 10.5, take);
  assert.equal(f.ok, true);
  close(f.pieces[0].rate, 9 / 9.5);
  assert.equal(f.pieces[1].rate, 1);
  assert.equal(f.holdSeconds, 0);
  contiguous(f.pieces, 10.5);
});

test("time left after the 0.9x slow-down becomes a hold on the last frame", () => {
  const f = fitSegments([A(0, 9)], 11, take);
  assert.equal(f.ok, true);
  close(f.pieces[0].rate, 0.9);
  close(f.holdSeconds, 1);
  contiguous(f.pieces, 10);
});

test("a hold over 1.5 s fails with the fix in the message", () => {
  const f = fitSegments([A(0, 5)], 10, take, "p3");
  assert.equal(f.ok, false);
  assert.equal(f.problem, "scene p3 is 4.4 s longer than its footage: add take time to EDL or shorten the paragraph");
});

test("mark ids resolve to their take times", () => {
  assert.equal(resolveTime("ai-done", take), 9.25);
  assert.equal(resolveTime(2.5, take), 2.5);
  const f = fitSegments([A(0, "ai-start"), Wt("ai-start", "ai-done")], 3.5 + 1, take);
  assert.equal(f.ok, true);
  assert.equal(f.pieces[1].takeFrom, 3.5);
  assert.equal(f.pieces[1].takeTo, 9.25);
  close(f.pieces[1].rate, 5.75);
});

test("a mark id may carry an offset in seconds, kept inside the take", () => {
  assert.equal(resolveTime("ai-done+4", take), 13.25);
  assert.equal(resolveTime("ai-start-0.5", take), 3);
  assert.equal(resolveTime("ai-start-10", take), 0);
  assert.equal(resolveTime("ai-done+200", take), 120);
  assert.throws(() => resolveTime("nope+1", take), /unknown mark "nope"/);
});

test("an unknown mark id throws a clear error", () => {
  assert.throws(() => resolveTime("nope", take), /unknown mark "nope".*ai-start, ai-done/);
  const f = fitSegments([A(0, "nope")], 5, take, "p2");
  assert.equal(f.ok, false);
  assert.match(f.problem!, /scene p2: unknown mark "nope"/);
});

test("a fixed segment never speeds up: too little room fails", () => {
  const f = fitSegments([{ from: 0, to: 10, kind: "action", fixed: true }], 9, take, "p5");
  assert.equal(f.ok, false);
  assert.match(f.problem!, /scene p5 has 1.0 s more fixed \(1.0x\) footage/);
});

test("a fixed segment runs on toward until before anything slows or holds", () => {
  const f = fitSegments([A(0, 2), { from: 2, to: 10, kind: "action", fixed: true, until: 14 }], 13, take);
  assert.equal(f.ok, true);
  close(f.pieces[0].rate, 1);
  close(f.pieces[1].rate, 1);
  close(f.pieces[1].takeTo, 13);
  close(f.holdSeconds, 0);
  contiguous(f.pieces, 13);
});

test("past until, a fixed-only scene holds up to 1.5 s", () => {
  const f = fitSegments([{ from: 2, to: 10, kind: "action", fixed: true, until: 11 }], 10, take);
  assert.equal(f.ok, true);
  close(f.pieces[0].takeTo, 11);
  close(f.holdSeconds, 1);
  const g = fitSegments([{ from: 2, to: 10, kind: "action", fixed: true, until: 11 }], 12, take, "p3");
  assert.equal(g.ok, false);
  assert.match(g.problem!, /scene p3 is 3.0 s longer than its fixed footage/);
});

test("with fixed footage the flexible stretches still obey their limits", () => {
  const f = fitSegments([Wt(0, 24), { from: 24, to: 30, kind: "action", fixed: true }], 10, take);
  assert.equal(f.ok, true);
  close(f.pieces[0].rate, 6);
  close(f.pieces[1].rate, 1);
  const g = fitSegments([A(0, 4), { from: 4, to: 10, kind: "action", fixed: true }], 9, take, "p7");
  assert.equal(g.ok, false);
  assert.match(g.problem!, /scene p7 has .* too much action footage/);
});

test("a mark may carry a value read from the screen", () => {
  const ev: TakeEvents = { ...take, events: [{ t: 1, kind: "mark", id: "job1", value: "11:40:59.671" }] };
  assert.equal(resolveTime("job1", ev), 1);
});

test("a fixed segment starts earlier toward since once until is used up", () => {
  const f = fitSegments([{ from: 5, to: 10, kind: "action", fixed: true, until: 11, since: 2 }], 8, take);
  assert.equal(f.ok, true);
  close(f.pieces[0].takeFrom, 3);
  close(f.pieces[0].takeTo, 11);
  close(f.pieces[0].rate, 1);
  close(f.holdSeconds, 0);
  const g = fitSegments([{ from: 5, to: 10, kind: "action", since: 2 }], 8, take, "p5");
  assert.equal(g.ok, false);
  assert.match(g.problem!, /"since" needs "fixed"/);
});

test("a freeze holds a stretch's last frame as a rate-0 piece and counts as fixed time", () => {
  const f = fitSegments([{ from: 2, to: 10, kind: "action", fixed: true, freeze: 0.333 }, { from: 10, to: 14, kind: "action", fixed: true, until: 20 }], 13, take);
  assert.equal(f.ok, true);
  assert.equal(f.pieces.length, 3);
  assert.deepEqual([f.pieces[1].takeFrom, f.pieces[1].takeTo, f.pieces[1].rate], [10, 10, 0]);
  close(f.pieces[1].sceneTo - f.pieces[1].sceneFrom, 0.333);
  close(f.pieces[2].takeTo, 14 + (13 - 0.333 - 12)); // the second stretch runs on by what is left
  contiguous(f.pieces, 13);
});

test("a freeze over 12 frames, or with until, fails", () => {
  const f = fitSegments([{ from: 2, to: 10, kind: "action", fixed: true, freeze: 0.5 }], 8.5, take, "p3");
  assert.equal(f.ok, false);
  assert.match(f.problem!, /scene p3: a freeze of 0.5 s is outside/);
  const g = fitSegments([{ from: 2, to: 10, kind: "action", fixed: true, until: 12, freeze: 0.3 }], 8.3, take, "p3");
  assert.equal(g.ok, false);
  assert.match(g.problem!, /cannot have "until"/);
});
