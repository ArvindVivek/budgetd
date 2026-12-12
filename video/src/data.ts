// Everything entry-specific that is not picture: the timeline, the narration and every number on screen.
// The film is "Three attacks" (qnx-hackathon docs/15-demo-take-films.md, section 2): ten paragraphs, six of them
// on the recorded take (footage/take.mp4, fitted by footage/EDL.json). Numbers shown over the take are the
// take's own (values read at its marks, footage/take.events.json); the evidence numbers below appear only in
// the graphic scenes. Each evidence number names the file it came from (paths from the repo root); all of them
// are the final quiet-machine run of 2026-12-01 in evidence/final/ unless a line says otherwise.
import { withVoice, type SceneSpec } from './kit/timing';
import voiceTiming from './voice-timing.json';

export const product = {
  name: 'budgetd',
  tagline: 'A CPU budget for programs that will not agree to one.',
  target: '8.0 · QEMU guest',
  repo: 'github.com/ArvindVivek/budgetd',
  license: 'Apache-2.0',
  category: 'Low-level Software',
  event: 'QNX Global Hackathon 2026',
};

/** Required on-screen text (doc 15, section 6.8): the disclosure chip. */
export const captions = {
  target: 'QNX 8.0 in a QEMU/KVM virtual machine, not device hardware',
};
export const targetCaption = captions.target;

/** Scenes that show the take (they have an entry in footage/EDL.json); the others are graphic scenes. */
export const takeScenes = ['neighbour', 'cap', 'window', 'kill', 'flood', 'senders'];

// Scene times and words are copied from docs/voiceover-script.md. The times are the planned map (doc 15,
// section 2.3); a recorded voice replaces them (npm run voice). Cues inside a scene follow the words.
const baseScenes: SceneSpec[] = [
  {
    id: 'metronome',
    label: 'The control task',
    start: 0,
    end: 12,
    narration:
      "On a packaging line, a robot arm is steered by a control task that must run once every ten milliseconds. A vision package from another company is then installed on the same controller.",
  },
  {
    id: 'neighbour',
    label: 'Attack one: a neighbour',
    start: 12,
    end: 30,
    narration:
      "Alone, the task runs five hundred jobs and misses no deadline. QNX 8.0 no longer has adaptive partitioning, and what remains limits only threads that agree to be limited. Eight busy threads then start beside the task, and of its next thousand deadlines it misses 572.",
  },
  {
    id: 'cap',
    label: 'The cap',
    start: 30,
    end: 49,
    narration:
      "Budgetd is started, and the operator allows that program two milliseconds of processor time in every ten. The same eight threads, started again inside that group, now switch between priority thirty and priority five as each window's allowance runs out. This time the task misses none of its thousand deadlines.",
  },
  {
    id: 'window',
    label: 'The window, slowed down',
    start: 49,
    end: 69,
    narration:
      "The group's status shows the threads at background priority five, lowered more than twenty thousand times but never stopped. The operator stretches the window to one second, with half of it allowed. The threads now run at priority thirty until the allowance is spent, then drop to five until the next window.",
  },
  {
    id: 'interfaces',
    label: 'What QNX provides',
    start: 69,
    end: 85,
    narration:
      "Budgetd needs no kernel module and no change to the program, only three QNX interfaces: another process's clock, priorities set from outside, and process start and end events. A timer on that clock fired late, so the clock is read on every tick.",
  },
  {
    id: 'kill',
    label: 'Attack two: the guard is killed',
    start: 85,
    end: 101,
    narration:
      "While the program is lowered, the guard itself is killed. Its threads stay at priority five, because nothing remains to raise them. When Budgetd is started again, it replays its journal and restores them to thirty, but the group is gone and has to be created again.",
  },
  {
    id: 'flood',
    label: 'Attack three: a flood',
    start: 101,
    end: 121,
    narration:
      "The hardest case does little work itself and asks a shared server to work for it instead. The program and the server are both capped, yet each message lifts the server to the priority of the thread that sent it, so of its five hundred deadlines the task misses 395.",
  },
  {
    id: 'senders',
    label: 'The senders, lowered',
    start: 121,
    end: 138,
    narration:
      "Budgetd can also lower the threads that are waiting to send to a server, so the server's group is created again with that option. The same flood is started again, and this time, of its five hundred deadlines, the task misses none.",
  },
  {
    id: 'runs',
    label: 'The full runs',
    start: 138,
    end: 156,
    narration:
      "In the full runs with the cap, the task completed sixty thousand releases without a miss, with a longest start delay of 1.39 milliseconds. Budgetd used 1.4 percent of one processor, and twenty attack programs failed to escape the cap.",
  },
  {
    id: 'close',
    label: 'Three attacks',
    start: 156,
    end: 171,
    narration:
      "Budgetd guards processor time for programs that cannot be trusted to limit themselves, without a kernel change. Each number shown can be rebuilt from the published code, evidence and scripts, under the Apache 2.0 license.",
  },
  {
    id: 'end',
    label: '',
    start: 171,
    end: 174,
    narration:
      "",
  },
];

// With a recording (npm run voice), every scene's start and end follow its real voice: see video/README.md.
export const scenes: SceneSpec[] = withVoice(baseScenes, voiceTiming as never);

export const scene = (id: string): SceneSpec => {
  const s = scenes.find((x) => x.id === id);
  if (!s) throw new Error(`no scene "${id}"`);
  return s;
};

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

