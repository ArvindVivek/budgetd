// The whole video: one Sequence per scene from data.ts, a persistent header, and either the
// recorded voiceover (when video/voiceover.mp3 exists) or burned-in captions (when it does not).
import React from 'react';
import { Audio, Sequence, staticFile, useCurrentFrame } from 'remotion';
import { product, scenes } from './data';
import { FPS } from './kit/theme';
import { sceneFrames, sceneFrom } from './kit/timing';
import { LayoutAudit } from './kit/Audit';
import { Backdrop, Captions, hasVoiceover, Header } from './kit/UI';
import { S1Problem } from './scenes/S1Problem';
import { S2Live } from './scenes/S2Live';
import { S3Result } from './scenes/S3Result';
import { S4Qnx } from './scenes/S4Qnx';
import { Outro, S5Numbers } from './scenes/S5Numbers';

// Scene id -> picture. Scene changes are a hard cut on a tick (the first frame of a window), so no fade.
const pictures: Record<string, { C: React.FC }> = {
  problem: { C: S1Problem },
  live: { C: S2Live },
  result: { C: S3Result },
  qnx: { C: S4Qnx },
  numbers: { C: S5Numbers },
  outro: { C: Outro },
};

export const totalFrames = Math.round(scenes[scenes.length - 1].end * FPS);

export type VideoProps = { captions: 'auto' | 'on' | 'off'; audit?: boolean };

export const Video: React.FC<VideoProps> = ({ captions, audit }) => {
  const frame = useCurrentFrame();
  const current = scenes.find((s) => frame >= sceneFrom(s) && frame < sceneFrom(s) + sceneFrames(s)) ?? scenes[scenes.length - 1];
  const showCaptions = captions === 'on' || (captions === 'auto' && !hasVoiceover);
  return (
    <Backdrop>
      {scenes.map((s) => {
        const p = pictures[s.id];
        if (!p) throw new Error(`no picture for scene "${s.id}"`);
        const dur = sceneFrames(s);
        return (
          <Sequence key={s.id} from={sceneFrom(s)} durationInFrames={dur} name={s.id}>
            <p.C />
          </Sequence>
        );
      })}
      {current.label ? <Header product={product.name} label={current.label} target={product.target} /> : null}
      {showCaptions ? <Captions scenes={scenes} /> : null}
      {hasVoiceover ? <Audio src={staticFile('voiceover.wav')} /> : null}
    </Backdrop>
  );
};
