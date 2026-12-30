/** A frame to move, resize and turn things with. Nothing here knows what the things are, how they are drawn or stored. */
export interface Spot { x: number; y: number }
export interface Rect { x: number; y: number; width: number; height: number }


interface BoxHost {
  /** Called when moving or resizing begins. Returns a picture of the selection, which is then moved instead of it. */
  lift(): HTMLCanvasElement | undefined;
  /** The box was let go at a new place, or at the old one if `rect` is undefined. `angle` is how far it was turned about its middle, clockwise in radians. The picture stays until the promise is done. */
  drop(rect: Rect | undefined, angle: number): Promise<void>;
  /** The eraser end or the side button of a pen came down on the box. That is meant for what lies below. */
  beneath(event: PointerEvent): void;
  /** A tap without movement, in page units. */
  tap(spot: Spot, event: PointerEvent): void;
}
const HANDLES = ['nw', 'n', 'ne', 'e', 'se', 's', 'sw', 'w'] as const;
type Handle = typeof HANDLES[number];
/** An angle, moved to a quarter turn if it is close to one, or to steps of 15 degrees with `steps`. */
export function evenTurn(angle: number, steps = false): number {
  const step = Math.PI / (steps ? 12 : 2), near = Math.round(angle / step) * step;
  return steps || Math.abs(angle - near) < .05 ? near : angle;
}

/** A frame around the selection. Pen, mouse and finger can drag it; corners keep the proportions, sides stretch. */
export class SelectionBox {
  private readonly box = document.createElement('div');
  private readonly host: BoxHost;
  private rect: Rect | undefined; private zoom = 1; private stretch = true;
  private drag: { id: number; handle: Handle | 'turn' | undefined; x: number; y: number; from: Rect; now: Rect; angle: number; moved: boolean; picture?: HTMLCanvasElement } | undefined;

  constructor(parent: HTMLElement, host: BoxHost) {
    this.host = host; this.box.className = 'selection-box'; this.box.hidden = true; this.box.setAttribute('role', 'group'); this.box.setAttribute('aria-label', 'Selection');
    for (const name of [...HANDLES, 'turn']) { const handle = document.createElement('span'); handle.dataset.handle = name; this.box.append(handle); }
    this.box.addEventListener('pointerdown', event => this.down(event)); this.box.addEventListener('pointermove', event => this.move(event));
    this.box.addEventListener('pointerup', event => this.up(event));
    for (const type of ['pointercancel', 'lostpointercapture'] as const) this.box.addEventListener(type, event => { if (this.drag?.id === event.pointerId) this.cancel(); });
    this.box.addEventListener('contextmenu', event => event.preventDefault());
    parent.append(this.box);
  }
  get dragging() { return !!this.drag; }
  /** Without `stretch` only the corners resize, for things that have to keep their proportions. `turn` offers to turn them. */
  show(rect: Rect, zoom: number, stretch: boolean, turn = false): void {
    this.cancel(); this.box.classList.toggle('turn', turn); this.rect = rect; this.zoom = zoom; this.stretch = stretch; this.box.hidden = false; this.place(rect);
  }
  hide(): void { this.cancel(); this.rect = undefined; this.box.hidden = true; }
  cancel(): void { if (this.drag) this.end(undefined); }

  private place({ x, y, width, height }: Rect) {
    const { style } = this.box; style.left = `${x * this.zoom}px`; style.top = `${y * this.zoom}px`; style.width = `${width * this.zoom}px`; style.height = `${height * this.zoom}px`;
    // On something small the handles would leave no room to grab it.
    this.box.dataset.size = Math.min(width, height) * this.zoom < 44 ? 'small' : ''; this.box.classList.toggle('stretch', this.stretch);
  }
  private down(event: PointerEvent) {
    event.stopPropagation();
    if (!this.drag && event.pointerType === 'pen' && (event.button > 0 || event.buttons & 34)) { event.preventDefault(); this.host.beneath(event); return; }
    if (this.drag || !this.rect || (event.pointerType === 'mouse' && event.button !== 0)) return;
    event.preventDefault(); this.box.setPointerCapture(event.pointerId);
    this.drag = { id: event.pointerId, handle: (event.target as HTMLElement).dataset.handle as Handle | 'turn' | undefined, x: event.clientX, y: event.clientY, from: this.rect, now: this.rect, angle: 0, moved: false };
  }
  /** What lies below has scrolled during a drag. The box stays under the pointer. */
  scrolled(dx: number, dy: number, event: PointerEvent): void { if (!this.drag) return; this.drag.x -= dx; this.drag.y -= dy; this.move(event); }
  private move(event: PointerEvent) {
    const { drag, zoom } = this;
    // With the side button already held, touching the page arrives as a movement.
    if (!drag && event.pointerType === 'pen' && event.buttons & 34 && event.pressure > 0) { this.host.beneath(event); return; }
    if (drag?.id !== event.pointerId) return;
    event.preventDefault();
    const dx = (event.clientX - drag.x) / zoom, dy = (event.clientY - drag.y) / zoom;
    if (!drag.moved) {
      if (Math.hypot(dx, dy) * zoom < (event.pointerType === 'mouse' ? 3 : 6)) return;
      drag.moved = true; const picture = this.host.lift(); this.box.classList.add('dragging');
      if (picture) { drag.picture = picture; this.box.prepend(picture); }
    }
    if (drag.handle === 'turn') {
      const sheet = this.box.parentElement!.getBoundingClientRect(), x = sheet.x + (drag.from.x + drag.from.width / 2) * zoom, y = sheet.y + (drag.from.y + drag.from.height / 2) * zoom;
      drag.angle = evenTurn(Math.atan2(event.clientY - y, event.clientX - x) - Math.atan2(drag.y - y, drag.x - x), event.shiftKey); this.box.style.rotate = `${drag.angle}rad`; return;
    }
    this.place(drag.now = resized(drag.from, drag.handle, dx, dy, event.shiftKey && !drag.handle));
  }
  private up(event: PointerEvent) {
    const { drag } = this;
    if (drag?.id !== event.pointerId) return;
    event.preventDefault(); this.move(event);
    if (drag.moved) { this.end(drag.now); return; }
    this.end(undefined); if (drag.handle) return;
    const box = this.box.getBoundingClientRect(); this.host.tap({ x: drag.from.x + (event.clientX - box.x) / this.zoom, y: drag.from.y + (event.clientY - box.y) / this.zoom }, event);
  }
  private end(rect: Rect | undefined) {
    const { drag } = this; this.drag = undefined;
    if (!drag) return;
    if (this.box.hasPointerCapture(drag.id)) this.box.releasePointerCapture(drag.id);
    if (!rect) this.place(drag.from);
    const settle = () => { drag.picture?.remove(); if (!this.drag) { this.box.style.rotate = ''; this.box.classList.remove('dragging'); } };
    if (drag.moved) this.host.drop(rect, rect ? drag.angle : 0).then(settle, settle); else settle();
  }
}
/** The frame after dragging one of its handles, or all of it. `straight` keeps to one direction. */
export function resized(from: Rect, handle: Handle | undefined, dx: number, dy: number, straight = false): Rect {
  if (!handle) { if (straight) { if (Math.abs(dx) > Math.abs(dy)) dy = 0; else dx = 0; } return { ...from, x: from.x + dx, y: from.y + dy }; }
  const smallest = (size: number) => Math.min(size, 4), west = handle.includes('w'), north = handle.includes('n');
  let width = Math.max(smallest(from.width), from.width + (west ? -dx : handle.includes('e') ? dx : 0)), height = Math.max(smallest(from.height), from.height + (north ? -dy : handle.includes('s') ? dy : 0));
  if (handle.length === 2) {
    // Follow the direction in which the corner was pulled further.
    const across = from.width ? width / from.width : 0, down = from.height ? height / from.height : 0, larger = Math.abs(across - 1) * from.width > Math.abs(down - 1) * from.height ? across : down;
    const scale = Math.max(larger, Math.min(1, 4 / Math.max(from.width, from.height, 1e-9))); width = from.width * scale; height = from.height * scale;
  }
  return { x: west ? from.x + from.width - width : from.x, y: north ? from.y + from.height - height : from.y, width, height };
}
