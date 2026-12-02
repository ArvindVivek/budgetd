// Prints every cue(scene, 'phrase', offset) used in src/scenes, in frames from the scene start, in the order
// written, and flags the ones that come out of order. Run after `npm run voice`.
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import { build } from 'esbuild';
import { root } from '../voice.mjs';

const tmp = path.join(root, 'out', 'show-cues.mjs');
await build({ entryPoints: [path.join(root, 'src', 'data.ts')], bundle: true, format: 'esm', platform: 'node', packages: 'external', outfile: tmp, logLevel: 'error', loader: { '.json': 'json' } });
const { scenes } = await import(pathToFileURL(tmp).href);
const tt = path.join(root, 'out', 'timing-for-cues.mjs');
await build({ entryPoints: [path.join(root, 'src', 'kit', 'timing.ts')], bundle: true, format: 'esm', platform: 'node', packages: 'external', outfile: tt, logLevel: 'error' });
const { cue } = await import(pathToFileURL(tt).href);
const dir = path.join(root, 'src', 'scenes');
for (const f of fs.readdirSync(dir).filter((x) => x.endsWith('.tsx'))) {
  const src = fs.readFileSync(path.join(dir, f), 'utf8');
  const sid = /scene\('(\w+)'\)/.exec(src)?.[1];
  const s = scenes.find((x) => x.id === sid);
  if (!s) continue;
  let prev = -1;
  for (const m of src.matchAll(/const (\w+) = cue\(s, (['"])(.*?)\2(?:, (-?[\d.]+))?\);/g)) {
    const fr = cue(s, m[3], m[4] ? Number(m[4]) : 0);
    console.log(`${sid.padEnd(7)} ${m[1].padEnd(12)} ${String(fr).padStart(5)}  ${(fr / 30).toFixed(1).padStart(5)} s  ${fr < prev ? '<-- BEFORE THE ONE ABOVE' : ''}  "${m[3]}"`);
    prev = fr;
  }
}
