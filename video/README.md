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

## Add the voiceover

Save the recorded narration as `video/voiceover.mp3` and run `npm run render` again.

- With the file present, it is the soundtrack and the captions are left out.
- Without it, the video is silent and the narration is burned in as captions (40 px, on a 60 % scrim).
- Scene lengths are the same either way; they come from `src/data.ts`, not from the audio. Record to the
  scene times in `docs/voiceover-script.md` (0:00, 0:35, 1:15, 2:00, 2:25, end 2:55).
- To force captions on or off: `npm run render -- --props='{"captions":"on"}'` (or `"off"`).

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

## The bound, explained

In scene 2 the clip prints `response bound = 16.039 ms -> MISSES the deadline`. That is the worst-case
promise of the formula, fixed before any run (commit 8751de4), not a measurement. `BoundLedger`
(`src/scenes/BoundLedger.tsx`) draws it to scale against the 10 ms deadline: 4.54 ms of the machine's own
timer jitter (measured with budgetd absent), three windows of the 3.5 ms leak, and 1 ms of loop
work (4.539 + 3 x 3.5 + 1 = 16.039). Directly beneath, on the same scale, is the measured result with the
cap: longest delay 1.39 ms, 0 of 60,000 missed. The on-screen caption is the short label "Worst-case formula · largest term is the VM's own jitter · the cap held". The design note's draft said "two leak segments"; the
printed formula (wakeup bound B = J0 + (ceil(x/W) + 1) x L, with x = 15.039 ms) has three, so the ledger
shows three.

## Rules the kit enforces

- No word is ever broken, hyphenated or split: every text container sets `overflow-wrap: normal; hyphens:
  none; word-break: keep-all; text-wrap: balance`, the terminal clips are word-wrapped at 100 columns by
  `scripts/prep.mjs`, and `src/kit/fit.ts` measures text with the bundled fonts. A string that does not fit
  its box stops the render with a message naming it.
- Label slots: `src/scenes/layout.ts` holds the slot table; two slots in a scene may not overlap or sit
  closer than 24 px, checked when the scene loads.
- Minimum holds: a label, chip, highlight box or lower third stays at least 1.8 s (`holdTo` in
  `src/kit/theme.ts`); counters finish at least 1 s before their card leaves.
- Nothing is smaller than 28 px; content stays between y 116 and 900 and captions between y 916 and 1056.
- Frame 0 already shows the header, the badge and the running window strip.

## Re-time a scene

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
scripts/render.mjs  prep, then render
scripts/frames.mjs  review frames from the MP4
src/kit/            reusable: theme, timing, Terminal, Charts (StackedBar with markers), WindowStrip,
                    TimeAxis, ArchDiagram, UI, fit
src/data.ts         entry-specific: scenes, narration, numbers, sources
src/scenes/         entry-specific: one file per scene, the ledger and the thumbnail
src/Video.tsx       scenes in order, header, captions or voiceover
```

`src/generated/` and `public/` are written by `prep` and are not committed.
