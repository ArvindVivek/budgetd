// Scene 5, the measured numbers; then the silent end card (its own scene, `Outro`).
import React from 'react';
import { AbsoluteFill, useCurrentFrame } from 'remotion';
import { numbers, product, scene, targetCaption } from '../data';
import { Counter } from '../kit/Charts';
import { FitCheck } from '../kit/fit';
import { color, contentW, font, onTick, space, tw, type } from '../kit/theme';
import { CHIP_Y } from './layout';
import { cue } from '../kit/timing';
import { Chip, QnxLogo, Rise, SceneTitle } from '../kit/UI';
import { BigNumber, Cap, Show, panel } from './parts';

const s = scene('numbers');
const cOne = cue(s, '1.4 percent');
const cGroup = cue(s, 'single group');
const cSixteen = cue(s, '4.75 percent');
const cTen = onTick(cue(s, 'Ten programs written'));
const cRandom = cue(s, 'and so did');
const cLate = onTick(cue(s, 'Late releases'));

const J = numbers.judged;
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
  const cardW = (contentW - 48) / 3;
  const T = numbers.trace;
  const traceText = `${T.late} of ${T.releases.toLocaleString('en-US')} late releases over 3 ms, all from the host or the guest's network stack`;
  const dur1 = Math.min(30, cOne - 2);
  const dur2 = Math.min(30, cSixteen - cGroup + 6);
  return (
    <AbsoluteFill>
      <div style={{ position: 'absolute', left: space.margin, top: 116 }}>
        <SceneTitle title="The measured numbers" start={-10} ruleW={520} />
      </div>

      {/* where it ran, then budgetd's own cost */}
      <Show from={-10} to={cTen - 6} style={{ left: space.margin, top: 260, width: contentW }}>
        <div style={{ display: 'flex', gap: 24 }}>
          <div style={panel({ width: cardW, height: 300, borderColor: color.muted })}>
            <Cap size={type.small} tone={color.muted} weight={700}>where it ran</Cap>
            <Cap size={36} weight={700} style={{ marginTop: 8 }}>QEMU/KVM inside Windows 11 · no other guest running</Cap>
          </div>
          <div style={panel({ width: cardW, height: 300, opacity: 0.4 + 0.6 * tw(frame, cOne - dur1, 12) })}>
            <BigNumber tone={color.accent} size={120}>
              {frame < cOne - dur1 ? '–' : <Counter value={numbers.cpu.one.percent} decimals={2} suffix=" %" start={0} by={cOne} dur={dur1} />}
            </BigNumber>
            <Cap>of one processor, one group</Cap>
          </div>
          <div style={panel({ width: cardW, height: 300, opacity: 0.4 + 0.6 * tw(frame, cSixteen - dur2, 12) })}>
            <BigNumber tone={color.accent} size={120}>
              {frame < cSixteen - dur2 ? '–' : <Counter value={numbers.cpu.sixteen.percent} decimals={2} suffix=" %" start={0} by={cSixteen} dur={dur2} />}
            </BigNumber>
            <Cap>of one processor, sixteen groups</Cap>
          </div>
        </div>
        <FitCheck text="QEMU/KVM inside Windows 11" width={cardW - 56} size={36} weight={700} wrap />
      </Show>

      {/* ten and ten */}
      <Show from={cTen} to={cLate - 6} style={{ left: space.margin, top: 260, width: contentW }}>
        {[
          { at: cTen, label: '10 programs written by an AI model', n: J.model.programs },
          { at: cRandom, label: '10 random programs', n: J.random.programs },
        ].map((r, i) => (
          <Show key={i} from={r.at} style={{ position: 'relative', marginBottom: 24 }}>
            <div style={panel({ width: contentW, height: 190, display: 'flex', alignItems: 'center', gap: 48 })}>
              <div style={{ width: 760 }}>
                <Cap size={type.lead} weight={700}>{r.label}</Cap>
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
        <div style={panel({ width: contentW, height: 200, borderColor: color.accent, display: 'flex', alignItems: 'center' })}>
          <Cap size={type.lead} weight={700} style={{ textWrap: 'balance' } as React.CSSProperties}>{traceText}</Cap>
        </div>
        <div style={{ display: 'flex', gap: 40, marginTop: 24 }}>
          <div style={panel({ width: (contentW - 40) / 2, height: 220, borderColor: color.fail })}>
            <BigNumber tone={color.fail} size={110}>
              <Counter value={T.late} start={cLate + 8} dur={12} />
            </BigNumber>
            <Cap>late releases over 3 ms</Cap>
          </div>
          <div style={panel({ width: (contentW - 40) / 2, height: 220 })}>
            <BigNumber tone={color.accent2} size={110}>
              <Counter value={T.releases} start={cLate + 8} dur={30} />
            </BigNumber>
            <Cap>releases in 20 traced runs</Cap>
          </div>
        </div>
      </Show>

      <div style={{ position: 'absolute', left: space.margin, top: CHIP_Y }}>
        <Chip mono start={-10} tone={color.muted}>{targetCaption}</Chip>
      </div>
    </AbsoluteFill>
  );
};

/** The silent end card, in the shared layout: name, repo, licence and category, the QNX logo. */
export const Outro: React.FC = () => {
  const frame = useCurrentFrame();
  const a = tw(frame, 0, 14);
  return (
    <AbsoluteFill>
      <div style={{ position: 'absolute', left: space.margin, top: 190, width: contentW, opacity: a, transform: `translateY(${(1 - a) * 16}px)` }}>
        <div style={{ fontFamily: font.mono, fontSize: 176, fontWeight: 700, color: color.accent, letterSpacing: -6, lineHeight: '190px' }}>{product.name}</div>
        <div style={{ fontSize: 50, fontWeight: 600, lineHeight: '64px', marginTop: 34, maxWidth: 1400 }}>{product.tagline}</div>
        <Rise start={10} style={{ fontFamily: font.mono, fontSize: 54, fontWeight: 700, marginTop: 40, color: color.accent }}>
          {product.repo}
        </Rise>
        <div style={{ display: 'flex', gap: 18, marginTop: 34 }}>
          <Chip start={18}>{product.license}</Chip>
          <Chip start={24}>{product.category}</Chip>
          <Chip start={30} tone={color.muted} style={{ color: color.ink }}>{product.event}</Chip>
        </div>
        <Rise start={38} style={{ display: 'flex', alignItems: 'center', gap: 22, marginTop: 40, fontSize: type.lead, fontWeight: 600, color: color.muted }}>
          <span>built for and measured on</span>
          <QnxLogo height={60} />
          <span style={{ color: color.ink }}>8.0</span>
        </Rise>
        <Rise start={46} style={{ marginTop: 28, fontSize: type.body, fontWeight: 600, color: color.muted }}>every number is in evidence/</Rise>
      </div>
    </AbsoluteFill>
  );
};
