# Demo video

The demo video is a program: [Remotion](https://www.remotion.dev) (React) draws every frame from the real
inputs in this repo, and one command renders the MP4. Nothing is edited by hand.

- `clips/*.cast`: terminal recordings made against the QNX 8.0 guest. They are replayed as text.
- `src/data.ts`: the timeline, the narration (copied exactly from `../docs/voiceover-script.md`) and every
  number on screen, each mapped to its evidence file in a comment. No file name, path, commit hash or source
  caption is drawn in the picture (owner rule, 2026-12-01).
- `src/scenes/`: one component per scene; `src/kit/`: the reusable pieces (terminal replay, window strip,
  stacked bar with markers, time axis, text-fit checks).

## Render it (macOS, Linux or Windows)

Prerequisites: Node 20 or newer and npm. Nothing else: Remotion downloads its own headless browser on the
first render and ships its own ffmpeg. The fonts (Archivo, Archivo Narrow, Inter, Roboto Mono) come from npm.

```
cd video
npm ci
npm run render        # writes out/budgetd-demo-draft.mp4 (1920x1080, 30 fps, H.264)
npm run thumbnail     # writes ../media/thumbnail.png (1280x720)
npm run frames        # optional: review frames every 5 s into out/frames/
npm run studio        # optional: preview and scrub in the browser
```

`npm run render` uses four render threads (`--concurrency=4`) to keep memory modest; pass
`-- --concurrency=8` to go faster on a large machine.

## Record and rebuild on the Mac

Everything the build needs is committed. On the Mac: clone the repo, record one file, run one command.

### 1. Prerequisites

- Node 20 or newer and npm. Nothing else: the audio steps use the ffmpeg that ships inside Remotion
  (`node_modules/@remotion/compositor-*`), so there is no Homebrew step and no Xcode command-line tools.
- `cd video && npm ci`. The first render also downloads Remotion's headless browser (about 100 MB).

### 2. Record one file

Read `../docs/voiceover-script.md` (the section "The script") from the first paragraph to the last, in one
take. One paragraph is one scene.

- Pause about 2 seconds between paragraphs (count "one-thousand-one, one-thousand-two"). Keep the pauses
  inside a paragraph under a second; the step treats the longest gaps as the paragraph breaks.
- Leave about a second of silence at the start and at the end. Both are trimmed.
- If a sentence goes wrong, do not restart the file: pause 2 seconds and read the whole paragraph again, then
  cut the bad take out of the recording (or list the spans, see "Fix a mis-split"). A retake left in the file is
  one paragraph too many and the step stops with a message saying so.
- Quiet room, mouth about a hand-width from the microphone, normal speaking level, no clipping. The level does
  not need to be exact: every paragraph is normalized to one loudness (about -18 LUFS) and the finished
  soundtrack to -16 LUFS.
- Mono or stereo; mp3, wav or m4a (anything ffmpeg reads). Save it as `video/voiceover.mp3`, or pass another
  file with `npm run voice -- --input path/to/file.m4a`. On macOS the Voice Memos folder cannot be read by other
  programs ("Operation not permitted"): drag the recording to Downloads first.
- Commit `voiceover.mp3`. It is a few MB, and it is the source of truth: with it the repo rebuilds the same
  video on any machine.

### 3. Build

```
cd video
npm run render
```

`npm run render` runs the voice step (`scripts/voice.mjs`) and then renders. To run only the voice step and look
at what it found, without rendering: `npm run voice`. To review the whole cut before recording, with a
placeholder voice (macOS `say`, or the Windows synthesizer): `npm run render -- --say`; do not commit the
`src/voice-timing.json` that run writes (run `npm run voice` with no placeholder to restore it).

The voice step:

1. reads the scenes and their words from `src/data.ts` and checks them against the paragraphs of
   `../docs/voiceover-script.md`; it stops, naming the first differing word, if they disagree;
2. finds the paragraph gaps with ffmpeg's silence detector (-38 dB). The N-1 longest gaps (N = the number of
   spoken scenes) are the paragraph breaks, provided they clearly stand out from every other pause;
3. cuts the N takes, trims the silence at both ends of each (-42 dB) and levels them;
4. finds where each sentence, clause and word starts, from the pauses inside the take;
5. sets every scene to its real length (lead + voice + tail; the silent end card keeps its own length) with a
   tidy gap of about 0.9 s between paragraphs, so the video has no dead air; every picture cue follows the
   words it is tied to;
6. writes the outputs below, prints a table (script time, new start, voice length, scene length) and the film
   length. It fails if the film would run over 2:58, saying by how much; if it is only a little long, it first
   speeds the voice up by at most 10 percent (pitch kept) and says so.

| Output | Where | Committed |
|---|---|---|
| `src/voice-timing.json`: scene times, word times, subtitle cues | `src/` | yes, so a render is reproducible |
| `out/voice-clean.wav`: the soundtrack | `out/` | no, rebuilt from the mp3 on every run |
| `out/budgetd-demo-draft.srt`: subtitles for YouTube | `out/` | no, rebuilt |

The renders are `out/budgetd-demo-draft-nosubs.mp4` (upload this one to YouTube together with the `.srt`) and
`out/budgetd-demo-draft.mp4` (subtitles burned in; skip it with `--no-burned`). Subtitle cues are at most two
lines of 42 characters, split between words only. Timing is by pauses, not by speech recognition, so it is
accurate to a fraction of a second, not to the frame.

### 4. Fix a mis-split

If the number of paragraphs found is not the number in the script, the step stops and prints every gap of 0.6 s
or more with its time, and a suggested command. Then either run it with a threshold, so that every gap at least
that long splits (`npm run voice -- --min-silence 1.4` until it passes, then add `"voice": { "minSilence": 1.4 }`
to `video/kit.config.json`, because `npm run render` runs the voice step again without the flag, and render again), or give the cut times yourself in
`video/voice-splits.json`, which is committed and used automatically:

```
{ "splits": [20.0, 50.7, 81.4, 112.1] }
```

That is N-1 times in seconds into the recording, one inside each paragraph gap (read them in any audio player).
To leave a retake out, give `"spans": [[from, to], ...]` instead, one `[from, to]` per paragraph.

Other options: `--limit <seconds>` (default 178) and `--script-check off` (skip the comparison with the
script). They can also be set in `kit.config.json` under `"voice"`: `minSilence`, `limit`, `scriptCheck`,
`splits` and `script`.

### 5. Re-time or adjust

Do not edit scene times in `src/data.ts` while a recording exists; the voice step writes them. To move one
picture change, nudge its cue in the scene file: `cue(s, 'this flame graph', -0.3)` (seconds). To change a
scene's length, record it again. If the words in `src/data.ts` change, run `npm run voice` again; the render
stops with "voice-timing.json is stale" otherwise. To go back to estimated times, delete `voiceover.mp3` and run
`npm run voice`.

### 6. What was tested where

Tested on Windows 11 with a synthetic voice (next section), not with a human recording. The pipeline uses only Node and
Remotion's own ffmpeg, so it is meant to behave the same on macOS; the macOS-specific parts (the `say` placeholder, the
arm64 ffmpeg package) have not been run on a Mac. Measured with the test voice (about 2 s between 5 paragraphs, room
noise): the step found 4 gaps for 5 paragraphs, the film came out at 2:54.0 (limit 2:58), 44 subtitle cues were written,
every scene showed the right picture at its cue times in the rendered frames, the soundtrack file measured -16.1 LUFS
integrated at a true peak of -1.5 dB, and the rendered no-subtitles MP4 measured -16.09 LUFS integrated, true peak -4.56 dB
(the AAC mix is mono duplicated to stereo, which lowers each channel by 3 dB). The level is set by gain plus a short look-ahead
limiter inside the voice step, checked with loudnorm's measurement, because loudnorm's own linear mode stops near -18 LUFS on
speech whose peaks leave no headroom and Remotion's ffmpeg has no limiter filter.

### Tests

`scripts/dev/` (Windows only) builds a test recording from the narration in `src/data.ts` with System.Speech,
placing every word itself, so the exact word times are known:

```
node scripts/dev/make-test-voice.mjs                 # out/test-voice/test.mp3 and truth.json
node scripts/voice.mjs --input out/test-voice/test.mp3 --script-check off
node scripts/dev/check-voice.mjs                     # split accuracy, word and subtitle error, silences
node scripts/dev/show-cues.mjs                       # every cue(...) in frames, flags out-of-order ones
```

## The identity

Industrial control. Graphite background `#141414`, safety amber `#ffb000` for the budget and the cap, steel
blue `#6fa8dc` for the control loop, green `#7ed491` and red `#f0624d` only for pass and fail. Titles are
Archivo Narrow 700 in capitals with a 6 px amber and graphite hazard rule; body text is Inter; terminals,
`/dev/budget` files and the product name are Roboto Mono.

The motif is the metronome: one 10 ms budget window is one second on screen. Each window the amber fill
runs from 0 to 2 ms (200 ms), the rest of the window greys and a "demoted" tag drops in, and the control
loop's blue tick lands on the window boundary. Scene changes are hard cuts on a window boundary. The
signature visual is `WindowStrip` (`src/kit/WindowStrip.tsx`): it opens the video at frame 0, shows the
neighbour hogging the processor and the loop's ticks sliding late, then the capped strip, and it is the
thumbnail.

## The worst-case bound is not in the video

The clip of scene 2 originally ran on to `budget bound`, which prints `response bound = 16.039 ms -> MISSES the
deadline`: a worst case fixed before any run (commit 8751de4), not a measurement. The final review (docs/14 in
the planning repo) found that a ledger drawn for it appeared while the voice was describing how budgetd lowers
threads, so "exceeds the 10 ms deadline" sat on screen with no explanation. The choice was between cutting the
ledger and adding a spoken sentence for it. The ledger is cut, for two reasons: the narration is held to 390 to
420 words, and a sentence about a bound that is not met would take the end of scene 2 away from what the scene
is for (the cap working live). The picture therefore never shows the bound. `prep.mjs` replays `cap.cast` only up
to the `$ budget bound` line (`cutFrom` in `kit.config.json`; the `.cast` file itself is unchanged) and shortens
the recorded comment above `cat /dev/budget/hungry` to "What budgetd did." The bound, the formula and its
inputs stay in `docs/design.md` (5.3), the README and `evidence/`.

## Rules the kit enforces

- No word is ever broken, hyphenated or split: every text container sets `overflow-wrap: normal; hyphens:
  none; word-break: keep-all; text-wrap: balance`, the terminal clips are word-wrapped at 100 columns by
  `scripts/prep.mjs`, and `src/kit/fit.ts` measures text with the bundled fonts. A string that does not fit
  its box stops the render with a message naming it.
- Label slots: `src/scenes/layout.ts` holds the slot table; two slots in a scene may not overlap or sit
  closer than 24 px, checked when the scene loads.
- Minimum holds: a label, chip, highlight box or lower third stays at least 1.8 s (`holdTo` in
  `src/kit/theme.ts`); every counter counts from 0 and lands on its true value by the cue of the word that speaks it.
- Nothing is smaller than 28 px; content stays between y 116 and 900 and captions between y 916 and 1056.
- Frame 0 already shows the header, the badge and the running window strip.

## Re-time a scene

With a recording the scene times are measured from the voice (see "Record and rebuild on the Mac"); the steps below apply to the
draft without one.

Open `src/data.ts` and change that scene's `start` and `end` (seconds), then shift the scenes after it.
Inside a scene, every picture change is tied to a phrase of the narration (`cue(scene, 'phrase')`), so it
moves with the words; most are snapped to the next window boundary with `onTick`. A cue whose phrase is no
longer in the narration stops the render with a message naming it.

## Change a number

Every number on screen is in `src/data.ts` under `numbers`, with its evidence file. The terminal clips show
their own live values; the card beside them ("times lowered: 10,579") is labelled "the cap, as budgetd holds it",
in plain words, and no device path is drawn.

## Brand art

`assets/brand/qnx-logo.png` is the QNX logo (QNX's GitHub organization avatar). The kit shows it whole, in its
own colours, never larger than its native size, through `QnxLogo` in `src/kit/UI.tsx`. No other logos are
used; "QEMU", "KVM" and "Windows 11" are plain text.

## Layout of the project

```
kit.config.json     which clips to load, and the output names
scripts/prep.mjs    casts -> screen snapshots (via a terminal emulator, word-wrapped), assets -> public/
scripts/voice.mjs   the voice step: split, cut, level, time the words, subtitles
scripts/dev/        Windows-only test harness for the voice step
scripts/render.mjs  prep, then render
scripts/frames.mjs  review frames from the MP4
src/kit/            reusable: theme, timing, Terminal, Charts (StackedBar with markers), WindowStrip,
                    TimeAxis, ArchDiagram, UI, fit
src/data.ts         entry-specific: scenes, narration, numbers, sources
src/scenes/         entry-specific: one file per scene, the end card and the thumbnail
src/voice-timing.json  written by the voice step; committed
src/Video.tsx       scenes in order, header, captions or voiceover
```

`src/generated/` and `public/` are written by `prep` and are not committed.
