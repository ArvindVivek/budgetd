// Small shared pieces: backdrop, header, scene title, lower third, chips, the brand logo and captions.
import React from 'react';
import { AbsoluteFill, Img, staticFile, useCurrentFrame } from 'remotion';
import manifest from '../generated/manifest.json';
import { band, brand, color, fade, font, H, holdTo, space, tw, type, W } from './theme';
import { captionChunks, SceneSpec } from './timing';

export const hasBrand = (file: string) => (manifest.brand as string[]).includes(file);
export const hasVoiceover: boolean = manifest.voiceover;

// Line-wrap rule for every text container: a word is never broken, hyphenated or split across lines.
export const noBreak: React.CSSProperties = { overflowWrap: 'normal', hyphens: 'none', wordBreak: 'keep-all', textWrap: 'balance' } as React.CSSProperties;

export const Backdrop: React.FC<{ children?: React.ReactNode }> = ({ children }) => (
  <AbsoluteFill style={{ background: color.bg, fontFamily: font.sans, color: color.ink, ...noBreak }}>
    <style>{`*{overflow-wrap:normal;hyphens:none;word-break:keep-all}`}</style>
    {children}
  </AbsoluteFill>
);

/** A 6 px amber and graphite hazard rule, used only under titles. */
export const HazardRule: React.FC<{ width: number; start?: number; style?: React.CSSProperties }> = ({ width, start = 0, style }) => {
  const frame = useCurrentFrame();
  return <div style={{ width: width * tw(frame, start, 18), height: 6, background: `repeating-linear-gradient(45deg, ${color.accent} 0 12px, ${color.bg} 12px 24px)`, ...style }} />;
};

/**
 * The official QNX wordmark from video/assets/brand/ (falls back to plain text when the file is absent).
 * It is shown whole, in its own colors, and never larger than the file's native size.
 */
export const QnxLogo: React.FC<{ height: number; style?: React.CSSProperties }> = ({ height, style }) => {
  const b = brand.qnxLogoBox;
  const h = Math.min(height, b.h);
  if (!hasBrand(brand.qnxLogo)) return <span style={{ fontFamily: font.sans, fontWeight: 700, fontSize: h * 1.25, lineHeight: `${h}px`, letterSpacing: 1, ...style }}>QNX</span>;
  const k = h / b.h;
  return (
    <span style={{ display: 'inline-block', position: 'relative', width: b.w * k, height: h, overflow: 'hidden', flexShrink: 0, ...style }}>
      <Img src={staticFile(`brand/${brand.qnxLogo}`)} style={{ position: 'absolute', left: -b.x * k, top: -b.y * k, width: b.size * k, height: b.size * k, maxWidth: 'none' }} />
    </span>
  );
};

/** "running on QNX 8.0 in a QEMU guest": the persistent proof-of-target badge. */
export const TargetBadge: React.FC<{ before?: string; after: string; style?: React.CSSProperties }> = ({ before = 'running on', after, style }) => (
  <div style={{ display: 'flex', alignItems: 'center', gap: 14, height: band.headerH, padding: '0 22px', borderRadius: band.headerH / 2, border: `2px solid ${color.line}`, background: color.panel, fontFamily: font.sans, fontSize: type.small, fontWeight: 500, color: color.muted, whiteSpace: 'nowrap', boxSizing: 'border-box', ...style }}>
    <span>{before}</span>
    <QnxLogo height={24} />
    <span style={{ color: color.ink, fontWeight: 600 }}>{after}</span>
  </div>
);

export const Header: React.FC<{ product: string; label: string; target: string; opacity?: number }> = ({ product, label, target, opacity = 1 }) => (
  <div data-audit="chrome" style={{ position: 'absolute', left: space.margin, right: space.margin, top: band.headerY, height: band.headerH, display: 'flex', alignItems: 'center', justifyContent: 'space-between', opacity }}>
    <div style={{ display: 'flex', alignItems: 'baseline', gap: 18, whiteSpace: 'nowrap' }}>
      <span style={{ fontFamily: font.mono, fontWeight: 700, fontSize: 32, color: color.accent }}>{product}</span>
      <span style={{ fontSize: type.small, color: color.muted, fontWeight: 500 }}>{label}</span>
    </div>
    <TargetBadge after={target} />
  </div>
);

export const SceneTitle: React.FC<{ kicker?: string; title: string; start?: number; size?: number; ruleW?: number; style?: React.CSSProperties }> = ({ kicker, title, start = 0, size = type.title, ruleW = 520, style }) => {
  const frame = useCurrentFrame();
  const a = tw(frame, start, 16);
  return (
    <div style={{ opacity: a, transform: `translateY(${(1 - a) * 16}px)`, ...style }}>
      {kicker ? <div style={{ fontFamily: font.mono, fontSize: type.small, fontWeight: 700, color: color.accent, letterSpacing: 2, textTransform: 'uppercase', marginBottom: 6 }}>{kicker}</div> : null}
      <div style={{ fontFamily: font.title, fontSize: size, fontWeight: 700, lineHeight: 1.08, letterSpacing: 1, textTransform: 'uppercase', color: color.ink, whiteSpace: 'nowrap' }}>{title}</div>
      <HazardRule width={ruleW} start={start + 6} style={{ marginTop: 10 }} />
    </div>
  );
};

export const LowerThird: React.FC<{ from: number; to: number; title: string; sub?: string }> = ({ from, to, title, sub }) => {
  const frame = useCurrentFrame();
  const a = fade(frame, from, holdTo(from, to), 14);
  if (a <= 0) return null;
  return (
    <div style={{ position: 'absolute', left: space.margin, bottom: H - band.contentBottom + 12, padding: '14px 26px', borderLeft: `6px solid ${color.accent}`, background: `${color.panelHi}f2`, borderRadius: 6, opacity: a, transform: `translateX(${(1 - a) * -24}px)` }}>
      <div style={{ fontSize: type.body, fontWeight: 700, lineHeight: '44px' }}>{title}</div>
      {sub ? <div style={{ fontSize: type.small, color: color.muted, lineHeight: '38px' }}>{sub}</div> : null}
    </div>
  );
};

export const Chip: React.FC<{ children: React.ReactNode; start?: number; until?: number; tone?: string; filled?: boolean; mono?: boolean; style?: React.CSSProperties }> = ({ children, start = 0, until, tone = color.accent, filled, mono, style }) => {
  const frame = useCurrentFrame();
  const a = until === undefined ? tw(frame, start, 14) : fade(frame, start, holdTo(start, until), 14);
  return (
    <div style={{ display: 'inline-flex', alignItems: 'center', gap: 12, height: 56, padding: '0 24px', borderRadius: 28, border: `2px solid ${tone}`, background: filled ? tone : 'transparent', color: filled ? color.accentInk : tone, fontFamily: mono ? font.mono : font.sans, fontSize: type.small, fontWeight: 600, whiteSpace: 'nowrap', boxSizing: 'border-box', opacity: a, transform: `translateY(${(1 - a) * 10}px)`, ...style }}>
      {children}
    </div>
  );
};

/** Text that fades and rises in at `start` (and optionally out at `end`). */
export const Rise: React.FC<{ start: number; end?: number; children: React.ReactNode; style?: React.CSSProperties; dy?: number }> = ({ start, end, children, style, dy = 16 }) => {
  const frame = useCurrentFrame();
  const a = end === undefined ? tw(frame, start, 16) : fade(frame, start, end, 14);
  return <div style={{ opacity: a, transform: `translateY(${(1 - tw(frame, start, 16)) * dy}px)`, ...style }}>{children}</div>;
};

/** Burned-in captions built from the narration, used when there is no voiceover file. */
export const Captions: React.FC<{ scenes: SceneSpec[] }> = ({ scenes }) => {
  const frame = useCurrentFrame();
  const chunks = React.useMemo(() => scenes.flatMap((s) => captionChunks(s)), [scenes]);
  const c = chunks.find((k) => frame >= k.from && frame < k.to);
  if (!c) return null;
  const a = Math.min(tw(frame, c.from, 5), 1 - tw(frame, c.to - 4, 4));
  return (
    <div data-audit="chrome" style={{ position: 'absolute', left: 0, width: W, top: band.captionTop, height: band.captionBottom - band.captionTop, display: 'flex', alignItems: 'center', justifyContent: 'center' }}>
      <div style={{ maxWidth: 1500, textAlign: 'center', fontFamily: font.sans, fontSize: 40, fontWeight: 500, lineHeight: '58px', color: color.ink, background: `${color.bg}99`, padding: '4px 28px', borderRadius: 10, opacity: a, ...noBreak, whiteSpace: 'pre-line' } as React.CSSProperties}>{c.text}</div>
    </div>
  );
};
