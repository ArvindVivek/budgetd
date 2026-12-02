// npm run render      -> the MP4 named in kit.config.json (with voiceover.mp3 if present, else captions)
// npm run thumbnail   -> the 1280x720 still
// Extra arguments are passed to Remotion, e.g.  npm run render -- --props='{"captions":"on"}'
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
const extra = args.filter((a) => a !== '--thumbnail');
// Keep the memory footprint modest by default: four browser tabs. Override with --concurrency=N.
if (!extra.some((a) => a.startsWith('--concurrency'))) extra.push('--concurrency=4');

run([path.join(root, 'scripts', 'prep.mjs')]);
if (thumbnail) {
  run([cli, 'still', 'src/index.ts', 'Thumbnail', cfg.thumbnail, '--image-format=png', ...extra]);
} else {
  fs.mkdirSync(path.dirname(path.join(root, cfg.output)), { recursive: true });
  run([cli, 'render', 'src/index.ts', 'Demo', cfg.output, '--codec=h264', '--crf=20', '--pixel-format=yuv420p', '--image-format=jpeg', '--jpeg-quality=95', ...extra]);
}
