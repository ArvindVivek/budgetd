# YouTube upload sheet: Budgetd

**Title** (under 100 characters)

Budgetd: CPU budget caps for whole processes on QNX 8.0 (QNX Global Hackathon)

**Description**

Budgetd is a small service for QNX 8.0 that caps how much CPU a whole program may use, including programs you didn't write and can't change. You give a group a budget such as 2 ms of CPU every 10 ms, and on every clock tick Budgetd reads each member's CPU-time clock, so once the budget is spent it lowers all of the program's threads to a background priority until the next window starts.

The video attacks a 10 ms control loop three ways, using one continuous screen recording of three shells on the QNX guest: a neighbour's eight busy threads (572 of 1,000 deadlines missed without Budgetd, none with it), killing the guard itself (the threads stay at priority 5 until Budgetd is started again and restores them from its journal), and a flood sent through a shared server (395 of 500 missed, then none once the waiting senders are lowered too).

Everything in this video runs on QNX 8.0 in a QEMU/KVM virtual machine inside WSL2 on a Windows 11 PC, not on device hardware. In the full evidence runs a 10 ms control loop next to an 8-thread CPU hog missed 2,909 of 3,000 deadlines without Budgetd and 0 of 60,000 with it, and every number is in the repo's evidence folder.

Chapters:
0:00 The control task
0:12 Attack one: a neighbour
0:30 The cap
0:49 The window, slowed down
1:09 What QNX provides
1:25 Attack two: the guard is killed
1:41 Attack three: a flood
2:01 The senders, lowered
2:18 The full runs
2:36 Three attacks

Source, build steps and evidence: https://github.com/ArvindVivek/budgetd

Built for the QNX Global Hackathon.

**Tags**

QNX, QNX 8.0, QNX SDP 8.0, real-time, RTOS, CPU scheduling, embedded systems, resource manager, QEMU, KVM, C, hackathon

**Visibility:** Public (Devpost rejects unlisted and private videos)

**Category:** Science & Technology

**Made for kids:** No

**Chapter times** are approx., computed from the planned scene lengths in `video/src/data.ts`; the recorded voice re-times
the scenes. After rendering, read the real start of each scene from `video/out/budgetd-demo-draft.srt` and the scene
list the voice step prints, and fix the times in the Chapters block before uploading (the first must stay 0:00, they
must ascend, and each must be at least 10 s after the one before).

**Thumbnail:** `media/thumbnail.png` (1280x720, 16:9)

**Subtitles:** upload `video/out/budgetd-demo-draft-nosubs.mp4` as the video and add `video/out/budgetd-demo-draft.srt` (English) as its captions.

## Owner steps

All commands run on the Mac from the repo root, `/Users/arvind/Documents/Hackathons/QNX Global Hackathon 2026/budgetd`.
Node 20 or newer is the only prerequisite (see `video/README.md`, "Record and rebuild on the Mac").

### 1. Record the voice

Read the section "The script" of `docs/voiceover-script.md` aloud in one take, from Scene 1 to Scene 10 (ten
paragraphs, 438 words), and pause about 2 seconds between paragraphs (one paragraph is one scene; keep pauses
inside a paragraph under a second).
Leave about a second of silence at the start and the end. If a sentence goes wrong, pause 2 seconds and read the
whole paragraph again, then cut the bad take out. Save the file as `video/voiceover.mp3`. If the recording is an m4a or wav, drag it from Voice Memos to Downloads
first and convert it (replace `Recording.m4a` with the real file name):

```sh
ffmpeg -i ~/Downloads/Recording.m4a -codec:a libmp3lame -q:a 2 "/Users/arvind/Documents/Hackathons/QNX Global Hackathon 2026/budgetd/video/voiceover.mp3"
```

### 2. Build the video

```sh
npm --prefix video install
npm --prefix video run voice
npm --prefix video run render
```

`voice` checks the recording against the script, splits it at the paragraph gaps, levels it, times every scene to
the voice and stops if the film would run over 2:58. If it reports the wrong number of paragraphs, run
`npm --prefix video run voice -- --min-silence 1.4` until it passes, then add `"voice": { "minSilence": 1.4 }` to
`video/kit.config.json`, because `render` runs the voice step again without the flag, and render again.

Outputs (written by `npm run render` into `video/out/`, which git ignores; nothing there is committed):

- `video/out/budgetd-demo-draft-nosubs.mp4`: upload this one, with `video/out/budgetd-demo-draft.srt`.
- `video/out/budgetd-demo-draft.mp4`: the same film with subtitles burned in (a fallback if you skip the .srt).

### 3. Check the length (must be under 3:00)

```sh
ffprobe -v error -show_entries format=duration -of default=nw=1:nk=1 video/out/budgetd-demo-draft-nosubs.mp4
```

The number printed is seconds and must be below 180.

### 4. Upload

Upload `video/out/budgetd-demo-draft-nosubs.mp4` to YouTube with the title, description, tags and thumbnail
above, add the `.srt` under Subtitles, set Visibility to **Public**, then paste the URL into "Demo video" in
`docs/SUBMISSION.md` and on Devpost. Commit `video/voiceover.mp3` and `video/src/voice-timing.json` so the repo
rebuilds the same film.
