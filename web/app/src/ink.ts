import { inverse, LIMITS, pointWidth, transformPoint } from './model.ts';
import type { Matrix, NotePage, Point, Stroke, Tool, ToolSettings } from './model.ts';
import type { Former } from './form.ts';

const MAX_RASTER_PIXELS = 4_000_000;

export function rasterDimensions(width: number, height: number, requestedScale = 1) {
  if (![width, height, requestedScale].every(value => Number.isFinite(value) && value > 0)) {
    throw new Error('Cannot size page canvas: dimensions and raster scale must be positive finite numbers. Reopen the PDF.');
  }
  const scale = Math.min(requestedScale, Math.sqrt(MAX_RASTER_PIXELS / width / height));
  const rasterWidth = Math.min(MAX_RASTER_PIXELS, Math.max(1, Math.floor(width * scale)));
  return { width: rasterWidth, height: Math.min(Math.floor(MAX_RASTER_PIXELS / rasterWidth), Math.max(1, Math.floor(height * scale))), scale };
}

function distanceSquared(a: PointXY, b: PointXY) { return (a.x - b.x) ** 2 + (a.y - b.y) ** 2; }
type PointXY = Pick<Point, 'x' | 'y'>;

function segmentOutline(a: PointXY, b: PointXY, radiusA: number, radiusB: number): PointXY[] {
  const length = Math.hypot(b.x - a.x, b.y - a.y);
  if (!length) return [];
  const nx = -(b.y - a.y) / length, ny = (b.x - a.x) / length;
  return [
    { x: a.x - nx * radiusA, y: a.y - ny * radiusA },
    { x: b.x - nx * radiusB, y: b.y - ny * radiusB },
    { x: b.x + nx * radiusB, y: b.y + ny * radiusB },
    { x: a.x + nx * radiusA, y: a.y + ny * radiusA },
  ];
}

type PathSink = Pick<CanvasRenderingContext2D, 'moveTo' | 'lineTo' | 'arc' | 'closePath'>;

function appendPoint(ctx: PathSink, stroke: Stroke, index: number, userUnit: number, origin: PointXY) {
  const sample = stroke.points[index]!;
  const point = { x: sample.x - origin.x, y: sample.y - origin.y };
  const radius = pointWidth(stroke, sample, userUnit) / 2;
  ctx.moveTo(point.x + radius, point.y);
  ctx.arc(point.x, point.y, radius, 0, Math.PI * 2);
  if (index === 0) return;
  const previousSample = stroke.points[index - 1]!;
  const previous = { x: previousSample.x - origin.x, y: previousSample.y - origin.y };
  const previousRadius = pointWidth(stroke, previousSample, userUnit) / 2;
  const outline = segmentOutline(previous, point, previousRadius, radius);
  if (!outline.length) return;
  ctx.moveTo(outline[0]!.x, outline[0]!.y);
  for (const vertex of outline.slice(1)) ctx.lineTo(vertex.x, vertex.y);
  ctx.closePath();
  ctx.moveTo(previous.x + previousRadius, previous.y);
  ctx.arc(previous.x, previous.y, previousRadius, 0, Math.PI * 2);
}

/** Draws a stroke in page units. */
export function drawStroke(ctx: CanvasRenderingContext2D, stroke: Stroke): void {
  ctx.fillStyle = stroke.color;
  if (stroke.tool === 'highlighter') { ctx.globalAlpha = 0.47; ctx.globalCompositeOperation = 'multiply'; }
  ctx.beginPath();
  for (let i = 0; i < stroke.points.length; i++) appendPoint(ctx, stroke, i, 1, { x: 0, y: 0 });
  ctx.fill();
}

/** Use the owned double-precision matrix: Canvas getTransform may already have rounded it. */
function renderingFrame(ctx: CanvasRenderingContext2D, transform: Matrix): PointXY {
  const [a, b, c, d, e, f] = transform;
  const inverted = inverse(transform);
  const origin = { x: inverted[4], y: inverted[5] };
  // Compose in JS before passing the small translation and local path to Canvas.
  ctx.setTransform(a, b, c, d, a * origin.x + c * origin.y + e, b * origin.x + d * origin.y + f);
  return origin;
}

/** Only the side button is held and nothing presses on the surface: a pen in the air that still counts as "down". */
function sideButtonOnly(event: PointerEvent): boolean { return event.buttons === 2 && event.pressure === 0; }
/** Whether the pen's tip or eraser end is on the surface. */
function touching(event: PointerEvent): boolean { return event.pressure > 0 || (event.buttons & 33) !== 0; }

/** Follows one contact that the ink surface does not handle itself. Spots are in page units. */
export interface ContactHandler { move(spot: Point, event: PointerEvent): void; end(spot: Point, event: PointerEvent): void; cancel(): void }
interface Callbacks {
  onStroke: (stroke: Stroke) => void;
  /** Asked at the start of each stroke. */
  former?: (stroke: Stroke) => Former | undefined;
  onGesture?: (active: boolean) => void;
  /** A bound/render failure disables input and discards unfinished ink. Call setEnabled(true) after repair. */
  onError?: (error: Error) => void;
  /** Takes over a contact of the eraser or of the tool `other`. */
  onContact?: (tool: Tool, spot: Point, event: PointerEvent) => ContactHandler | undefined;
  /** A finger that would scroll was put down and lifted without moving, with the tool `other`. */
  onTap?: (spot: Point, event: PointerEvent) => void;
}

type Gesture = {
  pointerId: number; inverse: Matrix; userUnit: number; last: Point;
  settings: ToolSettings; page: NotePage;
  /** Drawn with a finger, so a second one turns it into scrolling. */
  finger: boolean;
} & ({ kind: 'draw'; stroke: Stroke; former: Former | undefined } | { kind: 'other'; handler: ContactHandler });

export class InkSurface {
  private readonly live: HTMLCanvasElement;
  private readonly callbacks: Callbacks;
  private readonly liveContext: CanvasRenderingContext2D;
  private readonly listeners = new AbortController();
  private page?: NotePage;
  private transform: Matrix = [1, 0, 0, 1, 0, 0];
  private settings: ToolSettings = { tool: 'pen', color: '#202b3b', width: 2, pressure: true };
  private enabled = true;
  private gesture?: Gesture;
  /** Tool while the pen's side button is held; undefined keeps the selected tool. */
  private sideButton?: Tool = 'eraser';
  /** Whether new contacts are ignored. One that has begun goes on. */
  private paused = false;
  /** Whether one finger draws. Two still scroll. */
  private fingerDraws = false;
  /** A pen whose side button went down before its tip did. */
  private hovering?: number;
  private browserTouch = true;
  private glide?: number;
  private pan?: { trail: { x: number; y: number; time: number }[]; pointerId: number; x: number; y: number; parent: HTMLElement; from: PointXY; tap: boolean; moved: boolean };
  /** How strokes of the marker look while they are drawn. */
  private marker = { opacity: '0.47', blend: 'multiply' };
  private cssWidth = 1;
  private cssHeight = 1;

  constructor(live: HTMLCanvasElement, callbacks: Callbacks) {
    this.live = live;
    this.callbacks = callbacks;
    const liveContext = live.getContext('2d');
    if (!liveContext) throw new Error('This browser cannot draw here. Close other pages and reload.');
    this.liveContext = liveContext;
    const options = { signal: this.listeners.signal };
    live.addEventListener('pointerdown', this.down, options);
    live.addEventListener('pointermove', this.move, options);
    live.addEventListener('pointerup', this.up, options);
    live.addEventListener('pointercancel', this.abandon, options);
    live.addEventListener('lostpointercapture', this.abandon, options);
    // The button may be released where this canvas does not hear of it.
    live.addEventListener('pointerleave', event => { if (this.hovering === event.pointerId) this.hovering = undefined; }, options);
    // A held side button would otherwise open the context menu over the page.
    live.addEventListener('contextmenu', event => { if ((event as PointerEvent).pointerType === 'pen' || this.gesture || this.hovering !== undefined) event.preventDefault(); }, options);
    this.updateTouchAction();
  }

  setPage(page: NotePage, transform: Matrix, width: number, height: number, rasterScale: number): void {
    this.cancel();
    inverse(transform);
    const raster = rasterDimensions(width, height, rasterScale);
    this.page = page;
    this.transform = [...transform];
    this.cssWidth = width;
    this.cssHeight = height;
    this.live.width = raster.width;
    this.live.height = raster.height;
  }

  setSettings(settings: ToolSettings): void {
    if (!Number.isFinite(settings.width) || settings.width <= 0) throw new Error('Cannot select ink width. Choose a positive finite width.');
    this.settings = { ...settings };
    this.updateTouchAction();
  }

  setSideButton(tool: Tool | undefined): void { this.sideButton = tool; }

  setPaused(paused: boolean): void { this.paused = paused; }

  setMarker(opacity: string, blend: string): void { this.marker = { opacity, blend }; }

  /** Shows something above the page that is not part of it, in page units, or clears it. */
  overlay(draw?: (ctx: CanvasRenderingContext2D) => void): void { this.clear(this.liveContext); if (draw) { this.liveContext.save(); this.pageTransform(this.liveContext); draw(this.liveContext); this.liveContext.restore(); } }

  setFingerDraws(draws: boolean): void { this.fingerDraws = draws; }

  setEnabled(enabled: boolean): void { if (!enabled) this.cancel(); this.enabled = enabled; }

  cancel(): void {
    const pointerId = this.gesture?.pointerId ?? this.pan?.pointerId;
    const active = !!this.gesture || !!this.pan, handler = this.gesture?.kind === 'other' ? this.gesture.handler : undefined;
    this.gesture = undefined;
    this.pan = undefined;
    if (active) this.clear(this.liveContext);
    this.mark(false);
    handler?.cancel();
    if (pointerId !== undefined && this.live.hasPointerCapture(pointerId)) this.live.releasePointerCapture(pointerId);
    if (active) this.callbacks.onGesture?.(false);
  }

  destroy(): void { this.cancel(); this.listeners.abort(); }

  private mark(on: boolean) { this.live.style.opacity = on ? this.marker.opacity : '1'; this.live.style.mixBlendMode = on ? this.marker.blend : ''; }

  /** Whether the browser may zoom, and scroll with the hand tool. Without it one finger is followed here, and two are left to the owner of this surface. */
  setBrowserTouch(allowed: boolean): void { this.browserTouch = allowed; this.updateTouchAction(); }

  private updateTouchAction() {
    if (!this.browserTouch) { this.live.style.touchAction = 'none'; return; }
    // Browser pinch is retained. Drawing mode supplies one-finger panning, with no custom pinch recognizer.
    this.live.style.touchAction = this.settings.tool === 'hand' ? 'pan-x pan-y pinch-zoom' : 'pinch-zoom';
  }

  private clear(ctx: CanvasRenderingContext2D) {
    ctx.setTransform(1, 0, 0, 1, 0, 0);
    ctx.clearRect(0, 0, ctx.canvas.width, ctx.canvas.height);
  }

  private pageTransform(ctx: CanvasRenderingContext2D): Matrix {
    const sx = ctx.canvas.width / this.cssWidth, sy = ctx.canvas.height / this.cssHeight;
    const [a, b, c, d, e, f] = this.transform;
    const transform: Matrix = [a * sx, b * sy, c * sx, d * sy, e * sx, f * sy];
    ctx.setTransform(...transform);
    return transform;
  }

  private sample(event: PointerEvent, transform: Matrix, previous?: Point): Point {
    const rect = this.live.getBoundingClientRect();
    const [x, y] = transformPoint(transform, (event.clientX - rect.left) * this.cssWidth / rect.width, (event.clientY - rect.top) * this.cssHeight / rect.height);
    if (![x, y, event.timeStamp].every(Number.isFinite)) throw new Error('Cannot record pointer coordinates on this canvas. Reopen the page before continuing.');
    const pressure = event.pointerType === 'mouse' ? 0.5 : event.pressure > 0 ? event.pressure : previous?.pressure ?? 0.5;
    return { x, y, pressure: Math.max(0, Math.min(1, pressure)), time: event.timeStamp, tiltX: event.tiltX, tiltY: event.tiltY };
  }

  private scrollParent(): HTMLElement {
    for (let parent = this.live.parentElement; parent; parent = parent.parentElement) {
      const style = getComputedStyle(parent);
      if (/(auto|scroll)/.test(style.overflow + style.overflowX + style.overflowY)) return parent;
    }
    return document.scrollingElement as HTMLElement;
  }

  private fail(error: unknown) {
    this.setEnabled(false);
    const reason = error instanceof Error ? error : new Error(String(error));
    if (this.callbacks.onError) this.callbacks.onError(reason);
    else throw reason;
  }

  /** The tool for one pen contact. Fixed at contact, so nothing has to be restored and no stroke changes halfway. */
  private penTool(event: PointerEvent): Tool | undefined {
    if (event.button === 5 || event.buttons & 32) return 'eraser';
    return event.button === 2 || event.buttons & 2 ? this.sideButton : undefined;
  }

  private down = (event: PointerEvent) => {
    if (!this.enabled || this.paused || !this.page || (event.pointerType === 'mouse' && (!event.isPrimary || event.button !== 0))) return;
    if (event.pointerType === 'pen') {
      if (![0, 2, 5].includes(event.button)) return;
      if (sideButtonOnly(event)) { this.hovering = event.pointerId; return; }
    }
    this.begin(event);
  };

  private begin(event: PointerEvent) {
    this.hovering = undefined;
    if (!this.enabled || this.paused || !this.page) return;
    if (event.pointerType !== 'pen' && event.pointerType !== 'mouse' && event.pointerType !== 'touch') return;
    const second = event.pointerType === 'touch' && !!this.gesture?.finger;
    if (second) this.cancel();
    if (this.gesture) return;
    if (this.pan && event.pointerType === 'pen') this.cancel();
    if (this.pan) return;
    // Where all contacts are handled here, the eraser of a pen works with the hand tool as well.
    const erasing = !this.browserTouch && event.pointerType === 'pen' && this.penTool(event) === 'eraser';
    if ((this.settings.tool === 'hand' && !erasing) || (event.pointerType === 'touch' && (second || !this.fingerDraws))) {
      if (this.browserTouch && this.settings.tool === 'hand' && event.pointerType === 'touch') return;
      this.pan = { trail: [], pointerId: event.pointerId, x: event.clientX, y: event.clientY, parent: this.scrollParent(), from: { x: event.clientX, y: event.clientY }, tap: event.pointerType === 'touch' && !second && this.settings.tool === 'other', moved: false };
    } else {
      const settings = { ...this.settings, ...(event.pointerType === 'pen' && { tool: this.penTool(event) ?? this.settings.tool }) };
      const page = this.page;
      const inverted = inverse(this.transform);
      let point: Point;
      try { point = this.sample(event, inverted); } catch (error) { this.fail(error); return; }
      const base = { pointerId: event.pointerId, inverse: inverted, userUnit: page.userUnit, last: point, settings, page, finger: event.pointerType === 'touch' };
      const handler = settings.tool === 'eraser' || settings.tool === 'other' ? this.callbacks.onContact?.(settings.tool, point, event) : undefined;
      if (handler) this.gesture = { ...base, kind: 'other', handler };
      else if (settings.tool === 'other') { event.preventDefault(); return; }
      else if (settings.tool === 'pen' || settings.tool === 'highlighter') {
        const stroke: Stroke = { id: crypto.randomUUID(), tool: settings.tool, color: settings.color, width: settings.width,
          pressure: settings.tool === 'highlighter' ? false : settings.pressure, points: [point] };
        this.gesture = { ...base, kind: 'draw', stroke, former: this.callbacks.former?.(stroke) };
        this.clear(this.liveContext); this.mark(stroke.tool === 'highlighter');
        this.paintLive(this.gesture, 0);
      }
    }
    event.preventDefault();
    this.live.setPointerCapture(event.pointerId);
    this.callbacks.onGesture?.(true);
  }

  private paintLive(gesture: Extract<Gesture, { kind: 'draw' }>, index: number) {
    const transform = this.pageTransform(this.liveContext);
    const origin = renderingFrame(this.liveContext, transform);
    this.liveContext.fillStyle = gesture.stroke.color;
    this.liveContext.beginPath();
    appendPoint(this.liveContext, gesture.stroke, index, gesture.userUnit, origin);
    this.liveContext.fill();
  }

  private move = (event: PointerEvent) => {
    if (event.pointerType === 'pen') {
      // While a side button stays down, touching and lifting the tip arrive as moves, not as pointerdown and pointerup.
      if (sideButtonOnly(event)) {
        if (this.gesture?.pointerId === event.pointerId) this.finish(event.pointerId, event);
        else if (this.pan?.pointerId === event.pointerId) this.cancel();
        this.hovering = event.pointerId;
        return;
      }
      if (this.hovering === event.pointerId) {
        this.hovering = undefined;
        if (touching(event)) { this.begin(event); return; }
      }
    }
    this.track(event);
  };

  private track(event: PointerEvent) {
    if (this.pan?.pointerId === event.pointerId) {
      event.preventDefault();
      if (Math.hypot(event.clientX - this.pan.from.x, event.clientY - this.pan.from.y) > 8) { this.pan.tap = false; this.pan.moved = true; }
      const { trail } = this.pan; trail.push({ x: event.clientX, y: event.clientY, time: event.timeStamp }); while (trail.length > 2 && event.timeStamp - trail[0]!.time > 90) trail.shift();
      this.pan.parent.scrollLeft -= event.clientX - this.pan.x;
      this.pan.parent.scrollTop -= event.clientY - this.pan.y;
      this.pan.x = event.clientX;
      this.pan.y = event.clientY;
      return;
    }
    const gesture = this.gesture;
    if (!gesture || gesture.pointerId !== event.pointerId) return;
    event.preventDefault();
    try {
      const coalesced = event.getCoalescedEvents?.();
      const samples = coalesced?.length ? coalesced : [event];
      for (const sample of samples) {
        const point = this.sample(sample, gesture.inverse, gesture.last);
        if (![point.x, point.y, point.time].every(Number.isFinite)) throw new Error('Cannot record invalid pointer coordinates. Cancelled this stroke; reload before continuing.');
        if (distanceSquared(point, gesture.last) === 0 && point.pressure === gesture.last.pressure) continue;
        if (gesture.kind === 'draw') {
          if (gesture.stroke.points.length >= LIMITS.points) throw new Error('This stroke is too long.');
          const first = gesture.former ? gesture.former.add(point) : gesture.stroke.points.push(point) - 1;
          if (!first) this.clear(this.liveContext);
          for (let i = first; i < gesture.stroke.points.length; i++) this.paintLive(gesture, i);
        } else gesture.handler.move(point, sample);
        gesture.last = point;
      }
    } catch (error) { this.fail(error); }
  }

  /** Lets the page run on after a finger that was still moving, as the browser does where it scrolls itself. */
  private glideOn(parent: HTMLElement, trail: { x: number; y: number; time: number }[], now: number) {
    const [first] = trail, last = trail.at(-1);
    if (!first || !last || last.time - first.time < 8 || now - last.time > 60) return;
    let x = (first.x - last.x) / (last.time - first.time), y = (first.y - last.y) / (last.time - first.time), before = performance.now(), left = parent.scrollLeft, top = parent.scrollTop;
    const step = (time: number) => {
      const passed = Math.max(0, Math.min(50, time - before)); before = time; left += x * passed; top += y * passed; parent.scrollLeft = left; parent.scrollTop = top;
      const slower = Math.exp(-passed / 325); x *= slower; y *= slower; this.glide = Math.hypot(x, y) > .03 ? requestAnimationFrame(step) : undefined;
    };
    if (Math.hypot(x, y) > .15) this.glide = requestAnimationFrame(step);
  }
  stopGlide(): void { if (this.glide !== undefined) cancelAnimationFrame(this.glide); this.glide = undefined; }

  private up = (event: PointerEvent) => {
    if (this.hovering === event.pointerId) this.hovering = undefined;
    if (this.pan?.pointerId === event.pointerId) {
      const { tap, moved, trail, parent } = this.pan; this.cancel(); if (moved && !this.browserTouch && event.pointerType === 'touch' && event.type === 'pointerup') this.glideOn(parent, trail, event.timeStamp);
      if (tap && event.type === 'pointerup' && this.page) this.callbacks.onTap?.(this.sample(event, inverse(this.transform)), event);
      return;
    }
    if (this.gesture?.pointerId !== event.pointerId) return;
    this.track(event);
    this.finish(event.pointerId, event);
  };

  private finish(pointerId: number, event: PointerEvent) {
    const gesture = this.gesture;
    if (!gesture) return;
    this.gesture = undefined;
    this.clear(this.liveContext);
    this.mark(false);
    if (this.live.hasPointerCapture(pointerId)) this.live.releasePointerCapture(pointerId);
    this.callbacks.onGesture?.(false);
    try {
      if (gesture.kind === 'draw') { gesture.former?.end(); this.callbacks.onStroke(gesture.stroke); }
      else gesture.handler.end(gesture.last, event);
    } catch (error) { this.fail(error); }
  }

  private abandon = (event: PointerEvent) => {
    if (event.type === 'pointercancel' && this.hovering === event.pointerId) this.hovering = undefined;
    if (this.gesture?.pointerId === event.pointerId || this.pan?.pointerId === event.pointerId) this.cancel();
  };
}
