// The 1280x720 thumbnail: the window strip across the middle (amber fills to 2 ms, grey rest, blue ticks on time),
// the name in Archivo 800 with the hazard rule, the subtitle, and the QNX logo bottom-right.
import React from 'react';
import { AbsoluteFill } from 'remotion';
import { product } from '../data';
import { color, font } from '../kit/theme';
import { Backdrop, HazardRule, QnxLogo } from '../kit/UI';
import { WindowStrip } from '../kit/WindowStrip';

export const Thumbnail: React.FC = () => (
  <Backdrop>
    <AbsoluteFill>
      <div style={{ position: 'absolute', left: 80, top: 70 }}>
        <div style={{ fontFamily: '"Archivo", "Archivo Narrow", sans-serif', fontWeight: 800, fontSize: 168, lineHeight: '168px', letterSpacing: 4, color: color.accent, textTransform: 'uppercase' }}>{product.name}</div>
        <HazardRule width={520} start={-30} style={{ marginTop: 14 }} />
      </div>
      <div style={{ position: 'absolute', left: 80, top: 330 }}>
        <WindowStrip width={1120} start={0} w0={3.45} windows={4} capFrom={-300} showCounter={false} legend={false} preview />
      </div>
      <div style={{ position: 'absolute', left: 80, top: 566, width: 760, fontFamily: font.sans, fontWeight: 600, fontSize: 40, lineHeight: '52px', color: color.ink, textWrap: 'balance' } as React.CSSProperties}>{product.tagline.replace(/\.$/, '')}</div>
      <div style={{ position: 'absolute', right: 80, bottom: 60, display: 'flex', alignItems: 'center', gap: 18 }}>
        <QnxLogo height={60} />
        <span style={{ fontFamily: font.mono, fontWeight: 700, fontSize: 40, color: color.ink }}>8.0</span>
      </div>
    </AbsoluteFill>
  </Backdrop>
);
