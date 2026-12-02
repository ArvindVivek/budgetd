# Voice-over script

One narration for the owner to read aloud at a natural pace, about 150 words a
minute: 418 words, under three minutes. The picture for each scene is in
[video-script.md](video-script.md). Every number spoken here comes from
`evidence/final/`, the run of 2026-12-01 on a quiet machine, and is in the
source table at the end.

## Recording note

Record the whole script as one file, `video/voiceover.mp3`, and pause about 2 seconds between paragraphs. Each
paragraph under "The script" is one scene of the video, so one paragraph is read straight through without a
long pause inside it. The build finds the gaps, cuts the paragraphs, times the scenes and the subtitles to the
voice, and checks the length: see `video/README.md`, "Record and rebuild on the Mac".

## The script

### Scene 1. The problem (0:00 to 0:35)

> On a packaging line, a robot arm is steered by a control task that must run once every ten
> milliseconds, and for months it does so without a late cycle. Then a vision package,
> supplied by another company as a binary, is installed on the same controller. Its image
> search consumes every processor cycle it can obtain, and the arm begins to hesitate. QNX 7 could confine a program to a fixed share of the processor
> with adaptive partitioning; QNX 8.0 removed that facility, and the controls that remain
> affect only threads that agree to be limited. This package will not agree.


### Scene 2. Live on QNX (0:35 to 1:15)

> Budgetd restores the guarantee from the outside. The control task runs every ten
> milliseconds without difficulty; when eight busy threads start beside it, it misses 2909
> of its 3000 deadlines. An operator then grants that program two milliseconds of processor
> time in every ten. Budgetd reads that program's processor clock on every tick, and once
> the allowance is spent it lowers every thread of the program to a background priority
> until the next window begins.


### Scene 3. The result (1:15 to 2:00)

> With the cap in place, the task ran sixty thousand times without missing a deadline, and
> its longest delay in starting was 1.4 milliseconds. The hardest case is a program that
> does little itself and asks a shared server to work for it. Limiting the program does not
> help, and neither does limiting the server, because each message raises the server to the
> priority of its sender. Lowering the waiting senders removes the problem: the task then
> missed none of twelve thousand deadlines. A journal restores every lowered thread if
> Budgetd is killed mid-test.


### Scene 4. What is specific to QNX (2:00 to 2:25)

> None of this needs a kernel module or a change to the program. Budgetd relies on three
> interfaces that QNX already provides: the clock of another process, the setting of thread
> priorities from outside, and notification when processes start and end. The first design
> used a kernel timer on that clock, but QNX can fire it 2.58 milliseconds late, so Budgetd
> now reads the clock on every tick.


### Scene 5. The measured numbers (2:25 to 2:49)

> These figures come from a virtual machine, QEMU with KVM inside Windows 11, with no other
> guest running. Budgetd used 1.4 percent of one processor for a single group and 4.75
> percent for sixteen. Ten programs written by an AI model to break out of the cap all
> failed to do so, and so did ten random programs. Late releases examined in the kernel's
> trace came from the host's timer delivery or the guest's network stack, not from Budgetd.


## Source of every number

| Spoken | Value | Where it comes from |
|--------|-------|---------------------|
| once every ten milliseconds | 10 ms period | design 5.3, `target/tools/loop.c` |
| 2909 of its 3000 deadlines | 2909 misses, 3000 releases | `evidence/final/summary.csv`, row S1 |
| two milliseconds in every ten | 2 ms per 10 ms | `evidence/final/S2/run.txt`, `bound.txt` |
| sixty thousand times, no missed deadline | 60000 releases, 0 misses | row S2 |
| longest delay in starting, 1.4 milliseconds | 1.39 ms (1391582 ns) | row S2 (`max_delay_ns`) |
| none of twelve thousand deadlines | 0 misses of 12000 | row S11c |
| limiting the program does not help, nor limiting the server | 11908 of 12000 missed in each | rows S11a and S11b |
| a journal restores every lowered thread | threads at priority 5 after the kill 3, restored 3, after the restart 0 | `evidence/final/S8/verdict.txt` |
| 2.58 milliseconds late | 2.58 ms worst (max_ns=2577656), process timer, 2 ms budget | `evidence/day1/p4_timergrid.txt` (`overshoot method=process_timer`) |
| 1.4 percent, 4.75 percent | 1.40% for 1 group, 4.75% for 16 | rows S9/1 and S9/16 (`budgetd_cpu_percent`) |
| ten programs written by an AI model to break out of the cap all failed to do so | 10 judged, 0 breaches | `evidence/final/model.csv` (column `breach`) |
| ten random programs, all failed to do so | 10 judged, 0 breaches | `evidence/final/random.csv` |
| no other guest running | 0 other QEMU guests | `evidence/final/host.txt` |
| late releases examined in the trace, none from Budgetd | 3 of 112528 releases over 3 ms in 20 traced runs, all the machine's; 6 of 6 runs of the loop alone had one too | `evidence/defects/residual_after_hold.txt` |

The statements that adaptive partitioning was removed in QNX 8.0 and that what
remains works per thread are documented in `docs/research.md` section 1 and design
1 and 4 (probe D6: eight threads with small budgets took 73% of a CPU).
