// Windows only, for testing the voice step without a human: builds ONE recording of the narration in
// src/data.ts from Windows System.Speech, laid out like a real take, with word times known exactly.
// Every word is synthesized on its own and placed by this script, so the truth is by construction:
//   - about 0.07 s between words, 0.55 s after a sentence, 0.25 s after a comma;
//   - 0.5 s extra pauses inside a few sentences (paragraphs 2 and 4);
//   - paragraph 4 read slowly (synthesizer rate -1 against +3, pauses 1.3 times longer);
//   - about 2 s of silence between paragraphs, 1.2 s before the first and 1.5 s after the last;
//   - room noise at about -62 dBFS.
//   node scripts/dev/make-test-voice.mjs [outDir=out/test-voice]
// Writes <outDir>/test.mp3 (made with Remotion's ffmpeg) and <outDir>/truth.json. Nothing here is committed.
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { findTools, loadScenes, root } from '../voice.mjs';

const outDir = path.resolve(root, process.argv[2] ?? 'out/test-voice');
fs.rmSync(outDir, { recursive: true, force: true });
fs.mkdirSync(outDir, { recursive: true });
const T = findTools();
const voiced = loadScenes().filter((s) => s.narration.trim());
const SLOW = Number(process.env.SLOW_PARAGRAPH ?? 3);
const GAP = Number(process.env.GAP ?? 2.0);
const SR = 44100;
// How the synthesizer is told to say names it would otherwise spell out.
const SPOKEN = [[/^Budgetd/, 'budget dee'], [/^QNX/, 'Q N X'], [/^QEMU/, 'kemu'], [/^KVM/, 'K V M'], [/^AI$/, 'A I'], [/^8\.0/, 'eight point zero'], [/^2909/, 'twenty nine oh nine']];
const spoken = (w) => { for (const [re, to] of SPOKEN) if (re.test(w)) return w.replace(re, to); return w; };

function wavData(file) {
  const b = fs.readFileSync(file);
  let p = 12;
  while (p + 8 <= b.length) {
    const id = b.toString('ascii', p, p + 4);
    const size = b.readUInt32LE(p + 4);
    if (id === 'data') return new Int16Array(b.subarray(p + 8, p + 8 + Math.min(size, b.length - p - 8)).buffer.slice(b.byteOffset + p + 8, b.byteOffset + p + 8 + Math.min(size, b.length - p - 8)));
    p += 8 + size + (size & 1);
  }
  throw new Error(`no data in ${file}`);
}
/** Cut the quiet edges (below -45 dB in 5 ms frames), keeping 8 ms. Returns the speech only. */
function trim(s) {
  const F = Math.round(SR * 0.005);
  const thr = Math.pow(10, -45 / 20) * 32768;
  const loud = (p) => { let a = 0; for (let k = 0; k < F && p + k < s.length; k++) a += s[p + k] * s[p + k]; return Math.sqrt(a / F) > thr; };
  let a = 0; while (a < s.length && !loud(a)) a += F;
  let b = s.length - F; while (b > a && !loud(b)) b -= F;
  const m = Math.round(SR * 0.008);
  return s.slice(Math.max(0, a - m), Math.min(s.length, b + F + m));
}

// 1. synthesize every distinct (word, rate) once
const jobs = new Map();
const paraWords = voiced.map((s, i) => s.narration.trim().split(/\s+/).map((w) => ({ w, text: spoken(w).replace(/[.,;:?!]+$/, ''), rate: i === SLOW ? -1 : 3 })));
for (const pw of paraWords) for (const x of pw) jobs.set(`${x.rate}|${x.text}`, null);
const clips = new Map();
for (const rate of [3, -1]) {
  const items = [...jobs.keys()].filter((k) => k.startsWith(`${rate}|`)).map((k) => k.slice(String(rate).length + 1));
  if (!items.length) continue;
  const dir = path.join(outDir, `r${rate}`);
  fs.mkdirSync(dir, { recursive: true });
  fs.writeFileSync(path.join(dir, 'spec.json'), JSON.stringify({ rate, items }));
  const r = spawnSync('powershell.exe', ['-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-File', path.join(root, 'scripts', 'dev', 'tts-win.ps1'), path.join(dir, 'spec.json'), dir], { encoding: 'utf8' });
  if (r.status !== 0) throw new Error(`tts failed: ${r.stderr}`);
  items.forEach((t, k) => clips.set(`${rate}|${t}`, trim(wavData(path.join(dir, `w${k}.wav`)))));
}

// 2. lay the paragraphs out
const parts = [];
let n = 0; // samples so far
const put = (s) => { parts.push(s); n += s.length; };
const silence = (sec) => put(new Int16Array(Math.round(sec * SR)));
silence(1.2);
const truth = { paragraphs: [] };
voiced.forEach((s, i) => {
  const slow = i === SLOW;
  const stretch = slow ? 1.3 : 1;
  const words = paraWords[i];
  const breakAfter = [];
  if (i === 1 || i === 3) words.forEach((x, k) => { if (/,$/.test(x.w) && breakAfter.length < 2 && k > 4) breakAfter.push(k); });
  const first = n / SR;
  const out = [];
  words.forEach((x, k) => {
    const clip = clips.get(`${x.rate}|${x.text}`);
    out.push({ w: x.w, t: +(n / SR).toFixed(4) });
    put(clip);
    let gap = 0.07;
    if (/[.?!]$/.test(x.w)) gap = 0.55 * stretch;
    else if (/[,;:]$/.test(x.w)) gap = 0.25 * stretch;
    if (breakAfter.includes(k)) gap += 0.5;
    if (k < words.length - 1) silence(gap);
  });
  truth.paragraphs.push({ id: s.id, offset: +first.toFixed(3), length: +(n / SR - first).toFixed(3), breakAfter, slow, words: out });
  if (i < voiced.length - 1) silence(GAP);
});
silence(1.5);

// 3. room noise, one file
const all = new Int16Array(n);
let at = 0;
for (const p of parts) { all.set(p, at); at += p.length; }
let seed = 12345;
for (let k = 0; k < all.length; k++) {
  seed = (seed * 1103515245 + 12345) & 0x7fffffff;
  all[k] = Math.max(-32768, Math.min(32767, all[k] + (((seed >> 8) % 41) - 20)));
}
const h = Buffer.alloc(44);
h.write('RIFF', 0); h.writeUInt32LE(36 + all.length * 2, 4); h.write('WAVEfmt ', 8); h.writeUInt32LE(16, 16); h.writeUInt16LE(1, 20); h.writeUInt16LE(1, 22);
h.writeUInt32LE(SR, 24); h.writeUInt32LE(SR * 2, 28); h.writeUInt16LE(2, 32); h.writeUInt16LE(16, 34); h.write('data', 36); h.writeUInt32LE(all.length * 2, 40);
const full = path.join(outDir, 'test.wav');
fs.writeFileSync(full, Buffer.concat([h, Buffer.from(all.buffer)]));
const mp3 = path.join(outDir, 'test.mp3');
const r = spawnSync(T.ffmpeg, ['-y', '-v', 'error', '-i', full, '-c:a', 'libmp3lame', '-q:a', '4', mp3], { encoding: 'utf8' });
if (r.status !== 0) throw new Error(r.stderr);
truth.totalSeconds = +(n / SR).toFixed(3);
fs.writeFileSync(path.join(outDir, 'truth.json'), JSON.stringify(truth, null, 1));
console.log(`test recording: ${mp3} (${truth.totalSeconds} s), ${voiced.length} paragraphs, slowed paragraph ${voiced[SLOW]?.id}`);
