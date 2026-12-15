# Demo video

The film is "Three attacks": a control loop on QNX 8.0 is attacked by a busy neighbor, by killing the guard
itself, and by a flood sent through a shared server, and each round ends on the loop's own count of missed
deadlines. It is a program: [Remotion](https://www.remotion.dev) (React) draws every frame, and one command
renders the MP4. Nothing is edited by hand. The film runs 2:54.0 with my recorded voice (limit 2:58).

- `footage/take.mp4`: one continuous screen recording (156 s) of three shells on the QNX 8.0 guest, typed by
  `take/demo.sh`. It is never cut or trimmed; `footage/take.events.json` logs its keystrokes and marks (with the
  values read off the screen), and `footage/EDL.json` says which stretch each paragraph shows. How it was
  recorded, and how to record it again: [take/README.md](take/README.md).
- `src/data.ts`: the timeline, the narration (copied exactly from `../docs/voiceover-script.md`) and the
  evidence numbers of the graphic scenes, each mapped to its evidence file in a comment. Numbers over the take
  are the take's own. No file name, path, commit hash or source caption is drawn in the picture.
- `src/scenes/`: the six take scenes (`takes.tsx`, `takeParts.tsx`) and the four graphic scenes
  (`graphics.tsx`); `src/kit/`: the reusable pieces (take player, camera, callouts, window strip, text-fit
  checks).

## Render it (macOS, Linux or Windows)

Prerequisites: Node 20 or newer and npm. Nothing else: Remotion downloads its own headless browser on the
first render and ships its own ffmpeg. The fonts (Archivo, Archivo Narrow, Inter, Roboto Mono) come from npm.

```
cd video
npm ci
npm run render        # writes out/budgetd-demo-draft.mp4 (1920x1080, 30 fps, H.264)
npm run thumbnail     # writes ../submission/youtube-thumbnail.png (1280x720)
npm run frames        # optional: review frames every 5 s into out/frames/
npm run studio        # optional: preview and scrub in the browser
```

`npm run render` uses four render threads (`--concurrency=4`) to keep memory modest; pass
`-- --concurrency=8` to go faster on a large machine.

## Record and rebuild on the Mac

Everything the build needs is committed, including the take: it was recorded on the Windows PC that runs the
QNX guest, and the Mac does not need the guest. On the Mac: run `npm run render`
(the recorded voice, `voiceover.mp3`, is committed). To record the take again on the Windows PC, follow [take/README.md](take/README.md).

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
npm run voice         # cut, level and time the recording; writes src/voice-timing.json
npm run render        # runs the voice step again, then renders
```

The take scenes stretch to the voice: `scripts/take.mjs` fits each paragraph's stretches of the take to the
paragraph's length (typing and results at 0.9 to 1.15x, waits up to 12x with a speed badge) and stops with a
message if one cannot fit. Read each paragraph at an even pace and they fit.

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

The renders (local files, never committed) are `out/budgetd-demo-draft-nosubs.mp4` (upload this one to YouTube together with the `.srt`) and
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

The final film "Three attacks" was built on macOS on 2026-12-14 with my recorded voice, with caption timing
from speech recognition (whisper-cpp large-v3-turbo). It runs 2:54.0 (limit 2:58); 106.2 s of it (61.0 %) is the real
take; 46 caption cues were written; the voice measures -16.0 LUFS integrated at a true peak of -1.8 dB; the 18 video
tests pass; and typecheck and `npm run audit` are clean. The Windows synthetic-voice pipeline (`scripts/dev/`, the
Tests subsection below) is still how the splitter's accuracy was measured. The AAC mix is mono duplicated to stereo,
which lowers each channel by 3 dB in the rendered MP4. The level is set by gain plus a short look-ahead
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
neighbor hogging the processor and the loop's ticks sliding late, then the capped strip, and it is the
thumbnail.

## The worst-case bound is not in the video

The bound that `budget bound` prints for this loop (16.039 ms, over the 10 ms deadline) is a worst case fixed
before any run, not a measurement, and explaining it would take a paragraph away from the three rounds. The film
does not show it; the bound, the formula and its inputs are in `docs/design.md` (5.3), the README and
`evidence/`.

## Rules the kit enforces

- No word is ever broken, hyphenated or split: every text container sets `overflow-wrap: normal; hyphens:
  none; word-break: keep-all; text-wrap: balance`, and `src/kit/fit.ts` measures text with the bundled fonts. A string that does not fit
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

Every number in a graphic scene is in `src/data.ts` under `numbers`, with its evidence file. Numbers over the
take (the scoreboard, the window strip) are read from `footage/take.events.json` at its marks; to change them,
record the take again.

## Brand art

`assets/brand/qnx-logo.png` is the QNX logo (QNX's GitHub organization avatar). The kit shows it whole, in its
own colours, never larger than its native size, through `QnxLogo` in `src/kit/UI.tsx`. No other logos are
used; "QEMU", "KVM" and "Windows 11" are plain text.

## Caption timing

`voiceover.mp3` is a straight conversion of my original recording, `voiceover-original.m4a`, which is kept beside it.

`npm run voice` times every caption word. When `whisper-cli` (whisper.cpp, `brew install whisper-cpp`) and its
model `~/.cache/whisper-models/ggml-large-v3-turbo.bin` are installed, it transcribes each paragraph's take on this
machine, matches the heard words to the script, and starts each clause at the pause the speaker actually made; the
log says "word times from speech recognition (N of M script words heard)". `--asr off` or a missing tool falls back to
the pauses alone ("word times from the pauses only"), which can put a caption up to about 2 s off. The captions'
words always come from the script, never from the transcript. The committed `src/voice-timing.json` was made with
speech recognition on a Mac; a rerun without it (for example on Windows) changes the caption times, so do not commit
that run.

## Layout of the project

```
kit.config.json     the output names
footage/            the take, its events log and the edit list (EDL.json)
take/               the take's script (demo.sh) and how to record it again
clips/              terminal recordings from the first film, no longer drawn; kept because two
                    sources in src/data.ts cite them (budget bound, the journal restore)
scripts/prep.mjs    footage and assets -> public/, then checks the take fits (scripts/take.mjs)
scripts/take.mjs    fits every take paragraph's stretches to its length and prints the result
scripts/voice.mjs   the voice step: split, cut, level, time the words, subtitles
scripts/dev/        Windows-only test harness for the voice step
scripts/render.mjs  prep, then render
scripts/frames.mjs  review frames from the MP4
src/kit/            reusable: theme, timing, take player and overlays (demo.tsx, edl.ts), Charts,
                    WindowStrip, TimeAxis, ArchDiagram, UI, fit
src/data.ts         entry-specific: scenes, narration, numbers, sources
src/scenes/         entry-specific: take scenes, graphic scenes, the end card and the thumbnail
src/voice-timing.json  written by the voice step; committed
src/Video.tsx       scenes in order, header, captions or voiceover
```

`src/generated/` and `public/` are written by `prep` and are not committed.
