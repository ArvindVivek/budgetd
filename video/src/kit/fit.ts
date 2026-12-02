// Text-fit assertions. `fits(text, width, size)` measures with the real bundled fonts (canvas, after the
// fonts have loaded); `useFit` fails the render with a message naming the text when it does not fit.
import React, { useEffect } from 'react';
import { cancelRender } from 'remotion';
import { font } from './theme';

let ctx: CanvasRenderingContext2D | null = null;

export function textWidth(text: string, size: number, weight: number | string = 400, family: string = font.sans): number {
  if (typeof document === 'undefined') return 0;
  ctx = ctx ?? document.createElement('canvas').getContext('2d');
  if (!ctx) return 0;
  ctx.font = `${weight} ${size}px ${family}`;
  return ctx.measureText(text).width;
}

/** Does `text` fit on one line within `width`? */
export const fits = (text: string, width: number, size: number, weight: number | string = 400, family: string = font.sans) => textWidth(text, size, weight, family) <= width;

/** Does the longest word of `text` fit within `width`? (For wrapping containers: a word must never break.) */
export const wordsFit = (text: string, width: number, size: number, weight: number | string = 400, family: string = font.sans) =>
  text.split(/\s+/).every((w) => textWidth(w, size, weight, family) <= width);

/** Fails the render (naming the text) when `text` overflows `width`. `wrap` checks the longest word only. */
export function useFit(text: string, width: number, size: number, opts: { weight?: number | string; family?: string; wrap?: boolean } = {}) {
  useEffect(() => {
    if (typeof document === 'undefined') return;
    document.fonts.ready.then(() => {
      const ok = opts.wrap ? wordsFit(text, width, size, opts.weight, opts.family) : fits(text, width, size, opts.weight, opts.family);
      if (!ok) cancelRender(new Error(`text does not fit: "${text}" at ${size}px needs more than ${width}px`));
    });
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [text, width, size]);
}

/** Component form of useFit for places where a hook cannot be called. */
export const FitCheck: React.FC<{ text: string; width: number; size: number; weight?: number | string; family?: string; wrap?: boolean }> = ({ text, width, size, weight, family, wrap }) => {
  useFit(text, width, size, { weight, family, wrap });
  return null;
};
