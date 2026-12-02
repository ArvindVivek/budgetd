// Everything entry-specific that is not picture: the timeline, the narration and every number on screen.
// Each number names the file it came from (paths are relative to the repo root). All of them are the final
// quiet-machine run of 2026-12-01 in evidence/final/ unless a line says otherwise.
import clipsJson from './generated/clips.json';
import type { ClipData } from './kit/Terminal';
import { withVoice, type SceneSpec } from './kit/timing';
import voiceTiming from './voice-timing.json';

export const clips = clipsJson as unknown as Record<'hog' | 'cap' | 'flood' | 'restore' | 'status', ClipData>;

export const product = {
  name: 'budgetd',
  tagline: 'A CPU budget for programs that will not agree to one.',
  target: '8.0 · QEMU guest',
  repo: 'github.com/ArvindVivek/budgetd',
  license: 'Apache-2.0',
  category: 'Low-level Software',
  event: 'QNX Global Hackathon 2026',
};

// Scene times and words are copied from docs/voiceover-script.md. To re-time a scene, change its start and
// end here (and the scenes after it); cues inside a scene follow the words automatically.
const baseScenes: SceneSpec[] = [
  {
    id: "problem",
    label: "The problem",
    start: 0,
    end: 35,
    narration:
      "On a packaging line, a robot arm is steered by a control task that must run once every ten milliseconds, and for months it does so without a late cycle. Then a vision package, supplied by another company as a binary, is installed on the same controller. During the first busy shift its image search consumes every processor cycle it can obtain, and the arm begins to hesitate. QNX 7 could confine a program to a fixed share of the processor with adaptive partitioning; QNX 8.0 removed that facility, and the controls that remain affect only threads that agree to be limited. This package will not agree.",
  },
  {
    id: "live",
    label: "Live on QNX 8.0",
    start: 35,
    end: 75,
    narration:
      "Budgetd restores the guarantee from the outside. The control task runs every ten milliseconds without difficulty; when eight busy threads start beside it, it misses 2909 of its 3000 deadlines. An operator then grants that program two milliseconds of processor time in every ten. Budgetd reads that program's processor clock on every tick, and once the allowance is spent it lowers every thread of the program to a background priority until the next window begins.",
  },
  {
    id: "result",
    label: "The result",
    start: 75,
    end: 120,
    narration:
      "With the cap in place, the task ran sixty thousand times without missing a deadline, and its longest delay in starting was 1.4 milliseconds. The hardest case is a program that does little itself and asks a shared server to work for it. Limiting the program does not help, and neither does limiting the server, because each message raises the server to the priority of its sender. Lowering the waiting senders removes the problem: the task then missed none of twelve thousand deadlines. A journal restores every lowered thread if Budgetd is killed mid-test.",
  },
  {
    id: "qnx",
    label: "What is specific to QNX",
    start: 120,
    end: 145,
    narration:
      "None of this needs a kernel module or a change to the program. Budgetd relies on three interfaces that QNX already provides: the clock of another process, the setting of thread priorities from outside, and notification when processes start and end. The first design used a kernel timer on that clock, but QNX can fire it 2.58 milliseconds late, so Budgetd now reads the clock on every tick.",
  },
  {
    id: "numbers",
    label: "The measured numbers",
    start: 145,
    end: 175,
    narration:
      "These figures come from a virtual machine, QEMU with KVM inside Windows 11, with no other guest running. Budgetd used 1.4 percent of one processor for a single group and 4.75 percent for sixteen. Of ten programs written by an AI model, none succeeded, and neither did any of ten random programs. Late releases examined in the kernel's trace came from the host's timer delivery or the guest's network stack, not from Budgetd.",
  },
];

// With a recording (npm run voice), every scene's start and end follow its real voice: see video/README.md.
export const scenes: SceneSpec[] = withVoice(baseScenes, voiceTiming as never);

export const scene = (id: string): SceneSpec => {
  const s = scenes.find((x) => x.id === id);
  if (!s) throw new Error(`no scene "${id}"`);
  return s;
};

/** How long the end card holds at the end of the last scene, in seconds (the scene length follows the voice). */
export const END_CARD_HOLD = 6;

// ---- numbers -----------------------------------------------------------------------------------
export const numbers = {
  note: 'final quiet-machine run, 2026-12-01, evidence/final/',
  loop: { periodMs: 10, source: 'docs/design.md section 5.3, target/tools/loop.c' },
  // evidence/final/summary.csv, row S1: the loop next to eight unlimited busy threads
  hog: { releases: 3000, missed: 2909, source: 'evidence/final/summary.csv, row S1' },
  // row S2: the same neighbour limited to 2 ms in every 10
  cap: { releases: 60000, missed: 0, maxDelayNs: 1391582, maxDelayMs: 1.39, budgetMs: 2, windowMs: 10, source: 'evidence/final/summary.csv, row S2' },
  // the formula printed by `budget bound` in clips/cap.cast; the largest term J0 is row S0 (max_delay_ns 4538477)
  bound: {
    j0Ms: 4.54,
    j0Source: 'evidence/final/summary.csv, row S0: the loop alone, no budgetd, 60,000 releases',
    leakMs: 3.5,
    leaks: 3, // wakeup bound B = J0 + (ceil(x/W) + 1) * L = 4.539 + 3 x 3.5 = 15.039 ms
    eMs: 1.0,
    totalMs: 16.039,
    deadlineMs: 10,
    commit: '8751de4',
    source: 'clips/cap.cast (budget bound), docs/design.md',
  },
  attack: {
    releases: 12000,
    rows: [
      { id: 'S11a', label: 'limit the program', missed: 11908 },
      { id: 'S11b', label: 'limit the server too', missed: 11908 },
      { id: 'S11c', label: 'lower the senders', missed: 0 },
    ],
    source: 'evidence/final/summary.csv, rows S11a, S11b, S11c',
  },
  restore: { before: 3, afterKill: 3, restored: 3, afterRestart: 0, source: 'evidence/final/S8/verdict.txt, clips/restore.cast' },
  timer: { lateMs: 2.58, source: 'evidence/day1/p4_timergrid.txt (PROBE D4, method=process_timer, budget_us=2000, max_ns=2577656)', tickMs: 1.0, reactionCapMs: 0.5 },
  cpu: {
    one: { percent: 1.4, source: 'evidence/final/summary.csv, row S9/1 (budgetd_cpu_percent 1.40)' },
    sixteen: { percent: 4.75, source: 'evidence/final/summary.csv, row S9/16 (budgetd_cpu_percent 4.75)' },
  },
  judged: {
    model: { programs: 10, breaches: 0, source: 'evidence/final/model.csv (column breach)' },
    random: { programs: 10, breaches: 0, source: 'evidence/final/random.csv (column breach)' },
  },
  trace: { late: 3, releases: 112528, runs: 20, aloneRuns: 6, source: 'evidence/defects/residual_after_hold.txt' },
  otherGuests: { value: 0, source: 'evidence/final/host.txt' },
};

export const targetCaption = 'QNX 8.0 in a QEMU/KVM virtual machine, not device hardware';
