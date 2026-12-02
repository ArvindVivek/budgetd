// Small building blocks shared by the scenes of this entry.
import React from 'react';
import { useCurrentFrame } from 'remotion';
import { color, fade, font, space, tw, type } from '../kit/theme';

/** Shows its children between two frames (fading at both ends); absolute-positioned by the caller's style. */
export const Show: React.FC<{ from: number; to?: number; /** fade length in frames; 4 gives a near hard cut */ d?: number; style?: React.CSSProperties; children: React.ReactNode }> = ({ from, to, d = 12, style, children }) => {
  const frame = useCurrentFrame();
  const a = to === undefined ? tw(frame, from, d) : fade(frame, from, to, d);
  if (a <= 0) return null;
  return <div style={{ position: 'absolute', opacity: a, ...style }}>{children}</div>;
};

export const panel = (extra: React.CSSProperties = {}): React.CSSProperties => ({
  boxSizing: 'border-box',
  background: color.panel,
  border: `2px solid ${color.line}`,
  borderRadius: space.radius,
  padding: '22px 28px',
  ...extra,
});

/** A big number with a caption and a source line, as used on the cards. */
export const BigNumber: React.FC<{ children: React.ReactNode; tone: string; size?: number }> = ({ children, tone, size = 96 }) => (
  <div style={{ fontFamily: font.title, fontWeight: 700, fontSize: size, lineHeight: `${size + 6}px`, color: tone, letterSpacing: 1, fontVariantNumeric: 'tabular-nums', whiteSpace: 'nowrap' }}>{children}</div>
);

export const Cap: React.FC<{ children: React.ReactNode; tone?: string; size?: number; weight?: number; mono?: boolean; style?: React.CSSProperties }> = ({ children, tone = color.ink, size = type.body, weight = 600, mono, style }) => (
  <div style={{ fontFamily: mono ? font.mono : font.sans, fontSize: size, fontWeight: weight, color: tone, lineHeight: `${Math.round(size * 1.28)}px`, ...style }}>{children}</div>
);

export const Source: React.FC<{ children: React.ReactNode; style?: React.CSSProperties }> = ({ children, style }) => (
  <div style={{ fontFamily: font.mono, fontSize: type.small, color: color.faint, lineHeight: '36px', whiteSpace: 'nowrap', ...style }}>{children}</div>
);
