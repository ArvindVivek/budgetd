// The timeline comes from the narration script: each scene has a start, an end and its words.
// Picture cues are placed by phrase ("when the voice says X"), so re-timing a scene moves them too.
import { FPS } from './theme';

export type SceneSpec = {
  id: string;
  /** Short label shown in the header. */
  label: string;
  /** Seconds from the start of the video, as in the narration script. */
  start: number;
  end: number;
  /** The spoken words. Empty for a silent scene. */
  narration: string;
  /** Set by withVoice() from the recording: sentences with times in seconds from the scene start. */
  sentences?: VoiceSentence[];
  /** Set by withVoice(): [start, end] of every word in seconds from the scene start. */
  words?: [number, number][];
  /** Set by withVoice(): subtitle cues, absolute seconds, at most two lines each. */
  cues?: VoiceCue[];
};

export type VoiceSentence = { text: string; start: number; end: number; w0: number; w1: number };
export type VoiceCue = { start: number; end: number; lines: string[] };
type VoiceScene = { start: number; end: number; narration: string; words: [number, number][]; sentences: VoiceSentence[]; cues: VoiceCue[] };
/** src/voice-timing.json, written by scripts/voice.mjs. Empty ({}) until a voice is recorded. */
export type VoiceTiming = { mode?: string; scenes?: Record<string, VoiceScene> };

/**
 * Applies the timing measured from the recording: each scene gets the start and end of its real
 * voice, plus its sentence times and subtitle cues. With no recording the scenes are returned as written.
 */
export function withVoice(base: SceneSpec[], voice: VoiceTiming): SceneSpec[] {
  const v = voice.scenes;
  if (!v || !Object.keys(v).length) return base;
  return base.map((s) => {
    const t = v[s.id];
    if (!t) throw new Error(`voice-timing.json has no scene "${s.id}"; run: npm run voice`);
    if (t.narration !== s.narration.trim()) throw new Error(`voice-timing.json is stale: the narration of scene "${s.id}" changed. Run: npm run voice`);
    return { ...s, start: t.start, end: t.end, sentences: t.sentences, words: t.words, cues: t.cues };
  });
}

const LEAD = 0.25; // silence before the first word of a scene, seconds
const TAIL = 0.35; // silence after the last word

type Tok = { word: string; weight: number; startW: number };

function tokens(narration: string): { toks: Tok[]; total: number } {
  const words = narration.trim().split(/\s+/).filter(Boolean);
  let acc = 0;
  const toks = words.map((word) => {
    // Longer words take longer; commas and full stops add a pause.
    const letters = word.replace(/[^A-Za-z0-9]/g, '').length;
    let weight = 2 + letters;
    if (/[,;:]$/.test(word)) weight += 3;
    if (/[.?!]$/.test(word)) weight += 6;
    const t = { word, weight, startW: acc };
    acc += weight;
    return t;
  });
  return { toks, total: acc };
}

const norm = (s: string) => s.toLowerCase().replace(/[^a-z0-9%./ ]/g, '').replace(/[.]+$/, '').replace(/\s+/g, ' ').trim();

/**
 * Seconds from the scene start at which each word of the narration begins. With a recording these are
 * the times measured by scripts/voice.mjs; without one the scene is spread by word length.
 */
export function wordTimes(scene: SceneSpec): number[] {
  const { toks, total } = tokens(scene.narration);
  if (scene.words && scene.words.length === toks.length) return scene.words.map((w) => w[0]);
  const span = scene.end - scene.start - LEAD - TAIL;
  return toks.map((t) => LEAD + (t.startW / total) * span);
}

/** Seconds from the scene start at which `phrase` begins to be spoken. */
export function cueSec(scene: SceneSpec, phrase: string): number {
  const { toks } = tokens(scene.narration);
  const times = wordTimes(scene);
  const want = phrase.trim().split(/\s+/).map(norm);
  const have = toks.map((t) => norm(t.word));
  for (let i = 0; i + want.length <= have.length; i++) {
    if (want.every((w, k) => have[i + k] === w)) return times[i];
  }
  throw new Error(`cue: "${phrase}" is not in the narration of scene "${scene.id}"`);
}

/** The same cue in frames, relative to the scene start. */
export const cue = (scene: SceneSpec, phrase: string, offsetSec = 0) => Math.round((cueSec(scene, phrase) + offsetSec) * FPS);

export const sceneFrames = (s: SceneSpec) => Math.round(s.end * FPS) - Math.round(s.start * FPS);
export const sceneFrom = (s: SceneSpec) => Math.round(s.start * FPS);

export type CaptionChunk = { text: string; from: number; to: number };

/** Split a scene's narration into caption-sized chunks with absolute frame times. */
export function captionChunks(scene: SceneSpec, maxChars = 74): CaptionChunk[] {
  // With a recording the subtitle cues (the same ones written to the .srt) are used as they are.
  if (scene.cues) return scene.cues.map((c) => ({ text: c.lines.join(String.fromCharCode(10)), from: Math.round(c.start * FPS), to: Math.round(c.end * FPS) }));
  const { toks, total } = tokens(scene.narration);
  if (!toks.length) return [];
  const span = scene.end - scene.start - LEAD - TAIL;
  const at = (w: number) => scene.start + LEAD + (w / total) * span;
  const groups: Tok[][] = [];
  let cur: Tok[] = [];
  const len = (g: Tok[]) => g.map((t) => t.word).join(' ').length;
  toks.forEach((t, i) => {
    cur.push(t);
    const next = toks[i + 1];
    const sentenceEnd = /[.?!]$/.test(t.word);
    const clauseEnd = /[,;:]$/.test(t.word) && len(cur) >= 34;
    const full = next && len(cur) + 1 + next.word.length > maxChars;
    if (!next || sentenceEnd || clauseEnd || full) {
      groups.push(cur);
      cur = [];
    }
  });
  // A short orphan reads badly: join it to the chunk before it when that still fits on two lines.
  for (let i = groups.length - 1; i > 0; i--) {
    const prev = groups[i - 1];
    const endsSentence = /[.?!]$/.test(prev[prev.length - 1].word);
    if (len(groups[i]) < 16 && !endsSentence && len(prev) + len(groups[i]) < maxChars * 1.3) {
      groups[i - 1] = prev.concat(groups[i]);
      groups.splice(i, 1);
    }
  }
  return groups.map((g, i) => {
    const last = g[g.length - 1];
    const end = i === groups.length - 1 ? scene.end - TAIL + 0.2 : at(last.startW + last.weight);
    return { text: g.map((t) => t.word).join(' '), from: Math.round(at(g[0].startW) * FPS), to: Math.round(end * FPS) };
  });
}
