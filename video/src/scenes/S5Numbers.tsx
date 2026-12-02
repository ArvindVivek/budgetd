// Scene 5, the measured numbers, and the end card from 169 s.
import React from 'react';
import { AbsoluteFill, useCurrentFrame } from 'remotion';
import { numbers, product, scene, END_CARD_FROM } from '../data';
import { Counter } from '../kit/Charts';
import { FitCheck } from '../kit/fit';
import { color, contentW, font, onTick, space, tw, type } from '../kit/theme';
import { cue } from '../kit/timing';
import { Chip, QnxLogo, SceneTitle } from '../kit/UI';
import { BigNumber, Cap, Show, Source, panel } from './parts';

const s = scene('numbers');
const cOne = cue(s, 'Budgetd used');
const cSixteen = cue(s, 'and 4.75');
const cTen = onTick(cue(s, 'Of ten programs'));
const cRandom = cue(s, 'and neither');
const cLate = onTick(cue(s, 'Late releases'));
const END = Math.round((END_CARD_FROM - s.start) * 30);

const J = numbers.judged;
const ALONE = `the loop alone, without budgetd, had one too in ${numbers.trace.aloneRuns} of ${numbers.trace.aloneRuns} runs`;
const Pips: React.FC<{ n: number; start: number }> = ({ n, start }) => {
  const frame = useCurrentFrame();
  return (
    <div style={{ display: 'flex', gap: 12 }}>
      {Array.from({ length: n }).map((_, i) => {
        const a = tw(frame, start + i * 3, 8);
        return <div key={i} style={{ width: 44, height: 44, borderRadius: 8, background: color.pass, opacity: a, transform: `scale(${0.6 + 0.4 * a})` }} />;
      })}
    </div>
  );
};

export const S5Numbers: React.FC = () => {
  const frame = useCurrentFrame();
  const cardW = (contentW - 40) / 2;
  const T = numbers.trace;
  const traceText = `${T.late} of ${T.releases.toLocaleString('en-US')} late releases over 3 ms in ${T.runs} traced runs: the host's timer delivery or the guest's network stack, not budgetd`;
  const endA = tw(frame, END, 14);
  return (
    <AbsoluteFill>
      <div style={{ position: 'absolute', left: space.margin, top: 116 }}>
        <SceneTitle title="The measured numbers" start={-10} ruleW={520} />
      </div>
      <div style={{ position: 'absolute', right: space.margin, top: 130 }}>
        <Chip start={-10} mono tone={color.muted}>QEMU/KVM · no other guest running</Chip>
        <Source style={{ marginTop: 6, textAlign: 'right' }}>{numbers.otherGuests.source}</Source>
      </div>

      {/* budgetd's own cost */}
      <Show from={cOne - 6} to={cTen - 6} style={{ left: space.margin, top: 260, width: contentW }}>
        <div style={{ display: 'flex', gap: 40 }}>
          <div style={panel({ width: cardW, height: 300 })}>
            <BigNumber tone={color.accent} size={120}>
              <Counter value={numbers.cpu.one.percent} decimals={2} suffix=" %" start={cOne} dur={30} />
            </BigNumber>
            <Cap>of one processor, one group</Cap>
            <Source style={{ marginTop: 10 }}>evidence/final/summary.csv, row S9/1</Source>
          </div>
          <Show from={cSixteen} style={{ position: 'relative' }}>
            <div style={panel({ width: cardW, height: 300 })}>
              <BigNumber tone={color.accent} size={120}>
                <Counter value={numbers.cpu.sixteen.percent} decimals={2} suffix=" %" start={cSixteen} dur={30} />
              </BigNumber>
              <Cap>of one processor, sixteen groups</Cap>
              <Source style={{ marginTop: 10 }}>evidence/final/summary.csv, row S9/16</Source>
            </div>
          </Show>
        </div>
        <FitCheck text="evidence/final/summary.csv, row S9/16" width={cardW - 56} size={type.small} family={font.mono} />
      </Show>

      {/* ten and ten */}
      <Show from={cTen} to={cLate - 6} style={{ left: space.margin, top: 260, width: contentW }}>
        {[
          { at: cTen, label: '10 programs written by an AI model', src: J.model.source, n: J.model.programs },
          { at: cRandom, label: '10 random programs', src: J.random.source, n: J.random.programs },
        ].map((r, i) => (
          <Show key={i} from={r.at} style={{ position: 'relative', marginBottom: 24 }}>
            <div style={panel({ width: contentW, height: 190, display: 'flex', alignItems: 'center', gap: 48 })}>
              <div style={{ width: 760 }}>
                <Cap size={type.lead} weight={700}>{r.label}</Cap>
                <Source>{r.src}</Source>
              </div>
              <Pips n={r.n} start={r.at + 6} />
              <BigNumber tone={color.pass} size={84}>
                0 <span style={{ fontFamily: font.sans, fontSize: type.body, fontWeight: 700 }}>breaches</span>
              </BigNumber>
            </div>
          </Show>
        ))}
        <FitCheck text="10 programs written by an AI model" width={760} size={type.lead} weight={700} wrap />
      </Show>

      {/* the late releases, traced */}
      <Show from={cLate} style={{ left: space.margin, top: 260, width: contentW }}>
        <div style={panel({ width: contentW, height: 270, borderColor: color.accent })}>
          <Cap size={type.lead} weight={700} style={{ textWrap: 'balance' } as React.CSSProperties}>{traceText}</Cap>
          <Source style={{ marginTop: 14 }}>{T.source}</Source>
          <Source style={{ marginTop: -6 }}>{ALONE}</Source>
          <FitCheck text={ALONE} width={contentW - 56} size={type.small} family={font.mono} />
        </div>
      </Show>

      {/* end card, inside the close */}
      <div style={{ position: 'absolute', left: space.margin, top: 600, width: contentW, height: 236, opacity: endA, transform: `translateY(${(1 - endA) * 16}px)` }}>
        <div style={panel({ width: contentW, height: 236, borderColor: color.accent, display: 'flex', alignItems: 'center', justifyContent: 'space-between' })}>
          <div>
            <Cap mono size={44} tone={color.accent} weight={700}>{product.repo}</Cap>
            <Cap size={type.body} weight={500} tone={color.ink} style={{ marginTop: 6 }}>
              {product.license} · {product.category} · {product.event}
            </Cap>
            <Cap size={type.body} weight={600} tone={color.muted} style={{ marginTop: 4 }}>every number is in evidence/</Cap>
          </div>
          <div style={{ display: 'flex', alignItems: 'center', gap: 20 }}>
            <QnxLogo height={60} />
            <Cap size={type.body} weight={700}>8.0</Cap>
          </div>
        </div>
        <FitCheck text={`${product.license} · ${product.category} · ${product.event}`} width={1200} size={type.body} weight={500} />
      </div>
    </AbsoluteFill>
  );
};
