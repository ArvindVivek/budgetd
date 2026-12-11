// Turns the raw inputs into data the compositions import:
//   - asciinema v2 .cast files -> terminal screen snapshots (through a real terminal emulator)
//   - ntoflame flame graph .svg files -> frame lists with the file's own dark palette
//   - brand art and the optional voiceover -> public/, plus a manifest saying what is present
// Everything it writes (src/generated/, public/) is disposable and gitignored.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import xterm from '@xterm/headless';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const cfg = JSON.parse(fs.readFileSync(path.join(root, 'kit.config.json'), 'utf8'));
const gen = path.join(root, 'src', 'generated');
const pub = path.join(root, 'public');
fs.rmSync(gen, { recursive: true, force: true });
fs.rmSync(pub, { recursive: true, force: true });
fs.mkdirSync(gen, { recursive: true });
fs.mkdirSync(path.join(pub, 'brand'), { recursive: true });

// ---- terminal recordings -----------------------------------------------------------------
function lineRuns(line, cols, cell) {
  const runs = [];
  let cur = null;
  for (let x = 0; x < cols; x++) {
    line.getCell(x, cell);
    if (!cell || cell.getWidth() === 0) continue;
    const ch = cell.getChars() || ' ';
    let fg = null;
    if (cell.isFgPalette()) fg = cell.getFgColor();
    else if (cell.isFgRGB()) fg = '#' + cell.getFgColor().toString(16).padStart(6, '0');
    const b = cell.isBold() ? 1 : 0;
    const d = cell.isDim() ? 1 : 0;
    const inv = cell.isInverse() ? 1 : 0;
    if (cur && cur.fg === fg && cur.b === b && cur.d === d && cur.inv === inv) cur.t += ch;
    else { cur = { t: ch, fg, b, d, inv }; runs.push(cur); }
  }
  // trim trailing blanks
  while (runs.length) {
    const last = runs[runs.length - 1];
    if (last.inv) break;
    last.t = last.t.replace(/\s+$/, '');
    if (last.t === '') runs.pop(); else break;
  }
  return runs.map((r) => {
    const o = { t: r.t };
    if (r.fg !== null) o.fg = r.fg;
    if (r.b) o.b = 1;
    if (r.d) o.d = 1;
    if (r.inv) o.inv = 1;
    return o;
  });
}

// Word-wrap the recording at `cols` columns so a line never breaks inside a word (the emulator would
// otherwise cut at the column). A wrapped line continues with a two-space indent. The streams here are
// plain text; anything with escape sequences is passed through unchanged.
function wrapStream(raw, cols) {
  let col = 0;
  return raw.map((l, i) => {
    if (i === 0) return l;
    const [t, kind, data] = JSON.parse(l);
    if (kind !== 'o' || data.includes('\x1b')) return l;
    let out = '';
    for (let k = 0; k < data.length; k++) {
      const ch = data[k];
      if (ch === '\r' || ch === '\n') { out += ch; col = 0; continue; }
      if (ch === ' ' && col > 0) {
        let e = k + 1;
        while (e < data.length && data[e] !== ' ' && data[e] !== '\r' && data[e] !== '\n') e++;
        if (col + 1 + (e - k - 1) > cols) { out += '\r\n  '; col = 2; continue; }
      }
      out += ch; col++;
    }
    return JSON.stringify([t, kind, out]);
  });
}

async function convertCast(spec) {
  let raw0 = fs.readFileSync(path.join(root, spec.file), 'utf8').split('\n').filter((l) => l.trim());
  // Optional trim of the replay (the .cast file itself is never changed): `cutFrom` drops the first output event
  // that contains the text and everything after it; `rename` rewrites the text of a recorded comment line.
  if (spec.cutFrom) {
    const k = raw0.findIndex((l, i) => i > 0 && JSON.parse(l)[2].includes(spec.cutFrom));
    if (k < 0) throw new Error(`${spec.file}: cutFrom "${spec.cutFrom}" not found`);
    raw0 = raw0.slice(0, k);
  }
  for (const [from, to] of spec.rename ?? []) {
    if (!raw0.some((l, i) => i > 0 && JSON.parse(l)[2].includes(from))) throw new Error(`${spec.file}: rename "${from}" not found`);
    raw0 = raw0.map((l, i) => (i === 0 ? l : JSON.stringify(JSON.parse(l).map((v, j) => (j === 2 ? v.replace(from, to) : v)))));
  }
  const header = JSON.parse(raw0[0]);
  const cols = spec.cols ?? header.width;
  const raw = wrapStream(raw0, cols);
  const rows = spec.rows ?? header.height;
  const term = new xterm.Terminal({ cols, rows, scrollback: 20000, allowProposedApi: true, convertEol: false });
  const events = [];
  let prev = [];
  const cell = term.buffer.active.getNullCell();
  for (const l of raw.slice(1)) {
    const [t, kind, data] = JSON.parse(l);
    if (kind !== 'o') continue;
    await new Promise((res) => term.write(data, res));
    const buf = term.buffer.active;
    const now = [];
    for (let y = 0; y < buf.length; y++) now.push(JSON.stringify(lineRuns(buf.getLine(y), cols, cell)));
    while (now.length && now[now.length - 1] === '[]') now.pop();
    const set = {};
    for (let y = 0; y < now.length; y++) if (now[y] !== prev[y]) set[y] = JSON.parse(now[y]);
    const last = events[events.length - 1];
    if (last && t - last.t < 0.02) { Object.assign(last.set, set); last.len = now.length; }
    else events.push({ t: Math.round(t * 1000) / 1000, len: now.length, set });
    prev = now;
  }
  return { id: spec.id, source: spec.file, title: header.title ?? '', cols, events };
}

// ---- flame graphs ------------------------------------------------------------------------
const unescape = (s) => s.replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&quot;/g, '"').replace(/&#39;/g, "'").replace(/&amp;/g, '&');
function convertFlame(spec) {
  const svg = fs.readFileSync(path.join(root, spec.file), 'utf8');
  const total = Number(/data-total="(\d+)"/.exec(svg)?.[1] ?? 0);
  const title = unescape(/<title>([^<]*)<\/title>/.exec(svg)?.[1] ?? '');
  const sub = unescape(/class="nfl-sub"[^>]*>([^<]*)</.exec(svg)?.[1] ?? '');
  const dark = /@media \(prefers-color-scheme:dark\)\{((?:[^{}]*\{[^{}]*\})*)\}/.exec(svg)?.[1] ?? '';
  const palette = {};
  for (const m of dark.matchAll(/\.nfl-([a-z0-9-]+)(?: rect)?\{fill:(#[0-9a-f]{6})\}/g)) palette[m[1]] = m[2];
  const frames = [];
  const re = /<g class="nfl-f ([^"]*)" data-x="(\d+)" data-w="(\d+)" data-d="(\d+)" data-n="([^"]*)"(?: data-m="([^"]*)")?/g;
  for (const m of svg.matchAll(re)) {
    const cls = m[1].split(' ').map((c) => c.replace(/^nfl-/, '')).filter((c) => c !== 'f')[0];
    frames.push({ x: +m[2], w: +m[3], d: +m[4], n: unescape(m[5]), m: m[6] ? unescape(m[6]) : '', c: cls });
  }
  if (!total || !frames.length) throw new Error(`no frames found in ${spec.file}`);
  const depth = Math.max(...frames.map((f) => f.d));
  return { id: spec.id, source: spec.file.replace(/^\.\.\//, ''), title, sub, total, depth, palette, frames };
}

// ---- run ---------------------------------------------------------------------------------
const clips = {};
for (const c of cfg.clips ?? []) clips[c.id] = await convertCast(c);
const flames = {};
for (const f of cfg.flames ?? []) flames[f.id] = convertFlame(f);

const brand = [];
const brandDir = path.join(root, cfg.brandDir ?? 'assets/brand');
if (fs.existsSync(brandDir)) {
  for (const f of fs.readdirSync(brandDir)) {
    if (!/\.(png|jpe?g|svg|webp)$/i.test(f)) continue;
    fs.copyFileSync(path.join(brandDir, f), path.join(pub, 'brand', f));
    brand.push(f);
  }
}
// The soundtrack is the cleaned audio written by scripts/voice.mjs (npm run voice), never the raw recording.
const voPath = path.join(root, 'out', 'voice-clean.wav');
const voiceover = fs.existsSync(voPath);
if (voiceover) fs.copyFileSync(voPath, path.join(pub, 'voiceover.wav'));

fs.writeFileSync(path.join(gen, 'clips.json'), JSON.stringify(clips));
fs.writeFileSync(path.join(gen, 'flames.json'), JSON.stringify(flames));
fs.writeFileSync(path.join(gen, 'manifest.json'), JSON.stringify({ voiceover, brand }, null, 1));
console.log(`prep: ${Object.keys(clips).length} clips, ${Object.keys(flames).length} flame graphs, brand [${brand.join(', ')}], voiceover ${voiceover ? 'present (out/voice-clean.wav)' : 'absent (captions on)'}`);

// The take: fit footage/EDL.json to the voiced timeline (writes src/generated/take.json).
await (await import('./take.mjs')).runTake();
