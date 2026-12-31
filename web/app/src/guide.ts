import { evenTurn } from './select.ts';
import type { Spot } from './select.ts';
import type { Place } from './form.ts';
import type { Area, Picture } from './protocol.ts';

interface Host {
  picture(compass: boolean, size: number, scale: number, area: Area): Promise<Picture | undefined>;
  /** From the window to the page. */
  spot(x: number, y: number): Spot;
  zoom(): number;
  /** Whether a pen or finger is drawing. The hand that holds it must not move the guide. */
  busy(): boolean;
}
const CM = 28.34, EDGE = .12, SIZES = { setsquare: [4.5, 15], compass: [.5, 10] } as const;
export type Kind = keyof typeof SIZES;

/** A setsquare or compass that lies on the page. Handles move, turn and resize it, as do one or two fingers on it. */
export class Guide {
  private readonly host: Host; private readonly box = document.createElement('div'); private readonly canvas = document.createElement('canvas'); private readonly angle = document.createElement('output');
  private now: Place | undefined; private drawn = '';
  private readonly fingers = new Map<number, Spot>(); private grip: { id: number; kind: string; from: Place; at: Spot } | undefined;

  constructor(parent: HTMLElement, host: Host) {
    this.host = host; this.box.className = 'guide'; this.box.hidden = true; this.box.append(this.canvas, this.angle);
    for (const [kind, name] of [['move', 'Move'], ['turn', 'Turn'], ['size', 'Resize']] as const) { const grip = document.createElement('span'); grip.dataset.grip = kind; grip.title = name; this.box.append(grip); }
    this.box.addEventListener('pointerdown', event => {
      const kind = (event.target as HTMLElement).dataset.grip;
      if (!kind) return;
      event.stopPropagation(); event.preventDefault();
      if (!this.now || this.grip || host.busy()) return;
      this.box.setPointerCapture(event.pointerId); this.grip = { id: event.pointerId, kind, from: { ...this.now }, at: host.spot(event.clientX, event.clientY) };
    });
    this.box.addEventListener('pointermove', event => { if (this.grip?.id === event.pointerId) this.drag(host.spot(event.clientX, event.clientY), event.shiftKey); });
    for (const type of ['pointerup', 'pointercancel', 'lostpointercapture'] as const) this.box.addEventListener(type, event => { if (this.grip?.id === event.pointerId) { this.grip = undefined; this.show(); } });
    parent.append(this.box);
  }
  get place() { return this.now; }
  get kind(): Kind | undefined { return this.now && (this.now.compass ? 'compass' : 'setsquare'); }

  /** Puts one down at a place of the page, or takes it away. */
  set(kind: Kind | undefined, at: Spot): void { this.fingers.clear(); this.grip = undefined; this.now = kind && { ...at, compass: kind === 'compass', rotation: 0, size: kind === 'compass' ? 3 : 8 }; this.show(); }

  private limit(size: number) { const [least, most] = SIZES[this.kind!]; return Math.max(least, Math.min(most, size)); }
  private drag(to: Spot, steps: boolean) {
    const { kind, from, at } = this.grip!, now = this.now!;
    if (kind === 'move') { now.x = from.x + to.x - at.x; now.y = from.y + to.y - at.y; }
    else if (kind === 'turn') now.rotation = evenTurn(from.rotation + Math.atan2(to.y - from.y, to.x - from.x) - Math.atan2(at.y - from.y, at.x - from.x), steps);
    else now.size = this.limit(from.size * Math.hypot(to.x - from.x, to.y - from.y) / Math.max(1, Math.hypot(at.x - from.x, at.y - from.y)));
    this.show();
  }
  private contains({ x, y }: Spot): boolean {
    const { now } = this;
    if (!now) return false;
    const dx = (x - now.x) / CM, dy = (y - now.y) / CM, c = Math.cos(now.rotation), s = Math.sin(now.rotation), across = c * dx + s * dy, down = c * dy - s * dx;
    return now.compass ? Math.hypot(across, down) <= now.size : down >= 0 && down + Math.abs(across) <= now.size;
  }

  /** Takes a finger that comes down on the guide. */
  finger(event: PointerEvent): boolean {
    if (this.host.busy() || (event.target as HTMLElement).dataset.grip || this.fingers.size > 1) return false;
    if (event.isPrimary) this.fingers.clear();
    const spot = this.host.spot(event.clientX, event.clientY);
    // The second one may be beside it
    if (!this.fingers.size && !this.contains(spot)) return false;
    this.fingers.set(event.pointerId, spot); return true;
  }
  fingerMoved(event: PointerEvent): void {
    const before = this.fingers.get(event.pointerId), { now } = this;
    if (!before || !now || this.host.busy()) return;
    const to = this.host.spot(event.clientX, event.clientY), other = [...this.fingers].find(([id]) => id !== event.pointerId)?.[1];
    if (!other) { now.x += to.x - before.x; now.y += to.y - before.y; }
    else {
      // The finger that rests is the centre
      const size = this.limit(now.size * Math.hypot(to.x - other.x, to.y - other.y) / Math.max(1, Math.hypot(before.x - other.x, before.y - other.y))), factor = size / now.size;
      const turn = Math.atan2(to.y - other.y, to.x - other.x) - Math.atan2(before.y - other.y, before.x - other.x), c = Math.cos(turn), s = Math.sin(turn), dx = now.x - other.x, dy = now.y - other.y;
      now.x = other.x + factor * (c * dx - s * dy); now.y = other.y + factor * (s * dx + c * dy); now.rotation += turn; now.size = size;
    }
    this.fingers.set(event.pointerId, to); this.show();
  }
  fingerLifted(event: PointerEvent): void { if (this.fingers.delete(event.pointerId) && !this.fingers.size) this.show(); }

  /** Has to be called after zooming. */
  show(): void {
    const { now, box } = this; box.hidden = !now;
    if (!now) return;
    const { compass, x, y, rotation, size } = now, zoom = this.host.zoom(), unit = CM * zoom, { style } = box, degrees = rotation * 180 / Math.PI, angle = Math.abs(degrees - 180 * Math.round(degrees / 180));
    style.left = `${x * zoom}px`; style.top = `${y * zoom}px`; style.rotate = `${rotation}rad`; style.setProperty('--size', `${size * unit}px`); style.setProperty('--turn', `${-rotation}rad`); box.dataset.kind = this.kind;
    const reach = size + EDGE; Object.assign(this.canvas.style, { left: `${-reach * unit}px`, top: `${-(compass ? reach : EDGE) * unit}px`, width: `${2 * reach * unit}px`, height: `${(compass ? 2 * reach : reach + EDGE) * unit}px` });
    this.angle.textContent = `${angle.toFixed(1)}°`;
    // Sharp again once it rests
    const scale = Math.min(zoom * (devicePixelRatio || 1), 3), key = `${compass} ${size.toFixed(3)} ${scale}`;
    if (this.drawn === key || this.grip || this.fingers.size) return;
    this.drawn = key; void this.host.picture(compass, size, scale, { x: -reach * CM, y: -(compass ? reach : EDGE) * CM, width: 2 * reach * CM, height: (compass ? 2 * reach : reach + EDGE) * CM }).then(picture => {
      if (!picture || this.drawn !== key) return;
      this.canvas.width = picture.width; this.canvas.height = picture.height; this.canvas.getContext('2d')!.putImageData(new ImageData(new Uint8ClampedArray(picture.pixels), picture.width, picture.height), 0, 0);
    });
  }
}
