// npm run frames [-- t1 t2 ...]
// Pulls review frames out of the rendered MP4 into out/frames/: one every 5 seconds, or the times
// (seconds) given. Uses the ffmpeg that ships with Remotion, so nothing else needs installing.
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const cfg = JSON.parse(fs.readFileSync(path.join(root, 'kit.config.json'), 'utf8'));
const cli = path.join(root, 'node_modules', '@remotion', 'cli', 'remotion-cli.js');
const video = path.join(root, cfg.output);
const outDir = path.join(root, 'out', 'frames');
fs.rmSync(outDir, { recursive: true, force: true });
fs.mkdirSync(outDir, { recursive: true });

const tool = (name, args, opts = {}) => spawnSync(process.execPath, [cli, name, ...args], { cwd: root, encoding: 'utf8', ...opts });
const probe = tool('ffprobe', ['-v', 'error', '-show_entries', 'format=duration,size:stream=codec_name,width,height,r_frame_rate', '-of', 'default=nw=1', video]);
console.log(probe.stdout.trim());
const duration = Number(/duration=([\d.]+)/.exec(probe.stdout)?.[1] ?? 0);

let times = process.argv.slice(2).map(Number).filter((n) => !Number.isNaN(n));
if (!times.length) for (let t = 2; t < duration; t += 5) times.push(t);
for (const t of times) {
  const name = `t${String(Math.floor(t)).padStart(3, '0')}${t % 1 ? '_' + String(t % 1).slice(2, 3) : ''}.jpg`;
  tool('ffmpeg', ['-y', '-v', 'error', '-ss', String(t), '-i', video, '-frames:v', '1', '-q:v', '3', path.join(outDir, name)], { stdio: 'inherit' });
}
console.log(`${times.length} frames in ${outDir}`);
