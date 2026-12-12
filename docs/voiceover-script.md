# Voice-over script

One narration for the film "Three attacks", to be read aloud at a natural pace: ten paragraphs, 438 words,
under three minutes. The picture for each paragraph is in [video-script.md](video-script.md). Paragraphs 2,
3, 4, 6, 7 and 8 describe the recorded take (`video/footage/take.mp4`) in the order it shows them, and the
numbers they speak are the ones the take printed. Paragraphs 5 and 9 speak numbers from `evidence/`; the
source of each is in the table at the end.

## Recording note

Record the whole script as one file, `video/voiceover.mp3`, and pause about 2 seconds between paragraphs. Each
paragraph under "The script" is one scene of the video, so one paragraph is read straight through without a
long pause inside it. The build finds the gaps, cuts the paragraphs, times the scenes and the subtitles to the
voice, and checks the length: see `video/README.md`, "Record and rebuild on the Mac". Read "572" as "five
hundred and seventy-two" and "395" as "three hundred and ninety-five".

## The script

### Scene 1. The control task

> On a packaging line, a robot arm is steered by a control task that must run once every ten milliseconds. A
> vision package from another company is then installed on the same controller.


### Scene 2. Attack one: a neighbour

> Alone, the task runs five hundred jobs and misses no deadline. QNX 8.0 no longer has adaptive partitioning,
> and what remains limits only threads that agree to be limited. Eight busy threads then start beside the
> task, and of its next thousand deadlines it misses 572.


### Scene 3. The cap

> Budgetd is started, and the operator allows that program two milliseconds of processor time in every ten.
> The same eight threads, started again inside that group, now switch between priority thirty and priority
> five as each window's allowance runs out. This time the task misses none of its thousand deadlines.


### Scene 4. The window, slowed down

> The group's status shows the threads at background priority five, lowered more than twenty thousand times
> but never stopped. The operator stretches the window to one second, with half of it allowed. The threads now
> run at priority thirty until the allowance is spent, then drop to five until the next window.


### Scene 5. What QNX provides

> Budgetd needs no kernel module and no change to the program, only three QNX interfaces: another process's
> clock, priorities set from outside, and process start and end events. A timer on that clock fired late, so
> the clock is read on every tick.


### Scene 6. Attack two: the guard is killed

> While the program is lowered, the guard itself is killed. Its threads stay at priority five, because nothing
> remains to raise them. When Budgetd is started again, it replays its journal and restores them to thirty,
> but the group is gone and has to be created again.


### Scene 7. Attack three: a flood

> The hardest case does little work itself and asks a shared server to work for it instead. The program and
> the server are both capped, yet each message lifts the server to the priority of the thread that sent it, so
> of its five hundred deadlines the task misses 395.


### Scene 8. The senders, lowered

> Budgetd can also lower the threads that are waiting to send to a server, so the server's group is created
> again with that option. The same flood is started again, and this time, of its five hundred deadlines, the
> task misses none.


### Scene 9. The full runs

> In the full runs with the cap, the task completed sixty thousand releases without a miss, with a longest
> start delay of 1.39 milliseconds. Budgetd used 1.4 percent of one processor, and twenty attack programs
> failed to escape the cap.


### Scene 10. Three attacks

> Budgetd guards processor time for programs that cannot be trusted to limit themselves, without a kernel
> change. Each number shown can be rebuilt from the published code, evidence and scripts, under the Apache 2.0
> license.


## Source of every number

| Spoken | Value | Where it comes from |
|--------|-------|---------------------|
| once every ten milliseconds | 10 ms period | design 5.3, `target/tools/loop.c` |
| five hundred jobs, no deadline missed | `500 jobs, 0 missed the deadline` | the take, mark `base-done` |
| 572 of its next thousand deadlines | `1000 jobs, 572 missed the deadline` | the take, mark `r1-done` |
| two milliseconds in every ten | `budget create hungry -w 10ms -b 2ms` | the take, mark `cap-create` |
| none of its thousand deadlines | `1000 jobs, 0 missed the deadline` | the take, mark `r1b-done` |
| background priority five, lowered more than twenty thousand times | `bg_prio=5`, `demotions=21260` | the take, mark `status` |
| the window stretched to one second, half of it allowed | `budget create hungry -w 1s -b 500ms` | the take, mark `slow-create` |
| priority thirty, then five | pane C alternates `30f` and `5f`, twelve changes | the take, marks `flip1` to `flip12` |
| threads stay at priority five; restored to thirty | pane C `8 threads at priority 5f`, then `30f` | the take, marks `stuck` and `restored` |
| the group has to be created again | `ls /dev/budget` lists `ctl events` | the take, mark `no-group` |
| 395 of five hundred deadlines | `500 jobs, 395 missed the deadline` | the take, mark `r2-done` |
| none of its five hundred deadlines | `500 jobs, 0 missed the deadline` | the take, mark `r2b-done` |
| 2.58 milliseconds late | 2.58 ms worst (max_ns=2577656), process timer, 2 ms budget | `evidence/day1/p4_timergrid.txt` (`overshoot method=process_timer`) |
| sixty thousand releases without a miss | 60000 releases, 0 misses | `evidence/final/summary.csv`, row S2 |
| longest start delay 1.39 milliseconds | 1391582 ns | row S2 (`max_delay_ns`) |
| 1.4 percent of one processor | 1.40% for one group | row S9/1 (`budgetd_cpu_percent`) |
| twenty attack programs failed to escape | 10 model-written and 10 random programs, 0 breaches | `evidence/final/model.csv`, `evidence/final/random.csv` (column `breach`) |

The statements that adaptive partitioning was removed in QNX 8.0 and that what remains works per thread are
documented in `docs/research.md` section 1 and design 1 and 4 (probe D6: eight threads with small budgets took
73% of a CPU). The take ran on QNX 8.0 in a QEMU/KVM virtual machine, and its counts vary a little between
takes (see `video/take/README.md`).
