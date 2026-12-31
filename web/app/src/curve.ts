import type { ContactHandler } from './ink.ts';
import { curvePoints } from './form.ts';
import type { Knot } from './form.ts';
import type { Spot } from './select.ts';

interface Host {
  overlay(draw?: (context: CanvasRenderingContext2D) => void): void;
  zoom(): number;
  looks(): { color: string; width: number };
  /** The curve is done and has to get onto the page. */
  finish(page: number, points: Spot[]): void;
  changed(): void;
}
/** How near counts as the same place, in pixels. */
const NEAR = 14;

/** Draws a curve through places that are tapped. Dragging bends it there. It closes at the first place and ends at the last one. */
export class Curve {
  private readonly host: Host; private knots: Knot[] = []; private page = 0;
  constructor(host: Host) { this.host = host; }

  get active() { return this.knots.length > 0; }

  contact(page: number, from: Spot): ContactHandler {
    if (page !== this.page) this.end();
    this.page = page; const before = this.knots.map(knot => ({ ...knot })), first = this.knots[0], last = this.knots.at(-1);
    const near = (spot: Spot, knot: Spot | undefined) => !!knot && Math.hypot(spot.x - knot.x, spot.y - knot.y) * this.host.zoom() < NEAR;
    const closing = this.knots.length > 1 && near(from, first), ending = !closing && near(from, last);
    if (closing) this.knots.push({ ...first! });
    else if (!ending) this.knots.push({ x: from.x, y: from.y, tx: 0, ty: 0 });
    let moved = false; this.draw(); this.host.changed();
    return {
      move: spot => {
        moved ||= !near(spot, from);
        // Closed, it goes on as it began
        if (closing || !moved) return;
        const knot = this.knots.at(-1)!; knot.tx = spot.x - knot.x; knot.ty = spot.y - knot.y; this.draw();
      },
      end: () => { if (closing || (ending && !moved)) this.end(); else this.draw(); },
      cancel: () => { this.knots = before; this.draw(); this.host.changed(); },
    };
  }

  /** Takes the last place away. */
  back(): void { this.knots.pop(); this.draw(); this.host.changed(); }

  /** Puts the curve onto the page as far as it goes. */
  end(): void {
    if (!this.knots.length) return;
    const points = this.knots.length > 1 ? curvePoints(this.knots) : []; this.knots = []; this.draw();
    if (points.length > 1) this.host.finish(this.page, points);
    this.host.changed();
  }

  /** Has to be called when what lies above the page was cleared. */
  draw(): void {
    if (!this.knots.length) { this.host.overlay(); return; }
    const { knots } = this, { color, width } = this.host.looks(), pixel = 1 / this.host.zoom(), points = curvePoints(knots);
    this.host.overlay(context => {
      context.lineJoin = context.lineCap = 'round'; context.strokeStyle = color; context.lineWidth = width; context.beginPath();
      points.forEach(({ x, y }, i) => { if (i) context.lineTo(x, y); else context.moveTo(x, y); }); context.stroke();
      context.strokeStyle = '#3158c9'; context.lineWidth = 1.5 * pixel; context.beginPath();
      for (const { x, y, tx, ty } of knots) { context.moveTo(x - tx, y - ty); context.lineTo(x + tx, y + ty); } context.stroke();
      knots.forEach(({ x, y }, i) => { context.beginPath(); context.arc(x, y, 6 * pixel, 0, 7); context.fillStyle = i ? '#ffffffc0' : '#c3d2f8'; context.fill(); context.stroke(); });
    });
  }
}
