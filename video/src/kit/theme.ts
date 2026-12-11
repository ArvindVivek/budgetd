// One place for the look: colors, type scale, spacing and motion. Entries share this file unchanged.
import { Easing, interpolate } from 'remotion';

export const FPS = 30;
export const W = 1920;
export const H = 1080;

export const color = {
  bg: '#141414',
  panel: '#1f1f1f',
  panelHi: '#2a2a2a',
  line: '#3d3d3d',
  ink: '#f3f1ec',
  muted: '#aeaaa2',
  faint: '#8f8b84',
  accent: '#ffb000', // accent 1: safety amber, the budget and the cap
  accentInk: '#141414',
  accent2: '#6fa8dc', // accent 2: steel blue, the control loop
  wait: '#6fa8dc', // the kit's "blocked" tone is the second accent
  pass: '#7ed491',
  fail: '#f0624d',
};

export const font = {
  sans: 'Inter, system-ui, sans-serif',
  mono: '"Roboto Mono", ui-monospace, Menlo, Consolas, monospace',
  title: '"Archivo Narrow", "Archivo", Inter, sans-serif',
};

// The project's motif in three numbers: one 10 ms window is one second on screen (30 frames).
export const motion = {
  /** frames in one window: elements enter on window boundaries */
  window: 30,
  /** the amber fill runs 0 to the budget in this many frames (200 ms) */
  fill: 6,
  /** the "priority 5" tag drops in over this many frames */
  tag: 6,
  /** blue tick flash */
  flash: 4,
};

// Nothing on screen goes below `small`.
export const type = { small: 28, body: 34, lead: 44, title: 76, hero: 132 };

export const space = { margin: 80, gap: 28, radius: 18 };

// Layout bands: header, content, captions.
export const band = {
  headerY: 30,
  headerH: 60,
  contentTop: 116,
  contentBottom: 900,
  captionTop: 916,
  // The take stage ends here (demo.tsx STAGE_H): the bottom 151 px stay free for subtitles.
  stageBottom: 929,
  captionBottom: 1056,
};
export const contentH = band.contentBottom - band.contentTop;
export const contentW = W - 2 * space.margin;

export const brand = {
  // Official art supplied by the owner lives in video/assets/brand/ and is copied to public/brand/ by prep.
  qnxLogo: 'qnx-logo.png',
  // The file is a 460 px square with transparent padding; this is the box the wordmark occupies.
  qnxLogoBox: { size: 460, x: 8, y: 153, w: 444, h: 154 },
};

export const easeOut = Easing.out(Easing.cubic);
export const easeInOut = Easing.inOut(Easing.cubic);

/** 0 to 1 over `dur` frames starting at `start`, ease-out. */
export const tw = (frame: number, start: number, dur = 16, easing: (n: number) => number = easeOut) =>
  interpolate(frame, [start, start + dur], [0, 1], { extrapolateLeft: 'clamp', extrapolateRight: 'clamp', easing });

/** Visible between `from` and `to`, fading over `d` frames at each end. */
export const fade = (frame: number, from: number, to: number, d = 12) => Math.min(tw(frame, from, d), 1 - tw(frame, to - d, d));

export const lerp = (a: number, b: number, t: number) => a + (b - a) * t;
export const clamp = (v: number, lo: number, hi: number) => Math.max(lo, Math.min(hi, v));
export const sec = (s: number) => Math.round(s * FPS);

/** The next window boundary at or after `f` (scene-local frames): cards enter on a tick. */
export const onTick = (f: number) => Math.ceil(f / motion.window) * motion.window;

/** A label or chip stays at least this long (seconds); a zoom holds this long at its destination. */
export const MIN_LABEL_S = 1.8;
export const MIN_ZOOM_HOLD_S = 2.5;
/** `to` stretched so that something shown at `from` is visible for at least `minSec`. */
export const holdTo = (from: number, to: number, minSec = MIN_LABEL_S) => Math.max(to, from + Math.round(minSec * FPS));
