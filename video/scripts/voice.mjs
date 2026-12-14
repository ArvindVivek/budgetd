// The voice step. One recording in, everything the video needs out.
//
//   npm run voice                 uses video/voiceover.mp3 (the owner's one recording)
//   npm run voice -- --say        placeholder voice (macOS `say`, Windows System.Speech) to review the cut
//   options: --min-silence <s | auto>   --limit 178   --input <file>   --script-check error|warn|off
//
// What it does, in order (method from hackathon-kit docs/patterns/submission-video.md, sections 4 and 5):
//   1. reads the scenes and their narration from src/data.ts and the paragraphs from the voiceover script
//      (one paragraph = one voiced scene, matched in order) and checks that they say the same words;
//   2. splits the recording on silences longer than --min-silence at -38 dB into exactly N takes, or fails
//      listing the gaps it found; video/voice-splits.json overrides the split points;
//   3. trims each take (-42 dB) and sets its loudness; if the film would be too long it speeds the voice up
//      by at most 10 percent (pitch kept);
//   4. times every word: whisper.cpp hears the take when whisper-cli and its model are installed, and the
//      pauses inside the take fix where each clause starts (dynamic program); --asr off|<model path>;
//   5. scene length = lead + take + tail; writes src/voice-timing.json (commit it), out/voice-clean.wav
//      (the soundtrack: takes with tidy gaps, -16 LUFS) and out/<name>.srt (subtitles for YouTube);
//   6. prints a table and fails if the film is over the limit.
// ffmpeg is the one inside Remotion (node_modules/@remotion/compositor-*); a system ffmpeg is used only if
// that build lacks a filter this script needs.
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

export const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const FPS = 30;
const SR = 48000;
const LEAD = 0.35; // silence before the voice in a scene: room for the scene's entrance
const TAIL = 0.55; // after the voice: room for the exit
const LEAD_FIRST = 0.7; // the film breathes before the first word
const TAIL_LAST = 3.2; // used only when the last scene of the film is voiced (the end card holds)
const SUB_LINE = 42; // subtitle characters per line, two lines at most
const MAX_TEMPO = 1.1;
const SAY_TEMPO = 0.9; // macOS `say -r 135` is faster than a calm read; slow it like the kit does

const fail = (msg) => {
  console.error(`\nVOICE FAILED: ${msg}\n`);
  process.exit(1);
};
const fmt = (s) => `${Math.floor(s / 60)}:${(s % 60).toFixed(1).padStart(4, '0')}`;

// ---- tools -------------------------------------------------------------------------------------
const NEED = ['silencedetect', 'loudnorm', 'atempo'];
export function findTools() {
  const cands = [];
  const rem = path.join(root, 'node_modules', '@remotion');
  if (fs.existsSync(rem)) {
    for (const d of fs.readdirSync(rem).filter((n) => n.startsWith('compositor-'))) {
      const ex = process.platform === 'win32' ? '.exe' : '';
      const f = path.join(rem, d, `ffmpeg${ex}`);
      const p = path.join(rem, d, `ffprobe${ex}`);
      if (fs.existsSync(f)) cands.push({ ffmpeg: f, ffprobe: p, source: `Remotion (${d})` });
    }
  }
  cands.push({ ffmpeg: 'ffmpeg', ffprobe: 'ffprobe', source: 'system ffmpeg' });
  const problems = [];
  for (const c of cands) {
    const r = spawnSync(c.ffmpeg, ['-hide_banner', '-filters'], { encoding: 'utf8' });
    if (r.error || r.status !== 0) { problems.push(`${c.source}: not runnable`); continue; }
    const missing = NEED.filter((f) => !new RegExp(`\\s${f}\\s`).test(r.stdout));
    if (!missing.length) return c;
    problems.push(`${c.source}: lacks filter ${missing.join(', ')}`);
  }
  fail(`no ffmpeg with the filters this step needs (${NEED.join(', ')}).\n  ${problems.join('\n  ')}\nRun npm ci so Remotion's ffmpeg is installed, or install ffmpeg.`);
}

// ---- inputs ------------------------------------------------------------------------------------
/** The scenes array of src/data.ts (`const baseScenes ... = [ ... ]`), read as plain data. */
export function loadScenes() {
  const src = fs.readFileSync(path.join(root, 'src', 'data.ts'), 'utf8');
  const m = /const\s+baseScenes\b[^=]*=\s*\[/.exec(src);
  if (!m) fail('src/data.ts has no `const baseScenes: SceneSpec[] = [` array (see README, "Reuse the kit").');
  let i = m.index + m[0].length - 1;
  const begin = i;
  let depth = 0;
  for (; i < src.length; i++) {
    const c = src[i];
    if (c === '"' || c === "'" || c === '`') {
      for (i++; src[i] !== c; i++) if (src[i] === '\\') i++;
    } else if (c === '/' && src[i + 1] === '/') i = src.indexOf('\n', i);
    else if (c === '/' && src[i + 1] === '*') i = src.indexOf('*/', i) + 1;
    else if (c === '[') depth++;
    else if (c === ']' && --depth === 0) break;
  }
  return new Function(`return ${src.slice(begin, i + 1)}`)();
}

/** The paragraphs of the spoken script: the blockquote runs under "## The script". */
export function loadScriptParagraphs(file) {
  const lines = fs.readFileSync(file, 'utf8').split(/\r?\n/);
  const paras = [];
  let inScript = false;
  let cur = null;
  for (const l of lines) {
    if (/^## /.test(l)) {
      inScript = /^## The script/i.test(l);
      cur = null;
      continue;
    }
    if (!inScript) continue;
    const q = /^>\s?(.*)$/.exec(l);
    if (q) {
      if (!cur) paras.push((cur = []));
      cur.push(q[1].trim());
    } else cur = null;
  }
  return paras.map((p) => p.join(' ').replace(/\s+/g, ' ').trim());
}
const normWords = (t) => t.toLowerCase().replace(/[‘’]/g, "'").split(/\s+/).map((w) => w.replace(/[^a-z0-9%.']/g, '').replace(/\.+$/, '')).filter(Boolean);

function checkScript(voiced, scriptFile, mode) {
  if (mode === 'off') return;
  const note = mode === 'warn' ? console.warn : (m) => fail(m);
  if (!fs.existsSync(scriptFile)) return note(`the voiceover script ${scriptFile} does not exist`);
  const paras = loadScriptParagraphs(scriptFile);
  if (paras.length !== voiced.length)
    return note(`the script has ${paras.length} paragraphs but src/data.ts has ${voiced.length} voiced scenes (${voiced.map((s) => s.id).join(', ')}). Paragraphs and voiced scenes match in order; make them agree.`);
  voiced.forEach((s, i) => {
    const a = normWords(s.narration);
    const b = normWords(paras[i]);
    let k = 0;
    while (k < a.length && k < b.length && a[k] === b[k]) k++;
    if (k < a.length || k < b.length)
      note(`paragraph ${i + 1} of the script and the narration of scene "${s.id}" in src/data.ts differ at word ${k + 1}: script "${b.slice(Math.max(0, k - 3), k + 4).join(' ')}" vs data.ts "${a.slice(Math.max(0, k - 3), k + 4).join(' ')}". Copy the script text into src/data.ts (or the reverse).`);
  });
}

// ---- audio plumbing ----------------------------------------------------------------------------
let T;
function ff(args, what) {
  const r = spawnSync(T.ffmpeg, ['-hide_banner', '-nostats', ...args], { encoding: 'utf8', maxBuffer: 1 << 28 });
  if (r.status !== 0) fail(`ffmpeg failed (${what}):\n${(r.stderr || r.error?.message || '').split('\n').slice(-8).join('\n')}`);
  return r;
}
const probeDur = (file) => {
  const r = spawnSync(T.ffprobe, ['-v', 'error', '-show_entries', 'format=duration', '-of', 'csv=p=0', file], { encoding: 'utf8' });
  return parseFloat(r.stdout);
};
function readWav(file) {
  const b = fs.readFileSync(file);
  let p = 12;
  let fmtOk = false;
  while (p + 8 <= b.length) {
    const id = b.toString('ascii', p, p + 4);
    const size = b.readUInt32LE(p + 4);
    if (id === 'fmt ') fmtOk = b.readUInt16LE(p + 8) === 1 && b.readUInt16LE(p + 10) === 1 && b.readUInt32LE(p + 12) === SR && b.readUInt16LE(p + 22) === 16;
    if (id === 'data') {
      if (!fmtOk) throw new Error(`${file} is not 48 kHz mono 16-bit PCM`);
      const n = Math.floor(Math.min(size, b.length - p - 8) / 2);
      const out = new Int16Array(n);
      for (let k = 0; k < n; k++) out[k] = b.readInt16LE(p + 8 + 2 * k);
      return out;
    }
    p += 8 + size + (size & 1);
  }
  throw new Error(`${file}: no data chunk`);
}
function writeWav(file, s) {
  const h = Buffer.alloc(44);
  h.write('RIFF', 0); h.writeUInt32LE(36 + s.length * 2, 4); h.write('WAVEfmt ', 8);
  h.writeUInt32LE(16, 16); h.writeUInt16LE(1, 20); h.writeUInt16LE(1, 22); h.writeUInt32LE(SR, 24);
  h.writeUInt32LE(SR * 2, 28); h.writeUInt16LE(2, 32); h.writeUInt16LE(16, 34); h.write('data', 36); h.writeUInt32LE(s.length * 2, 40);
  fs.writeFileSync(file, Buffer.concat([h, Buffer.from(s.buffer, s.byteOffset, s.byteLength)]));
}
const toMono48k = (input, out) => ff(['-y', '-i', input, '-ac', '1', '-ar', String(SR), '-c:a', 'pcm_s16le', out], `decode ${input}`);

function silencesOf(file, noiseDb, minDur) {
  const r = ff(['-i', file, '-af', `silencedetect=noise=${noiseDb}dB:d=${minDur}`, '-f', 'null', '-'], 'silencedetect');
  const out = [];
  let start = null;
  for (const line of r.stderr.split('\n')) {
    const a = /silence_start: (-?[\d.]+)/.exec(line);
    const b = /silence_end: ([\d.]+)/.exec(line);
    if (a) start = Math.max(0, parseFloat(a[1]));
    if (b && start !== null) { out.push({ start, end: parseFloat(b[1]) }); start = null; }
  }
  if (start !== null) out.push({ start, end: probeDur(file) });
  return out;
}

/** First and last time (seconds) in samples[a..b) where the 10 ms level is above `db`. */
function speechEdges(s, a, b, db) {
  const F = SR / 100;
  const thr = Math.pow(10, db / 20) * 32768;
  let first = -1;
  let last = -1;
  for (let p = a; p + F <= b; p += F) {
    let acc = 0;
    for (let k = 0; k < F; k++) acc += s[p + k] * s[p + k];
    if (Math.sqrt(acc / F) > thr) { if (first < 0) first = p; last = p + F; }
  }
  return first < 0 ? null : [first, last];
}

// ---- gaps -> takes -----------------------------------------------------------------------------
function findSpans(srcWav, samples, N, minSilence, splitsFile) {
  const dur = samples.length / SR;
  if (fs.existsSync(splitsFile)) {
    const j = JSON.parse(fs.readFileSync(splitsFile, 'utf8'));
    let spans;
    if (j.spans) spans = j.spans;
    else if (j.splits) {
      const cut = [0, ...j.splits, dur];
      spans = cut.slice(0, -1).map((a, i) => [a, cut[i + 1]]);
    } else fail(`${splitsFile} needs "splits": [t1, t2, ...] (N-1 cut times in seconds) or "spans": [[from, to], ...]`);
    if (spans.length !== N) fail(`${splitsFile} gives ${spans.length} paragraphs but the script has ${N}.`);
    console.log(`Splits: manual, from ${path.basename(splitsFile)}.`);
    return spans.map(([a, b]) => ({ a, b, lo: Math.max(0, a - 0.15), hi: Math.min(dur, b + 0.3) }));
  }
  // Auto: the N-1 longest gaps are the paragraph gaps, if they clearly stand out from every other pause.
  // A number (--min-silence) is the strict rule: every gap at least that long splits.
  let sil;
  if (minSilence === 'auto') {
    const found = silencesOf(srcWav, -38, 1.0).filter((g) => g.start > 0.05 && g.end < dur - 0.05);
    const byLen = [...found].sort((x, y) => y.end - y.start - (x.end - x.start));
    const chosen = byLen.slice(0, N - 1);
    const weakest = chosen.length ? chosen[chosen.length - 1].end - chosen[chosen.length - 1].start : 0;
    const next = byLen[N - 1] ? byLen[N - 1].end - byLen[N - 1].start : 0;
    if (chosen.length === N - 1 && weakest >= next * 1.25) {
      sil = chosen.sort((x, y) => x.start - y.start);
      console.log(`Splits: automatic, the ${N - 1} longest gaps (shortest ${weakest.toFixed(1)} s, next longest pause ${next ? next.toFixed(1) + ' s' : 'none'}).`);
    } else sil = silencesOf(srcWav, -38, 1.5); // ambiguous: fall through to the strict rule and its report
  } else sil = silencesOf(srcWav, -38, minSilence);
  const spans = [];
  let from = 0;
  for (const s of sil) {
    if (s.start - from > 0.5) spans.push({ a: from, b: s.start });
    from = s.end;
  }
  if (dur - from > 0.5) spans.push({ a: from, b: dur });
  if (spans.length !== N) {
    const all = silencesOf(srcWav, -38, 0.6).filter((g) => g.start > 0.3 && g.end < dur - 0.05);
    const gaps = all.map((g) => ({ ...g, len: g.end - g.start }));
    const lens = gaps.map((g) => g.len).sort((x, y) => y - x);
    let hint = '';
    if (lens.length >= N && N > 1) {
      const cut = lens[N - 2];
      if (cut - lens[N - 1] > 0.1) hint = `\nThe ${N - 1} longest gaps are all at least ${cut.toFixed(1)} s and the next is ${lens[N - 1].toFixed(1)} s, so this should split correctly:\n  npm run voice -- --min-silence ${((cut + lens[N - 1]) / 2).toFixed(1)}`;
    }
    fail(
      `found ${spans.length} paragraphs in the recording but the script has ${N}.\n` +
        `${typeof minSilence === 'number' ? `Gaps of ${minSilence} s or more split it;` : 'The longest gaps do not stand clearly apart from the other pauses (a gap of 1.5 s or more splits, as a fallback);'} every gap of 0.6 s or more is listed here:\n` +
        (gaps.map((g) => `  ${g.start.toFixed(1)} s to ${g.end.toFixed(1)} s  (${g.len.toFixed(1)} s)${g.len >= (typeof minSilence === 'number' ? minSilence : 1.5) ? '  <- 1.5 s or more' : ''}`).join('\n') || '  (none)') +
        hint +
        `\nFix: pass --min-silence <seconds> so that exactly ${N - 1} gaps count, or give the cut times yourself in video/voice-splits.json:\n  {"splits": [${Array.from({ length: N - 1 }, (_, i) => `t${i + 1}`).join(', ')}]}   (seconds into the recording, one inside each paragraph gap)`,
    );
  }
  return spans.map((s) => ({ ...s, lo: Math.max(0, s.a - 0.15), hi: Math.min(dur, s.b + 0.3) }));
}

// ---- heard words (local speech recognition) ----------------------------------------------------
// whisper.cpp (`brew install whisper-cpp`, model ggml-large-v3-turbo.bin) hears each take and gives word
// times. Only the times are used, never the heard text: script word i takes the time of the heard word it
// matches (longest common subsequence on letters and digits), so a word the model mishears ("ten" heard as
// "10") is simply unmatched and timed between its neighbors. Without whisper-cli or the model, null.
let ASR;
function findAsr(modelOpt) {
  if (modelOpt === 'off') return null;
  const model = modelOpt ?? path.join(process.env.HOME ?? process.env.USERPROFILE ?? '', '.cache', 'whisper-models', 'ggml-large-v3-turbo.bin');
  if (!fs.existsSync(model)) return null;
  const probe = spawnSync('whisper-cli', ['--help'], { encoding: 'utf8' });
  return probe.error ? null : { bin: 'whisper-cli', model };
}
const wnorm = (w) => w.toLowerCase().replace(/[^a-z0-9]/g, '');
function heardWords(file, ws) {
  if (!ASR) return null;
  const base = file.replace(/\.wav$/, '.asr');
  ff(['-y', '-i', file, '-ar', '16000', '-ac', '1', '-c:a', 'pcm_s16le', `${base}.wav`], 'resample for speech recognition');
  const r = spawnSync(ASR.bin, ['-m', ASR.model, '-f', `${base}.wav`, '-ojf', '-of', base, '-ml', '1', '-sow', '-np', '-l', 'en'], { encoding: 'utf8', maxBuffer: 1 << 26 });
  if (r.status !== 0 || !fs.existsSync(`${base}.json`)) return null;
  const heard = JSON.parse(fs.readFileSync(`${base}.json`, 'utf8'))
    .transcription.map((s) => ({ w: wnorm(s.text), a: s.offsets.from / 1000, e: s.offsets.to / 1000 }))
    .filter((h) => h.w);
  const sw = ws.map(wnorm);
  // longest common subsequence, then walk it back
  const n = sw.length;
  const m = heard.length;
  const L = Array.from({ length: n + 1 }, () => new Int16Array(m + 1));
  for (let i = n - 1; i >= 0; i--) for (let j = m - 1; j >= 0; j--) L[i][j] = sw[i] && sw[i] === heard[j].w ? L[i + 1][j + 1] + 1 : Math.max(L[i + 1][j], L[i][j + 1]);
  const out = new Array(n).fill(null);
  for (let i = 0, j = 0; i < n && j < m; ) {
    if (sw[i] && sw[i] === heard[j].w) { out[i] = [heard[j].a, heard[j].e]; i++; j++; }
    else if (L[i + 1][j] >= L[i][j + 1]) i++;
    else j++;
  }
  const hit = out.filter(Boolean).length;
  return hit >= 0.6 * n ? { times: out, hit } : null;
}

// ---- sentences, subtitles ----------------------------------------------------------------------
const weight =(s) => s.replace(/[^A-Za-z]/g, '').length + 4 * s.replace(/[^0-9]/g, '').length + 5;
function splitSentences(text) {
  return text
    .replace(/U\.S\./g, 'U․S․')
    .split(/(?<=[.!?])\s+(?=["A-Z0-9])/)
    .map((s) => s.replace(/․/g, '.'));
}
/**
 * Word times inside one take, from the pauses in the voice. Every sentence end and every comma is a
 * possible pause; a dynamic program matches them in order to the pauses silencedetect found (close to
 * where the word lengths say they should be, and long), and a boundary with no pause is skipped.
 * Between two matched pauses the words are spread by length. Returns the words' [start, end] in seconds
 * from the take start, plus the sentences with their word ranges.
 */
function alignWords(text, file, D) {
  const ws = text.split(/\s+/);
  const heard = heardWords(file, ws);
  const ht = heard?.times;
  const wt = ws.map(weight);
  const cum = [0];
  wt.forEach((w, i) => cum.push(cum[i] + w));
  const bounds = [];
  ws.forEach((w, i) => {
    if (i === ws.length - 1) return;
    if (/[.?!]["')]?$/.test(w)) bounds.push({ after: i, kind: 'sentence' });
    else if (/[,;:]$/.test(w)) bounds.push({ after: i, kind: 'clause' });
  });
  // A breath splits one pause into pieces a few hundredths apart; join pieces under 0.1 s apart.
  const sil = silencesOf(file, -34, 0.14)
    .reduce((acc, g) => {
      const last = acc[acc.length - 1];
      if (last && g.start - last.end < 0.1) last.end = g.end;
      else acc.push({ ...g });
      return acc;
    }, [])
    .map((g) => ({ ...g, mid: (g.start + g.end) / 2, dur: g.end - g.start }))
    .filter((g) => g.start > 0.2 && g.end < D - 0.2);
  // Where each pause should be if the pace were even, counting the pauses themselves (a sentence end is
  // about 12 length units of silence, a comma about 5).
  const PAUSE = { sentence: 12, clause: 5 };
  const pw = ws.map((w, i) => (i === ws.length - 1 ? 0 : /[.?!]["')]?$/.test(w) ? PAUSE.sentence : /[,;:]$/.test(w) ? PAUSE.clause : 0));
  const pcum = [0];
  pw.forEach((p, i) => pcum.push(pcum[i] + p));
  const totalUnits = cum[ws.length] + pcum[ws.length];
  // With heard words the pause is expected where the heard word before it ends; that is far closer than the
  // even pace, so distance weighs more.
  const expect = bounds.map((b) =>
    ht?.[b.after] && ht[b.after + 1] ? (ht[b.after][1] + ht[b.after + 1][0]) / 2 : (D * (cum[b.after + 1] + pcum[b.after] + pw[b.after] / 2)) / totalUnits,
  );
  const SKIP = { sentence: 1.2, clause: 0.2 };
  // Distance in seconds from where the pause is expected is the main cost; a longer pause is a better candidate.
  // Heard word edges can be about 0.4 s off, so with heard words the distance is to the nearest edge of the
  // pause, and a pause that close always beats skipping the boundary.
  const cost = ht
    ? (k, j) => Math.max(0, sil[j].start - expect[k], expect[k] - sil[j].end) * 2.5 - Math.min(sil[j].dur, 0.8) * 1.2 - 0.3
    : (k, j) => Math.abs(sil[j].mid - expect[k]) * 0.8 - Math.min(sil[j].dur, 0.8) * 1.2;
  let layer = new Map([[-1, { c: 0, pick: [] }]]);
  bounds.forEach((b, k) => {
    const next = new Map();
    const put = (j, c, pick) => (!next.has(j) || next.get(j).c > c) && next.set(j, { c, pick });
    for (const [last, st] of layer) {
      put(last, st.c + SKIP[b.kind], [...st.pick, null]);
      for (let j = last + 1; j < sil.length; j++) put(j, st.c + cost(k, j), [...st.pick, j]);
    }
    layer = next;
  });
  const best = [...layer.values()].sort((a, b) => a.c - b.c)[0] ?? { pick: [] };
  // Runs of words with no matched pause inside: [w0, w1) between speech start/end and matched pauses.
  const runs = [];
  let w0 = 0;
  let t0 = 0.06;
  bounds.forEach((b, k) => {
    const j = best.pick[k];
    if (j === null) return;
    runs.push({ w0, w1: b.after + 1, start: t0, end: sil[j].start });
    w0 = b.after + 1;
    t0 = sil[j].end;
  });
  runs.push({ w0, w1: ws.length, start: t0, end: Math.max(t0 + 0.1, D - 0.12) });
  // Inside a run, heard word starts are anchors (kept in order and inside the run); the words between two
  // anchors are spread by length.
  const words = new Array(ws.length);
  for (const r of runs) {
    const anchors = [[r.w0, r.start]];
    for (let i = r.w0 + 1; i < r.w1; i++) {
      // the model often starts a word at the end of the word before, inside the pause: move it to the pause end
      let a = ht?.[i]?.[0];
      const inPause = a === undefined ? null : sil.find((g) => a >= g.start - 0.02 && a < g.end);
      if (inPause) a = inPause.end;
      const prev = anchors[anchors.length - 1];
      if (a !== undefined && a > prev[1] + 0.04 * (i - prev[0]) && a < r.end - 0.04 * (r.w1 - i)) anchors.push([i, a]);
    }
    anchors.push([r.w1, r.end]);
    for (let q = 0; q + 1 < anchors.length; q++) {
      const [i0, t0] = anchors[q];
      const [i1, t1] = anchors[q + 1];
      const sum = cum[i1] - cum[i0];
      for (let i = i0; i < i1; i++) words[i] = [t0 + ((cum[i] - cum[i0]) / sum) * (t1 - t0), t0 + ((cum[i + 1] - cum[i0]) / sum) * (t1 - t0)];
    }
  }
  const sents = [];
  let s0 = 0;
  ws.forEach((w, i) => {
    if (i === ws.length - 1 || /[.?!]["')]?$/.test(w)) {
      sents.push({ text: ws.slice(s0, i + 1).join(' '), start: words[s0][0], end: words[i][1], w0: s0, w1: i + 1, paused: s0 === 0 || best.pick[bounds.findIndex((b) => b.after === s0 - 1)] !== null });
      s0 = i + 1;
    }
  });
  return { words, sents, heard: heard?.hit ?? 0 };
}

function breakAt(text, limit) {
  const mid = text.length / 2;
  let best = -1;
  let bestScore = Infinity;
  for (let i = 1; i < text.length - 1; i++) {
    if (text[i] !== ' ') continue;
    if (i > limit || text.length - i - 1 > limit) continue;
    const score = Math.abs(i - mid) - (/[,;:.]/.test(text[i - 1]) ? 9 : 0);
    if (score < bestScore) [best, bestScore] = [i, score];
  }
  if (best < 0) best = text.lastIndexOf(' ', Math.floor(mid)) > 0 ? text.lastIndexOf(' ', Math.floor(mid)) : Math.floor(mid);
  return [text.slice(0, best).trim(), text.slice(best + 1).trim()];
}
function chunks(text) {
  if (text.length <= SUB_LINE * 2 - 6) return [text];
  const [a, b] = breakAt(text, Infinity);
  return [...chunks(a), ...chunks(b)];
}
const lines = (text) => (text.length <= SUB_LINE ? [text] : breakAt(text, SUB_LINE + 4));
const stamp = (t) => {
  const ms = Math.round(t * 1000);
  const p = (v, n = 2) => String(v).padStart(n, '0');
  return `${p(Math.floor(ms / 3600000))}:${p(Math.floor(ms / 60000) % 60)}:${p(Math.floor(ms / 1000) % 60)},${p(ms % 1000, 3)}`;
};

// ---- placeholder voice -------------------------------------------------------------------------
function sayTakes(paragraphs, dir) {
  fs.mkdirSync(dir, { recursive: true });
  return paragraphs.map((text, i) => {
    const wav = path.join(dir, `say${i + 1}.wav`);
    fs.rmSync(wav, { force: true });
    if (process.platform === 'darwin') {
      // `say` sometimes writes the file and then never exits: give it a deadline and judge by the file.
      // WAVE output, because Remotion's ffmpeg cannot read AIFF.
      for (let attempt = 0; ; attempt++) {
        fs.rmSync(wav, { force: true });
        const r = spawnSync('say', ['-v', 'Samantha', '-r', '135', '--file-format=WAVE', '--data-format=LEI16@22050', '-o', wav, text], { timeout: 25000, killSignal: 'SIGKILL' });
        if (fs.existsSync(wav) && fs.statSync(wav).size > 20000 && (r.status === 0 || r.error?.code === 'ETIMEDOUT')) break;
        if (attempt >= 2) fail(`say could not produce ${wav}`);
      }
    } else if (process.platform === 'win32') {
      const txt = path.join(dir, `say${i + 1}.txt`);
      fs.writeFileSync(txt, text);
      const ps = `Add-Type -AssemblyName System.Speech; $s = New-Object System.Speech.Synthesis.SpeechSynthesizer; $s.Rate = -1; $s.SetOutputToWaveFile('${wav}'); $s.Speak([IO.File]::ReadAllText('${txt}')); $s.Dispose()`;
      const r = spawnSync('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command', ps], { encoding: 'utf8' });
      if (r.status !== 0 || !fs.existsSync(wav)) fail(`System.Speech could not produce ${wav}: ${r.stderr}`);
    } else fail('--say needs macOS (say) or Windows (System.Speech). On other systems provide voiceover.mp3.');
    return wav;
  });
}


// ---- final level -------------------------------------------------------------------------------
const TARGET_I = -16; // LUFS integrated (hackathon-kit docs/patterns/submission-video.md)
const TARGET_TP = -1.5; // dB true peak
/** Integrated loudness and true peak of a wav, measured by loudnorm's analysis pass (this ffmpeg has no ebur128). */
function measure(file) {
  const r = ff(['-i', file, '-af', `loudnorm=I=${TARGET_I}:TP=${TARGET_TP}:LRA=11:print_format=json`, '-f', 'null', '-'], 'loudness measurement');
  const j = JSON.parse(r.stderr.slice(r.stderr.lastIndexOf('{'), r.stderr.lastIndexOf('}') + 1));
  return { i: parseFloat(j.input_i), tp: parseFloat(j.input_tp) };
}
/**
 * Gain, then a look-ahead peak limiter (sliding minimum of the needed gain, smoothed by a moving average of
 * the same length, so no sample ends above the ceiling and the gain moves in 5 ms ramps).
 * Speech with a high crest factor cannot reach -16 LUFS under -1.5 dB true peak by gain alone, and
 * loudnorm's own linear mode refuses to (it stays at about -18); this ffmpeg has no alimiter.
 */
function gainLimit(src, gainDb, ceilingDb) {
  const n = src.length;
  const g = Math.pow(10, gainDb / 20);
  const ceil = Math.pow(10, ceilingDb / 20) * 32768;
  const need = new Float64Array(n);
  for (let k = 0; k < n; k++) { const v = Math.abs(src[k] * g); need[k] = v > ceil ? ceil / v : 1; }
  const L = Math.round(0.005 * SR);
  const m = new Float64Array(n);
  const dq = new Int32Array(n);
  let h = 0, t = 0;
  for (let k = n - 1; k >= 0; k--) { // m[k] = min(need[k .. k+L-1])
    while (t > h && need[dq[t - 1]] >= need[k]) t--;
    dq[t++] = k;
    while (dq[h] >= k + L) h++;
    m[k] = need[dq[h]];
  }
  const out = new Int16Array(n);
  let acc = L; // the L ramp positions before the start count as gain 1
  for (let k = 0; k < n; k++) {
    acc += m[k] - (k >= L ? m[k - L] : 1);
    const s = acc / L;
    out[k] = Math.max(-32768, Math.min(32767, Math.round(src[k] * g * Math.min(1, s))));
  }
  return out;
}
/** Writes the soundtrack at -16 LUFS integrated and at most -1.5 dB true peak: measure, adjust, limit, repeat. */
function finalMix(audio, outFile, tryFile) {
  let gain = 0;
  let ceiling = TARGET_TP - 0.9;
  writeWav(tryFile, audio);
  const first = measure(tryFile);
  gain = TARGET_I - first.i;
  let m = first;
  for (let pass = 0; pass < 8; pass++) {
    writeWav(tryFile, gainLimit(audio, gain, ceiling));
    m = measure(tryFile);
    const eI = TARGET_I - m.i;
    const eTP = m.tp - TARGET_TP;
    if (process.env.VOICE_DEBUG) console.log(`  level pass ${pass}: gain ${gain.toFixed(2)} dB, ceiling ${ceiling.toFixed(2)} dB -> ${m.i.toFixed(2)} LUFS, true peak ${m.tp.toFixed(2)} dB`);
    if (Math.abs(eI) <= 0.15 && eTP <= 0 && eTP > -0.6) break;
    if (eTP > 0) ceiling -= eTP + 0.05;
    else if (eTP < -0.6) ceiling += Math.min(0.5, -eTP - 0.3);
    gain += eI * 1.5; // the limiter takes back part of every step, so overshoot a little
  }
  if (Math.abs(TARGET_I - m.i) > 0.3 || m.tp > TARGET_TP) fail(`could not set the final level: ${m.i.toFixed(2)} LUFS, true peak ${m.tp.toFixed(2)} dB (target ${TARGET_I} LUFS, ${TARGET_TP} dB).`);
  fs.copyFileSync(tryFile, outFile);
  return m;
}

// ---- main --------------------------------------------------------------------------------------
async function main() {
  const argv = process.argv.slice(2);
  const opt = (name) => { const i = argv.indexOf(name); return i >= 0 ? argv[i + 1] : undefined; };
  const cfg = JSON.parse(fs.readFileSync(path.join(root, 'kit.config.json'), 'utf8'));
  const vcfg = cfg.voice ?? {};
  const say = argv.includes('--say');
  const minArg = opt('--min-silence') ?? vcfg.minSilence ?? 'auto';
  const minSilence = minArg === 'auto' ? 'auto' : Number(minArg);
  const limit = Number(opt('--limit') ?? process.env.FILM_LIMIT ?? vcfg.limit ?? 178);
  const scriptCheck = opt('--script-check') ?? vcfg.scriptCheck ?? 'error';
  const scriptFile = path.resolve(root, vcfg.script ?? '../docs/voiceover-script.md');
  const input = path.resolve(root, opt('--input') ?? cfg.voiceover ?? 'voiceover.mp3');
  const splitsFile = path.join(root, vcfg.splits ?? 'voice-splits.json');
  const timingFile = path.join(root, 'src', 'voice-timing.json');
  const outDir = path.join(root, 'out');
  const work = path.join(outDir, 'voice');
  const cleanWav = path.join(outDir, 'voice-clean.wav');
  const name = path.basename(cfg.output, path.extname(cfg.output));

  const writeTiming = (obj) => {
    const text = JSON.stringify(obj, null, 1) + '\n';
    if (!fs.existsSync(timingFile) || fs.readFileSync(timingFile, 'utf8') !== text) fs.writeFileSync(timingFile, text);
  };

  if (!say && !fs.existsSync(input)) {
    writeTiming({});
    fs.rmSync(cleanWav, { force: true });
    console.log(`voice: no ${path.relative(root, input)} yet. Scene times come from src/data.ts, words are timed by estimate, captions are burned in.`);
    return;
  }

  T = findTools();
  console.log(`voice: ffmpeg from ${T.source}`);
  ASR = say ? null : findAsr(opt('--asr') ?? vcfg.asr);
  const base = loadScenes();
  const voiced = base.filter((s) => s.narration.trim());
  const N = voiced.length;
  checkScript(voiced, scriptFile, scriptCheck);
  const words = voiced.reduce((a, s) => a + s.narration.trim().split(/\s+/).length, 0);
  console.log(`voice: ${N} voiced scenes, ${words} words, mode ${say ? 'placeholder voice' : `recording ${path.relative(root, input)}`}`);
  fs.rmSync(work, { recursive: true, force: true });
  fs.mkdirSync(path.join(work, 'takes'), { recursive: true });

  // 1. the raw takes: [{ samples, recFrom }]
  const raw = [];
  if (say) {
    const wavs = sayTakes(voiced.map((s) => s.narration.trim()), work);
    wavs.forEach((w, i) => {
      const out = path.join(work, `src${i + 1}.wav`);
      toMono48k(w, out);
      const s = readWav(out);
      const e = speechEdges(s, 0, s.length, -42);
      if (!e) fail(`the placeholder voice for "${voiced[i].id}" is silent`);
      const a = Math.max(0, e[0] - 0.06 * SR);
      const b = Math.min(s.length, e[1] + 0.12 * SR);
      raw.push({ samples: s.slice(a, b), recFrom: a / SR, recTo: b / SR });
    });
  } else {
    const srcWav = path.join(work, 'source.wav');
    toMono48k(input, srcWav);
    const all = readWav(srcWav);
    const spans = findSpans(srcWav, all, N, minSilence, splitsFile);
    spans.forEach((sp, i) => {
      const e = speechEdges(all, Math.floor(sp.lo * SR), Math.floor(sp.hi * SR), -42);
      if (!e) fail(`paragraph ${i + 1} (${voiced[i].id}, ${sp.a.toFixed(1)} s to ${sp.b.toFixed(1)} s) has no speech above -42 dB; the recording is too quiet or the split is wrong.`);
      const a = Math.max(Math.floor(sp.lo * SR), e[0] - Math.round(0.06 * SR));
      const b = Math.min(Math.floor(sp.hi * SR), e[1] + Math.round(0.12 * SR));
      raw.push({ samples: all.slice(a, b), recFrom: a / SR, recTo: b / SR });
    });
  }

  // 2. loudness per take (-18 LUFS), then the tempo; shortened if the film runs over
  const lastVoicedIdx = base.map((s) => !!s.narration.trim()).lastIndexOf(true);
  const lastIsFilmEnd = lastVoicedIdx === base.length - 1;
  const leadOf = (k) => (k === 0 ? LEAD_FIRST : LEAD);
  const tailOf = (k) => (k === N - 1 && lastIsFilmEnd ? TAIL_LAST : TAIL);
  const silentSec = base.filter((s) => !s.narration.trim()).reduce((a, s) => a + (Math.round(s.end * FPS) - Math.round(s.start * FPS)) / FPS, 0);
  const pads = voiced.reduce((a, _, k) => a + leadOf(k) + tailOf(k), 0) + silentSec;
  const gains = raw.map((t, i) => {
    const f = path.join(work, 'takes', `raw${i + 1}.wav`);
    writeWav(f, t.samples);
    const r = ff(['-i', f, '-af', 'loudnorm=I=-18:TP=-2:LRA=11:print_format=json', '-f', 'null', '-'], `loudness of take ${i + 1}`);
    const j = JSON.parse(r.stderr.slice(r.stderr.lastIndexOf('{'), r.stderr.lastIndexOf('}') + 1));
    let g = Math.max(-20, Math.min(20, -18 - parseFloat(j.input_i)));
    let peak = 1;
    for (const v of t.samples) peak = Math.max(peak, Math.abs(v));
    g = Math.min(g, 20 * Math.log10((0.89 * 32767) / peak));
    return g;
  });
  const render = (tempo) =>
    raw.map((t, i) => {
      const f = path.join(work, 'takes', `raw${i + 1}.wav`);
      const o = path.join(work, 'takes', `p${i + 1}.wav`);
      const af = [`volume=${gains[i].toFixed(2)}dB`, Math.abs(tempo - 1) > 0.001 ? `atempo=${tempo.toFixed(4)}` : null].filter(Boolean).join(',');
      ff(['-y', '-i', f, '-af', af, '-ar', String(SR), '-ac', '1', '-c:a', 'pcm_s16le', o], `take ${i + 1}`);
      return { file: o, samples: readWav(o) };
    });
  let tempo = say && process.platform === 'darwin' ? SAY_TEMPO : 1;
  let takes = render(tempo);
  let sum = takes.reduce((a, t) => a + t.samples.length / SR, 0);
  const FIT = limit - 4;
  const fitNote = [];
  if (sum + pads > FIT) {
    const need = (tempo * sum) / (FIT - pads);
    tempo = Math.min(MAX_TEMPO, need);
    fitNote.push(`The voice runs ${fmt(sum + pads)}. Speeding it up by ${((tempo - 1) * 100).toFixed(1)}% (pitch kept) to fit.`);
    takes = render(tempo);
    sum = takes.reduce((a, t) => a + t.samples.length / SR, 0);
  }

  // 3. scene frames and the timeline
  const frames = [];
  let k = 0;
  base.forEach((s) => {
    if (s.narration.trim()) {
      const d = takes[k].samples.length / SR;
      frames.push(Math.round((leadOf(k) + d + tailOf(k)) * FPS));
      k++;
    } else frames.push(Math.round(s.end * FPS) - Math.round(s.start * FPS));
  });
  const totalFrames = frames.reduce((a, b) => a + b, 0);
  const total = totalFrames / FPS;

  // 4. sentence times, subtitle cues, scenes
  const scenesOut = {};
  const cues = [];
  const audio = new Int16Array(Math.round(total * SR));
  let cursor = 0;
  const rows = [];
  let heardCount = 0;
  k = 0;
  base.forEach((s, idx) => {
    const startF = cursor;
    cursor += frames[idx];
    const t0 = startF / FPS;
    const t1 = cursor / FPS;
    if (!s.narration.trim()) {
      scenesOut[s.id] = { start: t0, end: t1, narration: '', sentences: [], cues: [] };
      rows.push({ id: s.id, orig: s.start, voice: 0, scene: t1 - t0, words: 0 });
      return;
    }
    const take = takes[k];
    const D = take.samples.length / SR;
    const L = leadOf(k);
    const text = s.narration.trim();
    const { words: wtimes, sents, heard } = alignWords(text, take.file, D);
    heardCount += heard;
    const myCues = [];
    let wi = 0;
    for (const se of sents) {
      for (const c of chunks(se.text)) {
        const n = c.split(/\s+/).length;
        myCues.push({ start: t0 + L + wtimes[wi][0], end: t0 + L + wtimes[wi + n - 1][1], lines: lines(c) });
        wi += n;
      }
    }
    cues.push(...myCues);
    audio.set(take.samples, Math.round((t0 + L) * SR));
    const sentNotes = 0;
    scenesOut[s.id] = {
      start: t0,
      end: t1,
      narration: text,
      lead: L,
      take: +D.toFixed(3),
      rec: { from: +raw[k].recFrom.toFixed(3), to: +raw[k].recTo.toFixed(3) },
      words: wtimes.map(([a, e]) => [+(L + a).toFixed(3), +(L + e).toFixed(3)]),
      sentences: sents.map((x) => ({ text: x.text, start: +(L + x.start).toFixed(3), end: +(L + x.end).toFixed(3), w0: x.w0, w1: x.w1 })),
      cues: myCues,
    };
    rows.push({ id: s.id, orig: s.start, voice: D, scene: t1 - t0, words: text.split(/\s+/).length, est: sentNotes });
    k++;
  });
  cues.forEach((c, i) => {
    const next = cues[i + 1];
    const hold = next && next.start - c.end < 0.7 ? next.start : c.end + 0.3;
    c.end = Math.max(c.start + 0.7, hold);
    if (next) c.end = Math.min(c.end, next.start);
    c.end = Math.min(c.end, total);
  });
  for (const sc of Object.values(scenesOut)) {
    sc.cues = sc.cues.map((c) => ({ start: Math.round(c.start * FPS) / FPS, end: Math.round(c.end * FPS) / FPS, lines: c.lines }));
  }
  const flat = Object.values(scenesOut).flatMap((s) => s.cues);
  for (const c of flat) if (c.lines.length > 2) fail(`subtitle over two lines: ${c.lines.join(' / ')}`);
  console.log(
    heardCount
      ? `voice: word times from speech recognition (${heardCount} of ${words} script words heard) and the pauses`
      : `voice: word times from the pauses only${say ? '' : ' (no whisper-cli or model; see "Caption timing" in video/README.md)'}`,
  );

  // 5. table and the length check
  console.log('\n  scene          script   new start   voice    scene    words');
  rows.forEach((r, i) => {
    const st = Object.values(scenesOut)[i].start;
    console.log(`  ${r.id.padEnd(13)} ${fmt(r.orig).padStart(7)}   ${fmt(st).padStart(7)}   ${r.voice ? r.voice.toFixed(1).padStart(5) + ' s' : '    - '}  ${r.scene.toFixed(1).padStart(5)} s  ${String(r.words).padStart(5)}`);
  });
  console.log(`  film ${fmt(total)} (${total.toFixed(1)} s), limit ${fmt(limit)}${tempo > 1.001 ? `, voice sped up ${((tempo - 1) * 100).toFixed(1)}%` : ''}`);
  fitNote.forEach((n) => console.log(`  NOTE: ${n}`));
  rows.filter((r) => r.est).forEach((r) => console.log(`  note: ${r.id} has ${r.est} sentence(s) with no clear pause before them; their start is estimated.`));
  if (total > limit)
    fail(`the film would run ${fmt(total)}, ${(total - limit).toFixed(1)} s over the ${fmt(limit)} limit, even after a ${((tempo - 1) * 100).toFixed(0)}% speed-up.\nRe-read the longest scenes above a little quicker, or cut a sentence (in the script and in src/data.ts).`);

  // 6. outputs: soundtrack at -16 LUFS, subtitles, timing
  const finalLevel = finalMix(audio, cleanWav, path.join(work, 'final-try.wav'));
  const srt = path.join(outDir, `${name}.srt`);
  fs.writeFileSync(srt, flat.map((c, i) => `${i + 1}\n${stamp(c.start)} --> ${stamp(c.end)}\n${c.lines.join('\n')}\n`).join('\n'));
  writeTiming({ mode: say ? 'placeholder' : 'recording', fps: FPS, tempo: +tempo.toFixed(4), totalSeconds: +total.toFixed(3), scenes: scenesOut });
  console.log(`voice: wrote src/voice-timing.json, ${path.relative(root, cleanWav)} (${fmt(probeDur(cleanWav))}, ${finalLevel.i.toFixed(1)} LUFS integrated, true peak ${finalLevel.tp.toFixed(1)} dB), ${path.relative(root, srt)} (${flat.length} subtitle cues).`);
  if (say) console.log('voice: this is the PLACEHOLDER voice. Do not commit src/voice-timing.json until the real recording has been processed.');
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) await main();
