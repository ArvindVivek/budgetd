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
0:33 The cap
0:52 The window, slowed down
1:10 What QNX provides
1:29 Attack two: the guard is killed
1:45 Attack three: a flood
2:02 The senders, lowered
2:17 The full runs
2:35 Three attacks

Source, build steps and evidence: https://github.com/ArvindVivek/budgetd

Built for the QNX Global Hackathon.

**Tags**

QNX, QNX 8.0, QNX SDP 8.0, real-time, RTOS, CPU scheduling, embedded systems, resource manager, QEMU, KVM, C, hackathon

**Visibility:** Public (Devpost rejects unlisted and private videos)

**Category:** Science & Technology

**Made for kids:** No

**Thumbnail:** `media/thumbnail.png` (1280x720, 16:9)

**Subtitles:** upload `video/out/budgetd-demo-draft-nosubs.mp4` as the video and add `video/out/budgetd-demo-draft.srt` (English) as its captions.

## Upload steps

All paths are inside the repo, `/Users/arvind/Documents/Hackathons/QNX Global Hackathon 2026/budgetd`.

The film is built with my recorded voice and runs 2:54.0. The file to upload is `video/out/budgetd-demo-draft-nosubs.mp4`, and the captions are in `video/out/budgetd-demo-draft.srt`.

1. Upload `video/out/budgetd-demo-draft-nosubs.mp4` to YouTube.
2. Paste the title, description and tags from above, and set the thumbnail to `media/thumbnail.png`.
3. Set Category to Science & Technology and Made for kids to No.
4. Under Subtitles choose Add language > English > Upload file > "With timing", and pick `video/out/budgetd-demo-draft.srt`.
5. Set Visibility to Public.
6. Paste the video URL under "Demo video URL" in `docs/SUBMISSION.md` and into the Devpost form.

To rebuild the same film, run `npm --prefix video ci` and then `npm --prefix video run render`. It uses the committed `video/voiceover.mp3` and `video/voice-splits.json`.
