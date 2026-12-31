import { pointWidth } from './model.ts';
import type { Point, Stroke } from './model.ts';

/** `lines` smooths what is drawn, `hand` holds back small movements. */
export interface Steady { lines: 'off' | 'light' | 'strong'; hand: 'off' | 'still' | 'heavy' }
/** Gives a stroke its points while it is drawn. Both return the first point that looks different now. */
export interface Former { add(point: Point): number; end(): number }

interface Tools {
  HEAPF64: Float64Array;
  _tools_line_begin(smooth: number, amount: number, steady: number, zoom: number, width: number, x: number, y: number, pressure: number, time: number): void;
  _tools_line_move(x: number, y: number, pressure: number, time: number): number;
  _tools_shape(kind: number, x1: number, y1: number, x2: number, y2: number, width: number, equal: number, centered: number): void;
  _tools_line_end(): number; _tools_line_count(): number; _tools_line_points(): number;
}
let tools: Tools | undefined, loading: Promise<void> | undefined;

/** Loads Xournal++'s stabilizers and shapes. They run here and not in the worker, because the line has to follow the pen at once. */
export function loadTools(): Promise<void> {
  return loading ??= (async () => {
    const { default: load } = await import(/* @vite-ignore */ new URL('core/xournalpp-tools.js', document.baseURI).href) as { default: () => Promise<Tools> };
    tools = await load();
  })().catch(error => { loading = undefined; throw error; });
}

/** Nothing if it is switched off or still loading: the line is then drawn as it comes. */
export function smoother(stroke: Stroke, { lines, hand }: Steady, zoom: number): Former | undefined {
  const core = tools, first = stroke.points[0];
  if (!core || !first || (lines === 'off' && hand === 'off')) return undefined;
  const factor = (point: Point) => stroke.pressure ? pointWidth(stroke, point) / stroke.width : -1;
  let last = first;
  core._tools_line_begin(lines === 'off' ? 0 : lines === 'light' ? 2 : 1, lines === 'light' ? .5 : 20, hand === 'off' ? 0 : hand === 'still' ? 1 : 2, zoom, stroke.width, first.x, first.y, factor(first), first.time);
  const take = (from: number) => {
    const count = core._tools_line_count(), start = core._tools_line_points() / 8, values = core.HEAPF64;
    stroke.points.length = Math.min(from, stroke.points.length);
    for (let i = from; i < count; i++) {
      const width = values[start + 3 * i + 2]!;
      // The inverse of pointWidth()
      stroke.points.push({ ...last, x: values[start + 3 * i]!, y: values[start + 3 * i + 1]!, pressure: stroke.pressure ? (width / stroke.width - .25) / 1.5 : last.pressure });
    }
    return from;
  };
  return { add: point => { last = point; return take(core._tools_line_move(point.x, point.y, factor(point), point.time)); }, end: () => take(core._tools_line_end()) };
}

/** What the shape tool draws from where the pen is put down to where it is lifted. `free` recognizes a drawing instead. */
export const SHAPES = { free: 'What I draw', line: 'Line', arrow: 'Arrow', arrows: 'Double arrow', rectangle: 'Rectangle', ellipse: 'Ellipse', axes: 'Axes' };
export interface Shape { kind: keyof typeof SHAPES; equal: boolean; centered: boolean }

export function shaper(stroke: Stroke, { kind, equal, centered }: Shape): Former | undefined {
  const core = tools, first = stroke.points[0];
  if (!core || !first || kind === 'free') return undefined;
  const number = Object.keys(SHAPES).indexOf(kind) - 1;
  const add = (point: Point) => {
    core._tools_shape(number, first.x, first.y, point.x, point.y, stroke.width, equal ? 1 : 0, centered ? 1 : 0);
    const start = core._tools_line_points() / 8;
    stroke.points = Array.from({ length: core._tools_line_count() }, (_, i) => ({ ...first, x: core.HEAPF64[start + 3 * i]!, y: core.HEAPF64[start + 3 * i + 1]! }));
    return 0;
  };
  return { add, end: () => stroke.points.length };
}
