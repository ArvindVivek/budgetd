// The whole film: one Sequence per scene from data.ts and either the recorded voiceover (when
// video/voiceover.mp3 exists) or burned-in captions (when it does not). Graphic scenes carry the header (name,
// scene, "running on QNX 8.0"); scenes on the take give the stage the whole top of the frame. The stage leaves
// only 54 px of margin at each side, too little for a badge, so take scenes carry no header; the disclosure chip
// and the header of the graphic scenes on either side name the target.
// Scene changes are a hard cut on a tick (the first frame of a window), so there is no fade between scenes.
import React from 'react';
import { Audio, Sequence, staticFile, useCurrentFrame } from 'remotion';
import { product, scenes, takeScenes } from './data';
import { LayoutAudit } from './kit/Audit';
import { FPS } from './kit/theme';
import { sceneFrames, sceneFrom } from './kit/timing';
import { Backdrop, Captions, hasVoiceover, Header } from './kit/UI';
import { Close, EndCard, Interfaces, Metronome, Runs } from './scenes/graphics';
import { Cap, Flood, Kill, Neighbour, Senders, Window } from './scenes/takes';

const End: React.FC = () => <EndCard start={-10} />;

const pictures: Record<string, React.FC> = {
  metronome: Metronome,
  neighbour: Neighbour,
  cap: Cap,
  window: Window,
  interfaces: Interfaces,
  kill: Kill,
  flood: Flood,
  senders: Senders,
  runs: Runs,
  close: Close,
  end: End,
};

export const totalFrames = Math.round(scenes[scenes.length - 1].end * FPS);

export type VideoProps = { captions: 'auto' | 'on' | 'off'; audit?: boolean };

export const Video: React.FC<VideoProps> = ({ captions, audit }) => {
  const frame = useCurrentFrame();
  const current = scenes.find((s) => frame >= sceneFrom(s) && frame < sceneFrom(s) + sceneFrames(s)) ?? scenes[scenes.length - 1];
  const showCaptions = captions === 'on' || (captions === 'auto' && !hasVoiceover);
  const header = current.label && !takeScenes.includes(current.id);
  return (
    <Backdrop>
      <div id="budgetd-root" style={{ position: 'absolute', inset: 0 }}>
        {scenes.map((s) => {
          const C = pictures[s.id];
          if (!C) throw new Error(`no picture for scene "${s.id}"`);
          return (
            <Sequence key={s.id} from={sceneFrom(s)} durationInFrames={sceneFrames(s)} name={s.id}>
              <C />
            </Sequence>
          );
        })}
        {header ? <Header product={product.name} label={current.label} target={product.target} /> : null}
        {showCaptions ? <Captions scenes={scenes} /> : null}
        {audit ? <LayoutAudit rootId="budgetd-root" /> : null}
      </div>
      {hasVoiceover ? <Audio src={staticFile('voiceover.wav')} /> : null}
    </Backdrop>
  );
};
