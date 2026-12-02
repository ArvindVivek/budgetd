// Geometry shared by the scenes: the content bands, the label slots and the checks on them.
// Labels and cards are placed from this table, never ad hoc; two slots in the same scene may not overlap,
// and the gap between neighbours is at least `GUTTER`. `assertSlots` runs at import, so a bad table fails
// the render before any frame is drawn.
import { band, contentW, space } from '../kit/theme';

export const GUTTER = 24;
export const X0 = space.margin;
export const W0 = contentW;
export const TOP = band.contentTop; // 116
/** Bottom of the content when a scene carries the lower-left target caption chip. */
export const BOTTOM_WITH_CHIP = 836;
export const CHIP_Y = 844;
export const BOTTOM = band.contentBottom; // 900

export type Slot = { y: number; h: number; x?: number; w?: number };

/** Throws when two slots overlap or sit closer than the gutter (slots with different x ranges are independent). */
export function assertSlots(scene: string, slots: Record<string, Slot>, bottom = BOTTOM) {
  const list = Object.entries(slots);
  for (const [name, s] of list) {
    if (s.y < TOP || s.y + s.h > bottom) throw new Error(`layout ${scene}: slot "${name}" (y ${s.y}..${s.y + s.h}) leaves the content band ${TOP}..${bottom}`);
  }
  for (let i = 0; i < list.length; i++) {
    for (let j = i + 1; j < list.length; j++) {
      const [an, a] = list[i];
      const [bn, b] = list[j];
      const ax0 = a.x ?? X0;
      const ax1 = ax0 + (a.w ?? W0);
      const bx0 = b.x ?? X0;
      const bx1 = bx0 + (b.w ?? W0);
      if (ax1 + GUTTER > bx0 && bx1 + GUTTER > ax0) {
        // same columns: rows must be at least a gutter apart
        const gap = Math.max(a.y, b.y) - Math.min(a.y + a.h, b.y + b.h);
        if (gap < GUTTER && !(a.y + a.h <= b.y || b.y + b.h <= a.y)) throw new Error(`layout ${scene}: slots "${an}" and "${bn}" overlap`);
        if (a.y + a.h <= b.y && b.y - (a.y + a.h) < GUTTER) throw new Error(`layout ${scene}: slots "${an}" and "${bn}" are closer than ${GUTTER} px`);
        if (b.y + b.h <= a.y && a.y - (b.y + b.h) < GUTTER) throw new Error(`layout ${scene}: slots "${an}" and "${bn}" are closer than ${GUTTER} px`);
      }
    }
  }
}

// Scene 2: terminal on top, the strip and a card beside it below.
export const S2 = {
  term: { y: TOP, h: 386 },
  strip: { y: TOP + 386 + GUTTER, h: 290, x: X0, w: 1100 },
  card: { y: TOP + 386 + GUTTER, h: 290, x: X0 + 1100 + 40, w: W0 - 1100 - 40 },
};
assertSlots('live', S2, CHIP_Y - GUTTER);

// Scene 3: the server diagram above the terminal (chip below).
export const S3 = { diag: { y: TOP, h: 300 }, term: { y: TOP + 300 + GUTTER, h: CHIP_Y - GUTTER - (TOP + 300 + GUTTER) } };
assertSlots('result', S3, CHIP_Y - GUTTER);
