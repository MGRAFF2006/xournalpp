export const LIMITS = { strokes: 1_000_000, points: 2_000_000 };
export type Matrix = [number, number, number, number, number, number];
export interface Point { x: number; y: number; pressure: number; time: number; tiltX?: number; tiltY?: number }
export interface Stroke { id: string; tool: 'pen' | 'highlighter'; color: string; width: number; pressure: boolean; points: Point[] }
export interface NotePage { index: number; width: number; height: number; userUnit: number; strokes: Stroke[] }
/** `other` leaves every contact to `Callbacks.onContact` of the ink surface. */
export type Tool = Stroke['tool'] | 'eraser' | 'hand' | 'other';
export interface ToolSettings { tool: Tool; color: string; width: number; pressure: boolean }

export function transformPoint(m: Matrix, x: number, y: number): [number, number] {
  return [m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]];
}
export function inverse(m: Matrix): Matrix {
  const d = m[0] * m[3] - m[1] * m[2];
  if (!Number.isFinite(d) || d === 0) throw new Error('This page has no size. Open the file again.');
  return [m[3] / d, -m[1] / d, -m[2] / d, m[0] / d, (m[2] * m[5] - m[3] * m[4]) / d, (m[1] * m[4] - m[0] * m[5]) / d];
}
export function pointWidth(stroke: Stroke, point: Point, userUnit = 1): number {
  return stroke.width * (stroke.pressure ? 0.25 + 1.5 * point.pressure : 1) / userUnit;
}
