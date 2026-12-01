# Voice-over script

One narration, read aloud by the owner at a natural pace (about 150 words a
minute): 416 words, under 3 minutes. The picture for each scene is in
[video-script.md](video-script.md). Every number spoken here is in the source
table at the end, from `evidence/dev-2026-11-30b/`; when the quiet-machine run
has produced `evidence/final/`, change the numbers in the spoken text to match
`evidence/final/summary.md` and the table, and re-count the words.

## 1. The problem (0:00 to 0:35)

Picture an engineer whose control loop has to wake up a hundred times every
second. One night, at two in the morning, it starts missing its deadlines.
Nothing in her code has changed. Somebody else's program, one she cannot read
and cannot edit, has started using every bit of processor it can get.
QNX seven fenced a program to a share of the processor with adaptive
partitioning. QNX eight dropped it, and what is left only limits threads that
agree to be limited. This neighbour is never going to
agree.

## 2. Live on QNX (0:35 to 1:15)

So I wrote Budgetd. Here is the loop on a QNX eight machine, running every ten
milliseconds without trouble. Now the neighbour arrives, eight busy threads
that never sleep, and the loop misses twenty-nine hundred and nine of its three
thousand deadlines. I tell Budgetd to give that program two milliseconds of
processor time in every ten. Budgetd reads the program's
processor clock on every tick, and when the budget is spent, it lowers
every thread of that program to the background until the next window begins.

## 3. The result (1:15 to 2:00)

With the cap on, the same loop ran twelve thousand times and never missed a
deadline, and its longest wait to start was about four milliseconds. The sneakiest attack is
a neighbour that does almost nothing itself and asks a shared server to do the
work. Capping the neighbour fails, and so does capping the server, because the
next message lifts it back up. Lowering the threads that are waiting
on the server works, and the loop missed nothing. And if Budgetd is killed in
the middle of all this, a journal puts every thread back when it starts again.

## 4. What is specific to QNX (2:00 to 2:25)

None of this needs a kernel module or a change to the program. Budgetd reads
another process's processor clock, changes its thread priorities from outside,
and watches processes come and go, all through interfaces QNX already has. My
first plan used a kernel timer, but on QNX it fired up to two and a half
milliseconds late, so now Budgetd simply looks at the clock on every tick.

## 5. The measured numbers (2:25 to 2:55)

These numbers come from a PC that was shared with other work, so I call them
development numbers. Budgetd uses under one percent of a processor for
one group, and under three percent for sixteen. Of ten programs an AI model
wrote to break it, none got through, and of ten random ones, one did. I have not
yet found out why, and I would rather tell you than hide it.

## Source of every number

| Spoken | Value | Where it comes from |
|--------|-------|---------------------|
| a hundred times every second | 10 ms period | design 5.3, `target/tools/loop.c` |
| twenty-nine hundred and nine of three thousand | 2909 of 3000 | `evidence/dev-2026-11-30b/summary.csv`, row S1 (`misses`, `releases`) |
| two milliseconds in every ten | 2 ms per 10 ms | `evidence/dev-2026-11-30b/S2/run.txt`, `bound.txt` |
| twelve thousand times, without missing | 12000 releases, 0 misses | row S2 |
| about four milliseconds | longest start delay 4.09 ms | row S2 (`max_delay_ns`) |
| busy with other work at the same time | other guests on the PC | `evidence/dev-2026-11-30b/host.txt` |
| capping the neighbour fails, and so does capping the server | 11908 of 12000 missed in each | rows S11a and S11b |
| the loop missed nothing | 0 of 12000 | row S11c |
| a journal puts every thread back | threads at priority 5 after the kill 3, restored 3, after the restart 0 | `S8/verdict.txt` |
| up to two and a half milliseconds late | 2.58 ms worst, process timer | `evidence/day1/p4_timergrid.txt` (check `overshoot method=process_timer`) |
| less than one percent / under three percent | 0.73% for 1 group, 2.91% for 16 | rows S9/1 and S9/16 (`budgetd_cpu_percent`) |
| ten programs an AI model wrote, none got through | 10 judged, 0 breaches | `model.csv` (column `breach`) |
| ten random ones, one did | 10 judged, 1 breach (r03) | `random.csv` |
| I have not yet found why | design 5.3.4, "What is not explained" | `docs/design.md` |

The words "adaptive partitioning dropped in QNX 8.0" and "what is left works
per thread" are documented in `docs/research.md` section 1 and design 1 and 4
(probe D6: eight threads with small budgets took 73% of a CPU).
