// Boxes and animated arrows. Nodes appear at their `at` frame, edges draw themselves, and packets
// travel along an edge while something is said to be moving.
import React from 'react';
import { useCurrentFrame } from 'remotion';
import { color, font, space, tw, type } from './theme';

export type ArchNode = {
  id: string;
  x: number;
  y: number;
  w: number;
  h: number;
  title: string;
  sub?: string;
  at: number;
  tone?: 'plain' | 'accent' | 'wait';
  /** A dashed outline around other nodes, with its title on the top edge. */
  container?: boolean;
  mono?: boolean;
  /** Extra content drawn before the title (a logo, for example). */
  adorn?: React.ReactNode;
};

export type ArchEdge = {
  from: string;
  to: string;
  at: number;
  label?: string;
  /** Shift the edge sideways so two edges between the same nodes do not overlap. */
  offset?: number;
  tone?: 'plain' | 'accent' | 'wait';
  dashed?: boolean;
  /** Dots that travel the edge between these frames. */
  packets?: { from: number; to: number; period?: number };
  labelSide?: 'a' | 'b';
  /** The edge fades out from this frame (the situation it shows has ended). */
  until?: number;
};

const tones = { plain: color.muted, accent: color.accent, wait: color.wait };

export const ArchDiagram: React.FC<{ width: number; height: number; nodes: ArchNode[]; edges: ArchEdge[]; style?: React.CSSProperties }> = ({ width, height, nodes, edges, style }) => {
  const frame = useCurrentFrame();
  const byId = Object.fromEntries(nodes.map((n) => [n.id, n]));
  return (
    <div style={{ position: 'relative', width, height, fontFamily: font.sans, ...style }}>
      {nodes.map((n) => {
        const a = tw(frame, n.at, 16);
        const tone = tones[n.tone ?? 'plain'];
        if (n.container) {
          return (
            <div key={n.id} style={{ position: 'absolute', left: n.x, top: n.y, width: n.w, height: n.h, boxSizing: 'border-box', border: `2px dashed ${color.faint}`, borderRadius: space.radius + 6, opacity: a }}>
              <div style={{ position: 'absolute', left: 24, top: -24, height: 48, padding: '0 16px', background: color.bg, display: 'flex', alignItems: 'center', gap: 12, fontSize: type.small, fontWeight: 600, color: color.ink, whiteSpace: 'nowrap' }}>
                {n.adorn}
                {n.title}
              </div>
            </div>
          );
        }
        return (
          <div
            key={n.id}
            style={{
              position: 'absolute',
              left: n.x,
              top: n.y + (1 - a) * 14,
              width: n.w,
              height: n.h,
              boxSizing: 'border-box',
              padding: '0 26px',
              display: 'flex',
              flexDirection: 'column',
              justifyContent: 'center',
              background: color.panel,
              border: `2px solid ${n.tone && n.tone !== 'plain' ? tone : color.line}`,
              borderRadius: space.radius,
              opacity: a,
            }}
          >
            <div style={{ display: 'flex', alignItems: 'center', gap: 12, fontFamily: n.mono ? font.mono : font.sans, fontSize: type.body, fontWeight: 700, color: n.tone && n.tone !== 'plain' ? tone : color.ink, lineHeight: '44px', whiteSpace: 'nowrap' }}>
              {n.adorn}
              {n.title}
            </div>
            {n.sub ? <div style={{ fontSize: type.small, color: color.muted, lineHeight: '38px', whiteSpace: 'nowrap' }}>{n.sub}</div> : null}
          </div>
        );
      })}
      <svg width={width} height={height} style={{ position: 'absolute', left: 0, top: 0, overflow: 'visible' }}>
        {edges.map((e, i) => {
          const a = byId[e.from];
          const b = byId[e.to];
          if (!a || !b) throw new Error(`edge ${e.from} -> ${e.to}: unknown node`);
          const off = e.offset ?? 0;
          let x1: number, y1: number, x2: number, y2: number;
          if (a.x + a.w <= b.x) [x1, y1, x2, y2] = [a.x + a.w, a.y + a.h / 2 + off, b.x, b.y + b.h / 2 + off];
          else if (b.x + b.w <= a.x) [x1, y1, x2, y2] = [a.x, a.y + a.h / 2 + off, b.x + b.w, b.y + b.h / 2 + off];
          else if (a.y + a.h <= b.y) [x1, y1, x2, y2] = [a.x + a.w / 2 + off, a.y + a.h, b.x + b.w / 2 + off, b.y];
          else [x1, y1, x2, y2] = [a.x + a.w / 2 + off, a.y, b.x + b.w / 2 + off, b.y + b.h];
          if (y1 !== y2 && x1 !== x2 && Math.abs(y1 - y2) < Math.abs(x1 - x2)) y2 = y1 = (y1 + y2) / 2;
          const len = Math.hypot(x2 - x1, y2 - y1);
          const ux = (x2 - x1) / len;
          const uy = (y2 - y1) / len;
          const p = tw(frame, e.at, 18);
          const gone = e.until === undefined ? 1 : 1 - tw(frame, e.until, 10);
          if (p <= 0 || gone <= 0) return null;
          const tone = tones[e.tone ?? 'plain'];
          const gap = 8;
          const head = 16;
          const ex = x1 + ux * (gap + (len - 2 * gap) * p);
          const ey = y1 + uy * (gap + (len - 2 * gap) * p);
          const lx = (x1 + x2) / 2;
          const ly = (y1 + y2) / 2;
          const horizontal = Math.abs(ux) > Math.abs(uy);
          const dots: React.ReactNode[] = [];
          if (e.packets && frame >= e.packets.from && frame <= e.packets.to) {
            const period = e.packets.period ?? 24;
            for (let k = 0; k < 3; k++) {
              const t = (((frame - e.packets.from) / period + k / 3) % 1 + 1) % 1;
              const edgeFade = Math.min(1, t * 6, (1 - t) * 6) * Math.min(1, (frame - e.packets.from) / 8, (e.packets.to - frame) / 8);
              dots.push(<circle key={k} cx={x1 + ux * (gap + (len - 2 * gap - head) * t)} cy={y1 + uy * (gap + (len - 2 * gap - head) * t)} r={9} fill={tone} opacity={edgeFade} />);
            }
          }
          return (
            <g key={i} opacity={gone}>
              <line x1={x1 + ux * gap} y1={y1 + uy * gap} x2={ex - ux * head * 0.8} y2={ey - uy * head * 0.8} stroke={tone} strokeWidth={4} strokeDasharray={e.dashed ? '10 8' : undefined} strokeLinecap="round" />
              <polygon points={`${ex},${ey} ${ex - ux * head - uy * head * 0.55},${ey - uy * head + ux * head * 0.55} ${ex - ux * head + uy * head * 0.55},${ey - uy * head - ux * head * 0.55}`} fill={tone} />
              {dots}
              {e.label ? (
                <text
                  x={horizontal ? lx : lx + (e.labelSide === 'b' ? -18 : 18)}
                  y={horizontal ? ly + (e.labelSide === 'b' ? 40 : -16) : ly + 10}
                  textAnchor={horizontal ? 'middle' : e.labelSide === 'b' ? 'end' : 'start'}
                  fontFamily={font.sans}
                  fontSize={type.small}
                  fontWeight={600}
                  fill={tone === color.muted ? color.ink : tone}
                  opacity={p}
                >
                  {e.label}
                </text>
              ) : null}
            </g>
          );
        })}
      </svg>
    </div>
  );
};
