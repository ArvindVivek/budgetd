// Windows test harness: compares what the voice step measured with the synthesizer's own word times.
//   node scripts/dev/check-voice.mjs [truth.json=out/test-voice/truth.json]
// Reports: split accuracy, word-time error (the times cue() uses), subtitle start error, longest silences.
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import { build } from 'esbuild';
import { findTools, root } from '../voice.mjs';

const truth = JSON.parse(fs.readFileSync(path.resolve(root, process.argv[2] ?? 'out/test-voice/truth.json'), 'utf8'));
const timing = JSON.parse(fs.readFileSync(path.join(root, 'src', 'voice-timing.json'), 'utf8'));
const cfg = JSON.parse(fs.readFileSync(path.join(root, 'kit.config.json'), 'utf8'));
const tmp = path.join(root, 'out', 'check-timing.mjs');
await build({ entryPoints: [path.join(root, 'src', 'kit', 'timing.ts')], bundle: true, format: 'esm', platform: 'node', packages: 'external', outfile: tmp, logLevel: 'error' });
const { wordTimes } = await import(pathToFileURL(tmp).href);
const stat = (a) => {
  const s = [...a].map(Math.abs).sort((x, y) => x - y);
  return { median: s[Math.floor(s.length / 2)], p90: s[Math.floor(s.length * 0.9)], max: s[s.length - 1], n: s.length };
};
const f = (x) => x.toFixed(3);

// Splits
console.log('Split accuracy (the take must lie inside the true paragraph, plus its speech edges):');
const ids = Object.keys(timing.scenes).filter((k) => timing.scenes[k].rec);
ids.forEach((id, i) => {
  const p = truth.paragraphs.find((x) => x.id === id);
  const r = timing.scenes[id].rec;
  console.log(`  ${id.padEnd(8)} take ${f(r.from)}-${f(r.to)}  truth speech ${f(p.offset)}-${f(p.offset + p.length)}  head margin ${f(p.offset - r.from)}  tail margin ${f(r.to - (p.offset + p.length))}`);
});

// Word times
const errs = [];
const perScene = [];
const allClean = [];
for (const id of ids) {
  const p = truth.paragraphs.find((x) => x.id === id);
  const sc = timing.scenes[id];
  const spec = { id, narration: sc.narration, start: sc.start, end: sc.end, sentences: sc.sentences, label: '' };
  const wt = sc.words.map((w) => w[0]);
  const mine = [];
  p.words.forEach((w, k) => {
    const truthClean = sc.lead + (w.t - sc.rec.from) / timing.tempo; // seconds from scene start
    allClean.push(sc.start + truthClean);
    mine.push(wt[k] - truthClean);
  });
  errs.push(...mine);
  perScene.push([id, stat(mine)]);
}
const all = stat(errs);
console.log('\nWord start error, seconds (aligned minus synthesizer truth):');
perScene.forEach(([id, s]) => console.log(`  ${id.padEnd(8)} median ${f(s.median)}  p90 ${f(s.p90)}  max ${f(s.max)}  (${s.n} words)`));
console.log(`  ALL      median ${f(all.median)}  p90 ${f(all.p90)}  max ${f(all.max)}  (${all.n} words)`);

// Subtitles
const name = path.basename(cfg.output, path.extname(cfg.output));
const srt = fs.readFileSync(path.join(root, 'out', `${name}.srt`), 'utf8').trim().split(/\r?\n\r?\n/);
let wi = 0;
const ce = [];
const toSec = (t) => { const m = /(\d+):(\d+):(\d+),(\d+)/.exec(t); return +m[1] * 3600 + +m[2] * 60 + +m[3] + +m[4] / 1000; };
const worst = [];
for (const blk of srt) {
  const ls = blk.split(/\r?\n/);
  const [a] = ls[1].split(' --> ').map(toSec);
  const text = ls.slice(2).join(' ');
  const n = text.split(/\s+/).length;
  const e = a - allClean[wi];
  ce.push(e);
  worst.push([Math.abs(e), text.slice(0, 40), a]);
  wi += n;
}
const cs = stat(ce);
console.log(`\nSubtitle cue start vs the spoken first word of the cue: ${srt.length} cues, median ${f(cs.median)}  p90 ${f(cs.p90)}  max ${f(cs.max)}  (words consumed ${wi} of ${allClean.length})`);
worst.sort((x, y) => y[0] - x[0]).slice(0, 3).forEach((w) => console.log(`  worst: ${f(w[0])} s at ${f(w[2])} "${w[1]}"`));

// Silences in the cleaned audio
const T = findTools();
const r = spawnSync(T.ffmpeg, ['-hide_banner', '-nostats', '-i', path.join(root, 'out', 'voice-clean.wav'), '-af', 'silencedetect=noise=-38dB:d=0.5', '-f', 'null', '-'], { encoding: 'utf8' });
const st = [...r.stderr.matchAll(/silence_start: ([\d.]+)/g)].map((m) => +m[1]);
const en = [...r.stderr.matchAll(/silence_end: ([\d.]+) \| silence_duration: ([\d.]+)/g)].map((m) => [+m[1], +m[2]]);
console.log(`\nSilences of 0.5 s or more in out/voice-clean.wav (-38 dB): ${st.length}`);
st.forEach((s, i) => console.log(`  ${f(s)} s  ${en[i] ? f(en[i][1]) + ' s' : 'to the end'}`));
