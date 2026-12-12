// npm run audit [-- <first>-<last>]
// Renders the video at quarter size with the layout audit switched on and prints every rule violation the
// audit finds in the real DOM: text under 28 px, text outside the margins or the content band, text that
// spills out of its box, and text that overlaps other text. The frames themselves are thrown away.
// Memory: four browser tabs at most.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { createRequire } from 'node:module';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const require = createRequire(path.join(root, 'package.json'));
const { bundle } = require('@remotion/bundler');
const { renderMedia, selectComposition } = require('@remotion/renderer');

// On Windows the renderer's browser cleanup can fail with kill EPERM after the browser has already exited; that
// error is not the audit's and must not hide the render's own error.
process.on('uncaughtException', (e) => {
  if (e && e.code === 'EPERM' && e.syscall === 'kill') return;
  throw e;
});
const range = process.argv[2]?.match(/^(\d+)-(\d+)$/);
const serveUrl = await bundle({ entryPoint: path.join(root, 'src', 'index.ts') });
const inputProps = { captions: 'on', audit: true };
const composition = await selectComposition({ serveUrl, id: 'Demo', inputProps });
const found = new Map();
const out = path.join(fs.mkdtempSync(path.join(os.tmpdir(), 'audit-')), 'audit.mp4');
try {
await renderMedia({
  composition,
  serveUrl,
  inputProps,
  codec: 'h264',
  outputLocation: out,
  scale: 0.25,
  concurrency: 4,
  frameRange: range ? [Number(range[1]), Number(range[2])] : undefined,
  logLevel: 'error',
  onBrowserLog: (l) => {
    if (process.env.AUDIT_DEBUG) console.log('browser:', l.text.slice(0, 160));
    const m = /^AUDIT f(\d+) (.*)$/.exec(l.text);
    if (!m) return;
    const key = m[2];
    const e = found.get(key) ?? { first: Number(m[1]), last: Number(m[1]), n: 0 };
    e.last = Math.max(e.last, Number(m[1]));
    e.first = Math.min(e.first, Number(m[1]));
    e.n++;
    found.set(key, e);
  },
});
} catch (e) {
  console.error('audit: the render failed:', e?.message ?? e);
  process.exit(2);
}
fs.rmSync(path.dirname(out), { recursive: true, force: true });
const rows = [...found.entries()].sort((a, b) => a[1].first - b[1].first);
for (const [msg, e] of rows) console.log(`frames ${e.first}-${e.last} (${(e.first / 30).toFixed(1)}s, ${e.n} frames): ${msg}`);
console.log(rows.length ? `audit: ${rows.length} distinct problems` : 'audit: clean');
process.exit(rows.length ? 1 : 0);
