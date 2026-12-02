// npm run render      -> voice step, then the MP4 named in kit.config.json
//     with video/voiceover.mp3:  <name>-nosubs.mp4 (upload with <name>.srt) and <name>.mp4 (subtitles burned in)
//     without it:                <name>.mp4, silent, narration burned in as captions
// npm run thumbnail   -> the 1280x720 still
// Options: --say (placeholder voice, to review the cut before recording), --no-burned (skip the burned-in cut)
// Other arguments go to Remotion, e.g.  npm run render -- --props='{"captions":"on"}'
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const cfg = JSON.parse(fs.readFileSync(path.join(root, 'kit.config.json'), 'utf8'));
const cli = path.join(root, 'node_modules', '@remotion', 'cli', 'remotion-cli.js');
const run = (args) => {
  const r = spawnSync(process.execPath, args, { cwd: root, stdio: 'inherit' });
  if (r.status !== 0) process.exit(r.status ?? 1);
};

const args = process.argv.slice(2);
const thumbnail = args.includes('--thumbnail');
const say = args.includes('--say');
const noBurned = args.includes('--no-burned');
const extra = args.filter((a) => !['--thumbnail', '--say', '--no-burned'].includes(a));

// Four browser tabs: enough to be quick, few enough to stay well inside the memory of a laptop or a shared PC.
if (!extra.some((x) => x.startsWith('--concurrency'))) extra.push('--concurrency=4');

run([path.join(root, 'scripts', 'voice.mjs'), ...(say ? ['--say'] : [])]);
run([path.join(root, 'scripts', 'prep.mjs')]);
const manifest = JSON.parse(fs.readFileSync(path.join(root, 'src', 'generated', 'manifest.json'), 'utf8'));
const render = (out, more) => {
  fs.mkdirSync(path.dirname(path.join(root, out)), { recursive: true });
  run([cli, 'render', 'src/index.ts', 'Demo', out, '--codec=h264', '--crf=20', '--pixel-format=yuv420p', '--image-format=jpeg', '--jpeg-quality=95', ...more, ...extra]);
};
if (thumbnail) {
  run([cli, 'still', 'src/index.ts', 'Thumbnail', cfg.thumbnail, '--image-format=png', ...extra]);
} else if (manifest.voiceover && !extra.some((a) => a.startsWith('--props'))) {
  const base = cfg.output.replace(/.mp4$/, '');
  render(`${base}-nosubs.mp4`, ['--props={"captions":"off"}']);
  if (!noBurned) render(`${base}.mp4`, ['--props={"captions":"on"}']);
  console.log(`render: ${base}-nosubs.mp4 (upload with ${base}.srt)${noBurned ? '' : `, ${base}.mp4 (subtitles burned in)`}`);
} else {
  render(cfg.output, []);
}
