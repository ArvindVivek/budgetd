// Scene 1, the problem. The metronome is already running at frame 0: blue ticks land on time, a neighbour
// (the vision package) arrives and the ticks slide late. Then what QNX 7 had and QNX 8.0 does not.
import React from 'react';
import { AbsoluteFill } from 'remotion';
import { scene } from '../data';
import { FitCheck } from '../kit/fit';
import { color, contentW, font, onTick, space, type } from '../kit/theme';
import { cue } from '../kit/timing';
import { Chip, HazardRule, Rise, SceneTitle } from '../kit/UI';
import { WindowStrip } from '../kit/WindowStrip';
import { Cap, Show, Source, panel } from './parts';

const s = scene('problem');
const cVision = onTick(cue(s, 'Then a vision'));
const cShift = cue(s, 'During the first');
const cQ7 = onTick(cue(s, 'QNX 7 could'));
const cQ8 = cue(s, 'QNX 8.0 removed');
const cWont = cue(s, 'This package will');

const LINES = [
  { at: -20, text: 'A robot arm on a packaging line, steered by one control task.', tone: color.ink },
  { at: cVision, text: "A vision package, another company's binary, is installed on the same controller.", tone: color.accent },
  { at: cShift, text: 'Its image search takes every processor cycle it can get.', tone: color.accent },
];

export const S1Problem: React.FC = () => {
  const cardW = (contentW - 40) / 2;
  return (
    <AbsoluteFill>
      <div style={{ position: 'absolute', left: space.margin, top: 116 }}>
        <SceneTitle title="A control task, once every 10 ms." start={-20} ruleW={560} />
      </div>
      <div style={{ position: 'absolute', left: space.margin, top: 250 }}>
        <WindowStrip width={contentW} start={0} w0={5.0} hogFrom={cVision} />
      </div>

      {/* the story, in three lines, until the QNX 7 / QNX 8.0 card replaces it */}
      <Show from={-20} to={cQ7 - 6} style={{ left: space.margin, top: 640, width: contentW }}>
        {LINES.map((l, i) => (
          <Rise key={i} start={l.at} style={{ marginBottom: 14 }}>
            <Cap size={type.lead} tone={l.tone} weight={600} style={{ whiteSpace: 'nowrap' }}>
              {l.text}
            </Cap>
            <FitCheck text={l.text} width={contentW} size={type.lead} weight={600} />
          </Rise>
        ))}
      </Show>

      <Show from={cQ7} style={{ left: space.margin, top: 616, width: contentW }}>
        <HazardRule width={contentW} start={cQ7} style={{ marginBottom: 20 }} />
        <div style={{ display: 'flex', gap: 40 }}>
          <div style={panel({ width: cardW, height: 200, borderColor: color.accent2 })}>
            <Cap tone={color.accent2} size={type.lead} weight={700} style={{ fontFamily: font.title, textTransform: 'uppercase', letterSpacing: 1 }}>QNX 7</Cap>
            <Cap size={type.body} weight={500} style={{ marginTop: 8 }}>adaptive partitioning: a fixed share of the processor for a whole program</Cap>
          </div>
          <Show from={cQ8} style={{ position: 'relative' }}>
            <div style={panel({ width: cardW, height: 200, borderColor: color.accent })}>
              <Cap tone={color.accent} size={type.lead} weight={700} style={{ fontFamily: font.title, textTransform: 'uppercase', letterSpacing: 1 }}>QNX 8.0</Cap>
              <Cap size={type.body} weight={500} style={{ marginTop: 8 }}>removed; what remains works per thread, and only for threads that agree</Cap>
            </div>
          </Show>
        </div>
        <FitCheck text="adaptive partitioning: a fixed share of the processor for a whole program" width={cardW - 60} size={type.body} weight={500} wrap />
      </Show>
      <Show from={cWont} style={{ right: space.margin, top: 124, textAlign: 'right' }}>
        <Chip filled start={cWont}>this package will not agree</Chip>
        <Source style={{ marginTop: 14 }}>docs/research.md section 1</Source>
      </Show>
    </AbsoluteFill>
  );
};
