import './style.css';
import { CoreClient, obstacle } from './core.ts';
import { Curve } from './curve.ts';
import { listDrafts, loadDraft, removeDraft, storeDraft } from './drafts.ts';
import { drawStroke, InkSurface } from './ink.ts';
import type { ContactHandler } from './ink.ts';
import { Guide } from './guide.ts';
import type { Kind } from './guide.ts';
import { pointWidth } from './model.ts';
import type { Stroke, Tool } from './model.ts';
import { guided, LINES, loadTools, shaper, SHAPES, smoother } from './form.ts';
import type { Lines, Shape } from './form.ts';
import type { Page, Selection, Status } from './protocol.ts';
import { SelectionBox } from './select.ts';
import type { Rect, Spot } from './select.ts';
import { PageList } from './pages.ts';
import { PageStrip, pixelScale } from './strip.ts';
import { Typing } from './text.ts';

type ToolName = 'pen' | 'highlighter' | 'shape' | 'eraser' | 'text' | 'select' | 'hand';
const KEYS: Record<string, ToolName> = { p: 'pen', h: 'highlighter', g: 'shape', e: 'eraser', t: 'text', s: 'select', v: 'hand' };
/** The sizes and most of the colours of Xournal++ */
const WIDTHS: Record<'pen' | 'highlighter', Record<string, string>> = { pen: { '0.42': 'Very fine', '0.85': 'Fine', '1.41': 'Medium', '2.26': 'Thick', '5.67': 'Very thick' }, highlighter: { '2.83': 'Fine', '8.5': 'Medium', '19.84': 'Thick' } };
const COLOURS: Record<'pen' | 'highlighter', Record<string, string>> = { pen: { Black: '#000000', Blue: '#3333cc', Red: '#ff0000', Green: '#008000', Orange: '#ff8000', Purple: '#8000c0', Gray: '#808080' }, highlighter: { Yellow: '#ffff00', Green: '#00ff00', 'Light blue': '#00c0ff', Pink: '#ff80c0', Orange: '#ff8000' } };
const HINTS: Partial<Record<ToolName, string>> = { select: 'Draw around things, or tap one.', text: 'Tap a place or a text.', hand: 'Drag to scroll. Two fingers zoom.', shape: 'Draw a line, triangle, rectangle or circle by hand. It becomes even.' };
const choices = { pen: { color: '#000000', width: 1.41 }, shape: { color: '#000000', width: 1.41 }, highlighter: { color: '#ffff00', width: 8.5 }, eraser: { size: 5, whole: false }, text: { color: '#000000', size: 12, follow: true, around: false }, select: { box: false }, finger: false, lines: 'drawn' as Lines, form: { kind: 'free', equal: false, centered: false } as Shape };

const part = <T extends HTMLElement = HTMLElement>(name: string) => document.querySelector<T>(`[data-part="${name}"]`)!;
const text = (error: unknown) => error instanceof Error ? error.message : String(error);
const say = (message = '') => { part('message').textContent = message; };
const number = (color: string) => parseInt(color.slice(1), 16);

interface Open { id: string; name: string; page: number; /** Undefined fits the widest page. */ zoom: number | undefined; /** Changed since the newest copy. */ uncopied: boolean }
let open: Open | undefined, tool: ToolName = 'pen', chosen: Selection | undefined, chosenPicture: HTMLCanvasElement | undefined;
let status: Status = { undo: false, redo: false, changed: false };
let gesture = false, pinching = false, jumped: number | undefined, afterGesture: (() => void) | undefined, busy = 0;
let storing: Promise<void> | undefined, storeTimer: ReturnType<typeof setTimeout> | undefined, storeProblem = '', client: CoreClient | undefined;

try { Object.assign(choices, JSON.parse(localStorage.getItem('xournalpp:tools') ?? '{}')); } catch { /* The usual ones do. */ }
const remember = () => { try { localStorage.setItem('xournalpp:tools', JSON.stringify(choices)); } catch { /* Optional. */ } controls(); };

const scroll = part('scroll'), stage = part('stage'), live = part<HTMLCanvasElement>('live');
const strip = new PageStrip(scroll, part('strip'), view => client?.show(view));

function core(): CoreClient {
  return client ??= new CoreClient({
    part: drawn => strip.put(drawn),
    pages: rearranged,
    touched: touched => pages.touch(touched),
    status: now => { status = now; if (now.changed && open) { open.uncopied = true; storeSoon(); } controls(); },
    fatal: message => { part('stopped').hidden = false; part('stopped-why').textContent = message; void refreshDrafts(); },
  });
}
/** Runs one operation of the core and shows what went wrong. */
async function ask<T>(work: (core: CoreClient) => Promise<T>): Promise<T | undefined> {
  busy++; try { return await work(core()); } catch (error) { say(text(error)); return undefined; } finally { busy--; }
}

// Ink

const ink = new InkSurface(live, {
  onStroke: stroke => wrote(stroke),
  former: stroke => tool === 'shape' ? shaper(stroke, choices.form) : (guide.place && guided(stroke, guide.place)) ?? smoother(stroke, choices.lines, zoom()),
  onContact: (kind, spot, event) => contact(kind, spot, event),
  onTap: (_, event) => { const page = strip.at(event.clientX, event.clientY); if (page === undefined) return; activate(page); void tap(placeAt(event.clientX, event.clientY)); },
  onGesture: active => { gesture = active; if (!active) queueMicrotask(() => { if (gesture) return; const next = afterGesture; afterGesture = undefined; next?.(); follow(); }); },
  onError: error => { say(error.message); ink.setEnabled(true); },
});
ink.setBrowserTouch(false);

function wrote(stroke: Stroke) {
  if (!open) return;
  const even = tool === 'shape' && choices.form.kind === 'free';
  // Just a touch is no shape
  if (tool === 'shape' && !even && stroke.points.length === 1) return;
  put(open.page, stroke, even);
}
function put(page: number, stroke: Stroke, even = false) {
  const points = new Float64Array(Math.max(2, stroke.points.length) * 3);
  stroke.points.forEach((point, i) => { points[3 * i] = point.x; points[3 * i + 1] = point.y; points[3 * i + 2] = stroke.pressure && !even ? pointWidth(stroke, point) : 0; });
  // A dot is a line without length
  if (stroke.points.length === 1) points.copyWithin(3, 0, 3);
  strip.sketch(page, context => drawStroke(context, stroke));
  void ask(core => core.run('stroke', page, points, number(stroke.color), stroke.width, stroke.tool === 'highlighter', even)).then(evened => { if (even) say(evened ? '' : 'This was not recognized as a shape and stays as you drew it.'); });
}
function contact(kind: Tool, spot: Spot, event: PointerEvent): ContactHandler | undefined {
  if (!open) return undefined;
  if (kind === 'eraser') { curve.end(); return rub(spot); }
  return tool === 'shape' ? curve.contact(open.page, spot) : tool === 'text' ? write(spot) : lasso(spot, event);
}
/** The eraser. Movements that arrive while the core still works on earlier ones are sent together. */
function rub(from: Spot): ContactHandler {
  const { size, whole } = choices.eraser, { page } = open!; let last = from, waiting: number[] = [from.x, from.y], sending: Promise<void> | undefined; choose(undefined);
  const flush = async () => { while (waiting.length) { const spots = new Float64Array(waiting); waiting = []; await ask(core => core.run('erase', page, spots, size, whole)); } sending = undefined; };
  const rub = (to: Spot) => {
    // No gaps, however quick the hand is
    const steps = Math.max(1, Math.ceil(Math.hypot(to.x - last.x, to.y - last.y) / size)); for (let i = 1; i <= steps; i++) waiting.push(last.x + (to.x - last.x) * i / steps, last.y + (to.y - last.y) * i / steps);
    last = to; sending ??= flush();
    ink.overlay(context => { context.strokeStyle = '#536078'; context.lineWidth = 1 / zoom(); context.fillStyle = '#ffffff80'; context.fillRect(to.x - size, to.y - size, 2 * size, 2 * size); context.strokeRect(to.x - size, to.y - size, 2 * size, 2 * size); });
  };
  rub(from); const end = () => { void (async () => { await sending; await ask(core => core.run('eraseEnd')); })(); };
  return { move: rub, end, cancel: end };
}
function lasso(from: Spot, _: PointerEvent): ContactHandler {
  const { box } = choices.select, { page } = open!, outline = [from]; let last = from, far = 0;
  return {
    move: spot => {
      outline.push(spot); last = spot; far = Math.max(far, Math.hypot(spot.x - from.x, spot.y - from.y)); const shape = box ? [from, { x: spot.x, y: from.y }, spot, { x: from.x, y: spot.y }, from] : outline;
      ink.overlay(context => { context.beginPath(); shape.forEach(({ x, y }, i) => { if (i) context.lineTo(x, y); else context.moveTo(x, y); }); context.fillStyle = '#3158c914'; context.fill(); context.strokeStyle = '#3158c9'; context.lineWidth = 1.5 / zoom(); context.setLineDash([6 / zoom(), 4 / zoom()]); context.stroke(); });
    },
    end: spot => { if (far * zoom() < 8) { void tap(spot); return; } const spots = new Float64Array((box ? [from, last] : outline).flatMap(({ x, y }) => [x, y])); void ask(core => core.run('select', page, spots, box)).then(found => choose(found)); },
    cancel: () => {},
  };
}
/** Text is typed where the pen or mouse is lifted. In a text that is open already it puts the cursor and selects. */
function write(from: Spot): ContactHandler {
  const inside = typing.has(from), { page } = open!; if (inside) void typing.point(from, false);
  return { move: spot => { if (inside) void typing.point(spot, true); }, end: spot => { if (inside) typing.focus(); else startText(page, spot); }, cancel: () => {} };
}
const startText = (page: number, spot: Spot) => { const { color, size, follow, around } = choices.text; typing.begin(page, spot, { color: number(color), size, follow, around }); };
const guide = new Guide(stage, { picture: (...args) => ask(core => core.run('guide', ...args)), spot: (x, y) => placeAt(x, y), zoom: () => zoom(), busy: () => gesture });
const curve = new Curve({
  overlay: draw => ink.overlay(draw), zoom: () => zoom(), looks: () => choices.shape, changed: () => controls(),
  finish: (page, spots) => put(page, { id: crypto.randomUUID(), tool: 'pen', ...choices.shape, pressure: false, points: spots.map(spot => ({ ...spot, pressure: 1, time: 0 })) }),
});
/** Ends what is still being made: a curve or a text. */
const settle = () => { curve.end(); return typing.end(); };
const typing: Typing = new Typing(stage, { run: (op, ...args) => ask(core => core.run(op, ...args)) as never, changed: () => controls() });
async function tap({ x, y }: Spot) { if (open && tool === 'shape' && choices.form.kind === 'curve') curve.contact(open.page, { x, y }).end({ x, y, pressure: 1, time: 0 }, new PointerEvent('pointerup')); else if (open && tool === 'text') { if (typing.has({ x, y })) { typing.focus(); await typing.point({ x, y }, false); } else startText(open.page, { x, y }); } else if (open && tool === 'select') choose(await ask(core => core.run('selectAt', open!.page, x, y, 8 / zoom()))); }

// Selection

const frame = new SelectionBox(stage, {
  lift: () => { void ask(core => core.run('lift')); return chosenPicture; },
  drop: async (rect, angle) => {
    const from = chosen?.area;
    if (!from) return;
    const to = rect ? keepNear(rect) : from, fx = from.width > .001 ? to.width / from.width : 1, fy = from.height > .001 ? to.height / from.height : 1;
    await transform(fx, fy, to.x - fx * from.x, to.y - fy * from.y, angle);
  },
  beneath: event => { const { pointerId, pointerType, isPrimary, buttons, pressure, clientX, clientY, tiltX, tiltY } = event; live.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, cancelable: true, pointerId, pointerType, isPrimary, buttons, pressure, clientX, clientY, tiltX, tiltY, button: buttons & 32 ? 5 : 2 })); },
  tap: spot => void tap(spot),
});
async function transform(fx: number, fy: number, dx: number, dy: number, angle: number) { const now = await ask(core => core.run('drop', fx, fy, dx, dy, angle)); await choose(now); }
/** Something always stays on the page, so that nothing is lost beside it. */
function keepNear(rect: Rect): Rect {
  const { width, height } = strip.size(open!.page)!, across = Math.min(12, rect.width), down = Math.min(12, rect.height);
  return { ...rect, x: Math.max(across - rect.width, Math.min(width - across, rect.x)), y: Math.max(down - rect.height, Math.min(height - down, rect.y)) };
}
/** Shows a selection, or takes the frame away. */
async function choose(selection: Selection | undefined) {
  if (!selection) { if (chosen && client) void ask(core => core.run('selectNone')); chosen = chosenPicture = undefined; frame.hide(); controls(); return; }
  chosen = selection; chosenPicture = undefined; frame.show(selection.area, zoom(), selection.onlyInk, selection.onlyInk); controls();
  // Ready before anyone drags, as a finger does not wait
  const picture = await ask(core => core.run('picture', pixelScale(strip.size(open!.page)!, zoom())));
  if (!picture || chosen !== selection) return;
  const canvas = document.createElement('canvas'); canvas.width = picture.width; canvas.height = picture.height; canvas.getContext('2d')!.putImageData(new ImageData(new Uint8ClampedArray(picture.pixels), picture.width, picture.height), 0, 0); chosenPicture = canvas;
}

// Pages and zoom

const pages = new PageList(part('pages'), {
  picture: (page, scale) => ask(core => core.run('thumbnail', page, scale)),
  go: page => go(page), move: (page, to) => void changePages('pageMove', page, to),
});
/** Where to look once the pages are rearranged: at a page, or where the present one went. */
let lookAt: number | undefined;
async function changePages(op: 'pageMove' | 'pageAdd' | 'pageDuplicate' | 'pageDelete', page: number, to = 0) {
  if (!open || gesture) return;
  await settle(); void choose(undefined); lookAt = op === 'pageMove' ? to : op === 'pageDuplicate' ? page + 1 : page;
  await ask(core => op === 'pageMove' ? core.run(op, page, to) : core.run(op, page)); lookAt = undefined;
}
function rearranged(now: Page[]) {
  if (!open) return;
  const { page } = open, id = strip.id(page), leaf = strip.element(page), top = leaf?.getBoundingClientRect().top ?? 0; document.body.append(stage); strip.set(now); pages.set(now);
  const next = lookAt ?? strip.indexOf(id); open.page = Math.max(0, Math.min(now.length - 1, next < 0 ? page : next)); if (open.zoom === undefined) strip.setZoom(zoom());
  mount(); if (lookAt === undefined && next >= 0) scroll.scrollTop += leaf!.getBoundingClientRect().top - top; else go(open.page);
  strip.refresh(); controls();
}

const zoom = () => open?.zoom ?? fitted();
const fitted = () => strip.count ? Math.max(.1, Math.min(2.5, (scroll.clientWidth - 24) / strip.widest())) : 1;
const placeAt = (x: number, y: number): Spot => { const box = stage.getBoundingClientRect(); return { x: (x - box.x) / zoom(), y: (y - box.y) / zoom() }; };
/** Makes a page the one that tools work on, without moving anything. */
function activate(page: number) {
  if (!open || (page === open.page && stage.parentElement === strip.element(page))) return;
  if (page !== open.page) { void settle(); void choose(undefined); open.page = page; }
  mount(); controls();
}
function mount() { const leaf = strip.element(open!.page); if (leaf && stage.parentElement !== leaf) leaf.append(stage); fitAbove(); }
/** Puts what lies above the page to its present size. */
function fitAbove() {
  const size = open && strip.size(open.page);
  if (!size) return;
  if (gesture) { afterGesture ??= () => fitAbove(); return; }
  const now = zoom(); ink.setPage({ index: open!.page, ...size, userUnit: 1, strokes: [] }, [now, 0, 0, now, 0, 0], size.width * now, size.height * now, devicePixelRatio || 1);
  typing.setZoom(now); guide.show(); if (curve.active) curve.draw(); if (chosen) frame.show(chosen.area, now, chosen.onlyInk, chosen.onlyInk);
}
/** Remembers what is at a place of the window. The function it returns scrolls that to another place. */
function hold(x: number, y: number): ((x: number, y: number) => void) | undefined {
  const leaf = strip.element(strip.at(x, y) ?? strip.nearest(y) ?? open?.page ?? -1);
  if (!leaf) return undefined;
  const before = leaf.getBoundingClientRect(), across = (x - before.x) / before.width, down = (y - before.y) / before.height;
  return (x, y) => { const box = leaf.getBoundingClientRect(); scroll.scrollLeft += box.x + across * box.width - x; scroll.scrollTop += box.y + down * box.height - y; };
}
let soon: ReturnType<typeof setTimeout> | undefined;
/** Shows the pages larger or smaller at once, blurred until they are drawn again. The place at `x`, `y` stays there. */
function zoomTo(next: number, x: number, y: number, held = hold(x, y)) {
  if (!open || !held) return;
  open.zoom = next = Math.max(.1, Math.min(8, next)); strip.setZoom(next); fitAbove(); held(x, y); part('zoom').textContent = `${Math.round(next * 100)}%`;
}
/** Redraws once the zoom has come to rest. */
function sharpen(wait = 0) { clearTimeout(soon); soon = setTimeout(() => { strip.refresh(); if (chosen) void choose(chosen); }, wait); }
function zoomBy(factor: number) { if (!open || gesture) return; const { x, y, width, height } = scroll.getBoundingClientRect(); zoomTo(zoom() * factor, x + width / 2, y + height / 2); sharpen(); }
function fit() { if (!open) return; const view = scroll.getBoundingClientRect(), held = hold(view.x + view.width / 2, view.y + 12); open.zoom = undefined; strip.setZoom(zoom()); fitAbove(); held?.(view.x + view.width / 2, view.y + 12); sharpen(); controls(); }
function go(page: number) {
  if (gesture) { afterGesture = () => go(page); return; }
  const leaf = strip.element(page);
  if (!open || !leaf) { controls(); return; }
  activate(page); ink.stopGlide(); scroll.scrollTop += leaf.getBoundingClientRect().top - scroll.getBoundingClientRect().top - 12; jumped = scroll.scrollTop; strip.refresh(); controls();
}
/** Uses the page in the middle of the view. */
function follow() {
  if (!open || gesture || pinching || frame.dragging || (jumped !== undefined && Math.abs(scroll.scrollTop - jumped) < 2)) return;
  jumped = undefined; const view = scroll.getBoundingClientRect(), page = strip.nearest(view.y + view.height / 2);
  if (page === undefined || page === open.page || typing.active || curve.active) return;
  // A selection stays while some of its page can be seen.
  if (chosen) { const { top, bottom } = stage.getBoundingClientRect(); if (bottom > view.top && top < view.bottom) return; }
  activate(page);
}
scroll.addEventListener('scroll', follow);
scroll.addEventListener('pointerdown', () => ink.stopGlide(), { capture: true });
scroll.addEventListener('pointerdown', event => {
  const target = event.target as HTMLElement, leaf = target.closest<HTMLElement>('.leaf'), view = scroll.getBoundingClientRect();
  // Beside the pages a pen or mouse means the nearest one: a loop around things at the edge often begins there.
  const beside = !leaf && event.pointerType !== 'touch' && !target.closest('button') && event.clientX < view.x + scroll.clientWidth && event.clientY < view.y + scroll.clientHeight, page = leaf ? Number(leaf.dataset.key) : beside ? strip.nearest(event.clientY) : undefined;
  if (!open || page === undefined || (leaf && page === open.page) || gesture || frame.dragging) return;
  event.stopPropagation(); event.preventDefault();
  // A finger that only scrolls leaves everything as it is; a tap is noticed when it ends.
  if (event.pointerType !== 'touch' || (choices.finger && tool !== 'hand')) activate(page);
  live.dispatchEvent(new PointerEvent('pointerdown', event));
}, { capture: true });
scroll.addEventListener('wheel', event => {
  if (gesture) event.preventDefault();
  else if (event.ctrlKey || event.metaKey) { event.preventDefault(); zoomTo(zoom() * Math.exp(-Math.max(-60, Math.min(60, event.deltaY)) / 120), event.clientX, event.clientY); sharpen(120); }
}, { passive: false });
// Safari zooms the whole page with gestures of its own
for (const type of ['gesturestart', 'gesturechange']) document.addEventListener(type, event => event.preventDefault());

// Fingers on a setsquare or compass move that and nothing else
scroll.addEventListener('pointerdown', event => { if (event.pointerType === 'touch' && guide.finger(event)) { event.stopImmediatePropagation(); event.preventDefault(); } }, { capture: true });
window.addEventListener('pointermove', event => guide.fingerMoved(event), { capture: true });
for (const type of ['pointerup', 'pointercancel'] as const) window.addEventListener(type, event => guide.fingerLifted(event), { capture: true });
/** Two fingers move and zoom the pages, whatever the tool. What one of them began before does not count. While a pen writes, touches are the hand that holds it. */
{
  const fingers = new Map<number, Spot>(); let pen: number | undefined, pinch: { size: number; zoom: number; held: ReturnType<typeof hold>; zooming: boolean } | undefined, over = false;
  const middle = () => { const [a, b] = [...fingers.values()] as [Spot, Spot]; return { x: (a.x + b.x) / 2, y: (a.y + b.y) / 2, size: Math.max(20, Math.hypot(a.x - b.x, a.y - b.y)) }; };
  scroll.addEventListener('pointerdown', event => {
    if (event.pointerType === 'pen') { pen = event.pointerId; fingers.clear(); if (pinch) { pinch = undefined; pinching = false; ink.setPaused(false); sharpen(); } return; }
    if (event.pointerType !== 'touch') return;
    if (pen !== undefined) { event.stopPropagation(); event.preventDefault(); return; }
    // The first finger may have been lifted where nobody noticed.
    if (event.isPrimary) { fingers.clear(); pinch = undefined; over = false; pinching = false; ink.setPaused(false); }
    if (over || fingers.size === 2) { event.stopPropagation(); event.preventDefault(); return; }
    fingers.set(event.pointerId, { x: event.clientX, y: event.clientY });
    if (fingers.size < 2 || !open) return;
    event.stopPropagation(); event.preventDefault(); ink.cancel(); frame.cancel(); clearTimeout(soon);
    const { x, y, size } = middle(); pinch = { size, zoom: zoom(), held: hold(x, y), zooming: false }; over = true; pinching = true; ink.setPaused(true);
  }, { capture: true });
  window.addEventListener('pointermove', event => {
    if (!fingers.has(event.pointerId)) return;
    fingers.set(event.pointerId, { x: event.clientX, y: event.clientY });
    if (!pinch || !open) return;
    const { x, y, size } = middle(), ratio = size / pinch.size;
    // Fingers that only scroll never keep quite the same distance.
    if (!pinch.zooming && Math.abs(Math.log(ratio)) > .08) { pinch.zooming = true; pinch.size *= ratio > 1 ? 1.083 : 1 / 1.083; }
    if (pinch.zooming) zoomTo(pinch.zoom * size / pinch.size, x, y, pinch.held); else pinch.held?.(x, y);
  }, { capture: true });
  for (const type of ['pointerup', 'pointercancel'] as const) window.addEventListener(type, event => {
    if (event.pointerId === pen) pen = undefined;
    if (!fingers.delete(event.pointerId)) return;
    if (pinch) { pinch = undefined; pinching = false; ink.setPaused(false); sharpen(); follow(); }
    if (!fingers.size) over = false;
  }, { capture: true });
}
{ let width = 0; new ResizeObserver(() => { const now = scroll.clientWidth; if (now === width) return; width = now; if (open && open.zoom === undefined) fit(); else strip.refresh(); }).observe(scroll); }

// Files

const bytesOf = async (file: File) => ({ name: file.name, bytes: await file.arrayBuffer() });
const isNote = (name: string) => /\.xo(pp|j)$/i.test(name), isPdf = (name: string) => /\.pdf$/i.test(name);
async function openFiles(files: File[]) {
  const main = files.find(({ name }) => isNote(name)) ?? files.find(({ name }) => isPdf(name));
  if (!main) { say(files.length ? 'Choose a .xopp file or a PDF.' : ''); return; }
  if (!await leave()) return;
  await load(crypto.randomUUID(), main.name, await Promise.all(files.map(bytesOf)), main.name, false);
}
async function resume(id: string) {
  if (!await leave()) return;
  const kept = await loadDraft(id).catch((error: unknown) => { say(text(error)); return undefined; });
  if (!kept) { await refreshDrafts(); return; }
  await load(id, kept.draft.name, [{ name: 'note.xopp', bytes: kept.draft.note }, ...kept.files], 'note.xopp', true);
}
async function load(id: string, name: string, files: { name: string; bytes: ArrayBuffer }[], main: string, resumed: boolean) {
  say(); document.body.dataset.view = 'loading'; part('loading-name').textContent = name;
  const opened = await ask(async core => { await core.ready; return core.run('open', files, main); });
  if (!opened) { document.body.dataset.view = 'start'; return; }
  open = { id, name, page: 0, zoom: undefined, uncopied: resumed }; chosen = undefined; frame.hide();
  document.body.dataset.view = 'note'; document.title = name; part('name').textContent = name; part('missing').hidden = !opened.missing; part('missing-name').textContent = opened.missing;
  strip.setZoom(1); strip.set(opened.pages); pages.set(opened.pages); strip.setZoom(zoom()); scroll.scrollTop = 0; mount(); setTool(tool === 'hand' ? 'pen' : tool); history(id);
}
/** Which note this window shows again after a reload */
function history(id: string | undefined) { try { if (id) sessionStorage.setItem('xournalpp:open', id); else sessionStorage.removeItem('xournalpp:open'); } catch { /* The list of notes still has it. */ } }
/** Stores changes and closes. Asks if they would be lost. */
async function leave(): Promise<boolean> {
  if (!open) return true;
  ink.cancel(); frame.cancel(); await settle(); await store();
  if (status.changed && !window.confirm(`Your latest changes could not be kept on this device. ${storeProblem} Close and lose them?`)) return false;
  history(undefined); document.body.append(stage); guide.set(undefined, { x: 0, y: 0 }); strip.clear(); pages.set([]); open = undefined; chosen = undefined; status = { undo: false, redo: false, changed: false }; document.title = 'Xournal++'; document.body.dataset.view = 'start'; say(); await refreshDrafts(); return true;
}
function storeSoon() { clearTimeout(storeTimer); storeTimer = setTimeout(() => void store(), 1200); }
/** Keeps the note on this device. Saving takes the core a moment, so not in the middle of a stroke. */
async function store(): Promise<void> {
  clearTimeout(storeTimer);
  if (storing) await storing;
  if (!open || !status.changed) return;
  if (gesture) { storeSoon(); return; }
  const { id, name } = open, pages = strip.count;
  storing = (async () => {
    try { const { note, beside } = await core().run('draft', !!storeProblem); await storeDraft({ id, name, at: Date.now(), pages, note }, beside); storeProblem = ''; }
    catch (error) { storeProblem = text(error); status.changed = true; }
  })();
  await storing; storing = undefined; controls();
}
const copyName = (name: string) => { const [, base, count] = /^(.*?)(?:-copy(?:-(\d+))?)?$/.exec(name.replace(/\.(xopp|xoj|pdf)$/i, ''))!; return `${base}-copy${/-copy/.test(name) ? `-${Number(count ?? 1) + 1}` : ''}.xopp`; };
function download(bytes: ArrayBuffer, name: string, type: string) {
  const link = document.createElement('a'), url = URL.createObjectURL(new Blob([bytes], { type })); link.href = url; link.download = name; link.click(); setTimeout(() => URL.revokeObjectURL(url), 60_000);
}
async function saveCopy() {
  if (!open || busy > 3) return;
  await settle(); const target = open, bytes = await ask(core => core.run('copy'));
  if (!bytes || open !== target) return;
  const name = copyName(target.name); download(bytes, name, 'application/x-xopp'); target.name = name; target.uncopied = false; part('name').textContent = name; controls();
}
/** For others. The note itself stays as it is. */
async function savePdf() {
  if (!open || busy > 3) return;
  const button = part<HTMLButtonElement>('pdf-copy'), target = open; await settle(); button.disabled = true; button.textContent = 'Making…';
  const bytes = await ask(core => core.run('exportPdf')); button.disabled = false; button.textContent = 'PDF';
  if (bytes && open === target) download(bytes, `${target.name.replace(/\.(xopp|xoj|pdf)$/i, '')}-notes.pdf`, 'application/pdf');
}
async function refreshDrafts() {
  const drafts = await listDrafts().catch(() => []), list = part('drafts'); part('kept').hidden = !drafts.length;
  list.replaceChildren(...drafts.map(({ id, name, at, pages }) => {
    const item = document.createElement('li'), again = document.createElement('button'), remove = document.createElement('button'), when = document.createElement('small');
    again.textContent = name; when.textContent = `${new Date(at).toLocaleString([], { dateStyle: 'medium', timeStyle: 'short' })}, ${pages} ${pages === 1 ? 'page' : 'pages'}`; again.append(when); again.addEventListener('click', () => void resume(id));
    remove.textContent = 'Delete'; remove.setAttribute('aria-label', `Delete ${name}`); remove.addEventListener('click', () => { if (window.confirm(`Delete the changes to ${name} from this device? Files you saved stay.`)) void removeDraft(id).then(refreshDrafts, error => say(text(error))); });
    item.append(again, remove); return item;
  }));
}

// Buttons

function setTool(next: ToolName) {
  if (next !== tool) { void settle(); void choose(undefined); }
  tool = next; const drawing = next === 'pen' || next === 'shape' ? choices[next] : choices.highlighter;
  ink.setSettings({ tool: next === 'select' || next === 'text' || (next === 'shape' && choices.form.kind === 'curve') ? 'other' : next === 'shape' ? 'pen' : next, color: drawing.color, width: drawing.width, pressure: next === 'pen' }); ink.setFingerDraws(choices.finger); live.dataset.tool = next; controls();
}
let shownColours = '';
function controls() {
  const drawing = tool === 'highlighter' ? 'highlighter' : 'pen', text = typing.current, looks = text ? { ...text, color: `#${text.color.toString(16).padStart(6, '0')}` } : choices.text, style = tool === 'pen' || tool === 'shape' || tool === 'highlighter' ? choices[tool] : tool === 'text' ? { color: looks.color, width: undefined } : undefined;
  for (const button of document.querySelectorAll<HTMLElement>('[data-tool-button]')) button.setAttribute('aria-pressed', String(button.dataset.toolButton === tool));
  for (const element of document.querySelectorAll<HTMLElement>('[data-for]')) element.hidden = !element.dataset.for!.split(' ').some(name => name === tool || (name === 'selection' && !!chosen) || (name === 'style' && (!!style || !!chosen)) || (name === 'hint' && !!HINTS[tool] && !chosen && !text));
  part('hint').textContent = HINTS[tool] ?? '';
  const palette = COLOURS[drawing]; if (shownColours !== drawing) { shownColours = drawing; part('colours').replaceChildren(...Object.entries(palette).map(([name, value]) => { const button = document.createElement('button'); button.title = name; button.setAttribute('aria-label', name); button.dataset.colour = value; button.style.setProperty('--swatch', value); return button; })); const width = part<HTMLSelectElement>('width'); width.replaceChildren(...Object.entries(WIDTHS[drawing]).map(([value, name]) => new Option(name, value))); }
  if (style) { for (const button of part('colours').children) button.setAttribute('aria-pressed', String((button as HTMLElement).dataset.colour === style.color)); if (style.width) part<HTMLSelectElement>('width').value = String(style.width); part<HTMLInputElement>('colour').value = style.color; }
  else for (const button of part('colours').children) button.setAttribute('aria-pressed', 'false');
  part('width').parentElement!.hidden = !style?.width; part('guide').parentElement!.hidden = part('lines').parentElement!.hidden = tool !== 'pen' && tool !== 'highlighter'; part<HTMLSelectElement>('lines').value = choices.lines; part<HTMLSelectElement>('guide').value = guide.kind ?? '';
  const { kind, equal, centered } = choices.form, wide = !['free', 'line', 'arrow', 'arrows', 'curve'].includes(kind); part<HTMLSelectElement>('form').value = kind; part<HTMLInputElement>('equal').checked = equal; part<HTMLInputElement>('centered').checked = centered; part('equal').parentElement!.hidden = part('centered').parentElement!.hidden = !wide;
  if (tool === 'shape' && kind !== 'free') part('hint').textContent = kind === 'curve' ? 'Tap places, drag to bend.' : wide && centered ? 'Drag outwards from the middle.' : 'Drag from one end to the other.';
  const sizes = part<HTMLSelectElement>('size'), size = String(Math.round(looks.size * 10) / 10); if (![...sizes.options].some(({ value }) => value === size)) sizes.add(new Option(size)); sizes.value = size; part<HTMLInputElement>('follow').checked = looks.follow; part<HTMLInputElement>('around').checked = looks.around;
  part<HTMLSelectElement>('rubber').value = String(choices.eraser.size); part<HTMLSelectElement>('erasing').value = choices.eraser.whole ? 'whole' : 'part'; part<HTMLSelectElement>('way').value = choices.select.box ? 'box' : 'lasso'; part<HTMLInputElement>('finger').checked = choices.finger;
  part('chosen').textContent = chosen ? `${chosen.count} ${chosen.count === 1 ? 'thing' : 'things'}` : '';
  part<HTMLButtonElement>('undo').disabled = !status.undo && !text && !curve.active; part('curve-end').hidden = !curve.active; part<HTMLButtonElement>('redo').disabled = !status.redo || curve.active;
  if (!open) return;
  pages.show(open.page); part<HTMLButtonElement>('page-delete').disabled = strip.count < 2;
  part<HTMLInputElement>('page').value = String(open.page + 1); part('count').textContent = `of ${strip.count}`; part('zoom').textContent = `${Math.round(zoom() * 100)}%`;
  part('state').textContent = storeProblem ? `Not kept on this device: ${storeProblem}` : !open.uncopied ? 'The opened file is never changed' : status.changed || storing ? 'Keeping your changes…' : 'Kept on this device. Save a copy to use it elsewhere';
  part('state').classList.toggle('failed', !!storeProblem);
}
/** The text that is being typed, and those after it, look like this. */
function restyleText(looks: Partial<typeof choices.text>) { Object.assign(choices.text, looks); remember(); const { color, ...rest } = looks; void typing.restyle(color === undefined ? rest : { ...rest, color: number(color) }); }
function restyle(color: string) {
  if (tool === 'text') { restyleText({ color }); return; }
  if (chosen) { void ask(core => core.run('recolor', number(color))).then(now => choose(now)); return; }
  if (tool === 'pen' || tool === 'shape' || tool === 'highlighter') { choices[tool].color = color; remember(); setTool(tool); }
}
async function step(op: 'undo' | 'redo') { if (gesture) return; if (curve.active) { if (op === 'undo') curve.back(); return; } await settle(); if (!status[op]) return; frame.cancel(); chosen = undefined; frame.hide(); await ask(core => core.run(op)); }
const removeChosen = () => { if (!chosen) return; chosen = undefined; frame.hide(); void ask(core => core.run('remove')); };
const on = (name: string, action: () => void) => part(name).addEventListener('click', action);
for (const button of document.querySelectorAll<HTMLElement>('[data-tool-button]')) button.addEventListener('click', () => setTool(button.dataset.toolButton as ToolName));
on('undo', () => void step('undo')); on('redo', () => void step('redo')); on('save', () => void saveCopy()); on('pdf-copy', () => void savePdf()); on('close', () => void leave());
on('remove', removeChosen); on('duplicate', () => void ask(core => core.run('duplicate', 12)).then(now => choose(now)));
on('page-add', () => void changePages('pageAdd', (open?.page ?? 0) + 1)); on('page-duplicate', () => void changePages('pageDuplicate', open?.page ?? 0)); on('page-delete', () => void changePages('pageDelete', open?.page ?? 0));
on('pages-button', () => { const hidden = !part('side').hidden; part('side').hidden = hidden; part('pages-button').setAttribute('aria-pressed', String(!hidden)); pages.show(-1); if (open) pages.show(open.page); pages.refresh(); });
on('previous', () => go((open?.page ?? 0) - 1)); on('next', () => go((open?.page ?? 0) + 1)); on('smaller', () => zoomBy(1 / 1.25)); on('larger', () => zoomBy(1.25)); on('fit', fit);
on('open', () => part<HTMLInputElement>('files').click()); on('restart', () => location.reload());
for (const button of document.querySelectorAll<HTMLButtonElement>('[data-sample]')) button.addEventListener('click', async () => {
  const name = button.dataset.sample!;
  try { const answer = await fetch(`samples/${encodeURIComponent(name)}`); if (!answer.ok) throw new Error('This sample is not there.'); await openFiles([new File([await answer.blob()], name)]); } catch (error) { say(text(error)); }
});
part('colours').addEventListener('click', event => { const { colour } = (event.target as HTMLElement).dataset; if (colour) restyle(colour); });
part('colour').addEventListener('change', event => restyle((event.currentTarget as HTMLInputElement).value));
part('width').addEventListener('change', event => { if (tool === 'pen' || tool === 'shape' || tool === 'highlighter') { choices[tool].width = Number((event.currentTarget as HTMLSelectElement).value); remember(); setTool(tool); } });
part('size').addEventListener('change', event => restyleText({ size: Number((event.currentTarget as HTMLSelectElement).value) }));
for (const name of ['follow', 'around'] as const) part(name).addEventListener('change', event => restyleText({ [name]: (event.currentTarget as HTMLInputElement).checked }));
function lines(kind: Lines) {
  choices.lines = kind; remember();
  if (kind !== 'drawn') loadTools().catch(error => say(`Lines cannot be smoothed now: ${text(error)}`));
}
function form(looks: Partial<Shape>) {
  curve.end(); Object.assign(choices.form, looks); remember(); if (tool === 'shape') setTool('shape');
  if (choices.form.kind !== 'free') loadTools().catch(error => say(`Shapes cannot be drawn now: ${text(error)}`));
}
part('form').append(...Object.entries(SHAPES).map(([value, name]) => new Option(name, value)));
part('lines').append(...Object.entries(LINES).map(([value, [name]]) => new Option(name, value)));
lines(choices.lines in LINES ? choices.lines : 'drawn'); form({});
part('form').addEventListener('change', event => form({ kind: (event.currentTarget as HTMLSelectElement).value as Shape['kind'] }));
part('equal').addEventListener('change', event => form({ equal: (event.currentTarget as HTMLInputElement).checked }));
part('centered').addEventListener('change', event => form({ centered: (event.currentTarget as HTMLInputElement).checked }));
part('lines').addEventListener('change', event => lines((event.currentTarget as HTMLSelectElement).value as Lines));
part('guide').addEventListener('change', event => {
  const kind = (event.currentTarget as HTMLSelectElement).value as Kind | '', view = scroll.getBoundingClientRect(), size = open && strip.size(open.page); if (!size) return;
  loadTools().catch(error => say(`Nothing can be drawn along it now: ${text(error)}`));
  const middle = placeAt(view.x + view.width / 2, view.y + view.height / 3); guide.set(kind || undefined, { x: Math.max(60, Math.min(size.width - 60, middle.x)), y: Math.max(60, Math.min(size.height - 60, middle.y)) }); controls();
});
part('curve-end').addEventListener('click', () => curve.end());
part('rubber').addEventListener('change', event => { choices.eraser.size = Number((event.currentTarget as HTMLSelectElement).value); remember(); });
part('erasing').addEventListener('change', event => { choices.eraser.whole = (event.currentTarget as HTMLSelectElement).value === 'whole'; remember(); });
part('way').addEventListener('change', event => { choices.select.box = (event.currentTarget as HTMLSelectElement).value === 'box'; remember(); });
part('finger').addEventListener('change', event => { choices.finger = (event.currentTarget as HTMLInputElement).checked; remember(); ink.setFingerDraws(choices.finger); });
part('page').addEventListener('change', event => go(Number((event.currentTarget as HTMLInputElement).value) - 1));
part('files').addEventListener('change', event => { const input = event.currentTarget as HTMLInputElement, files = [...input.files ?? []]; input.value = ''; void openFiles(files); });
on('choose-pdf', () => part<HTMLInputElement>('pdf').click());
part('pdf').addEventListener('change', async event => { const input = event.currentTarget as HTMLInputElement, file = input.files?.[0]; input.value = ''; if (!file) return; const { name, bytes } = await bytesOf(file); if (await ask(async core => { await core.run('pdf', name, bytes); return true; })) part('missing').hidden = true; });
document.addEventListener('dragover', event => event.preventDefault()); document.addEventListener('drop', event => { event.preventDefault(); void openFiles([...event.dataTransfer?.files ?? []]); });
window.addEventListener('blur', () => { ink.cancel(); frame.cancel(); });
document.addEventListener('visibilitychange', () => { if (document.visibilityState === 'hidden') { curve.end(); void store(); } });
window.addEventListener('beforeunload', event => { if (open && (status.changed || storing || curve.active)) { void store(); event.preventDefault(); } });
window.addEventListener('keydown', event => {
  if (!open || event.isComposing || event.target instanceof HTMLSelectElement || (event.target instanceof HTMLTextAreaElement && !((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 's')) || (event.target instanceof HTMLInputElement && event.target.type !== 'checkbox')) return;
  const key = event.key.toLowerCase(), handle = (action: () => void) => { event.preventDefault(); action(); };
  if ((key === 'escape' || key === 'enter') && curve.active && !gesture) handle(() => curve.end());
  else if (key === 'escape') handle(() => { if (gesture || frame.dragging) { ink.cancel(); frame.cancel(); } else void choose(undefined); });
  else if (gesture) event.preventDefault();
  else if (event.ctrlKey || event.metaKey) { if (key === 'z') handle(() => void step(event.shiftKey ? 'redo' : 'undo')); else if (key === 'y') handle(() => void step('redo')); else if (key === 's') handle(() => void saveCopy()); else if (key === 'd' && chosen) handle(() => part('duplicate').click()); else if (key === 'a') handle(() => { setTool('select'); void ask(core => core.run('selectAll', open!.page)).then(all => choose(all)); }); }
  else if (chosen && (key === 'delete' || key === 'backspace')) handle(removeChosen);
  else if (chosen && key.startsWith('arrow')) { const by = event.shiftKey ? 10 : 1, [dx, dy] = { arrowleft: [-by, 0], arrowright: [by, 0], arrowup: [0, -by], arrowdown: [0, by] }[key] ?? [0, 0]; handle(() => void transform(1, 1, dx!, dy!, 0)); }
  else if (key === 'pagedown') handle(() => { scroll.scrollTop += .85 * scroll.clientHeight; }); else if (key === 'pageup') handle(() => { scroll.scrollTop -= .85 * scroll.clientHeight; });
  else if (KEYS[key]) handle(() => setTool(KEYS[key]!));
});

const problem = obstacle();
if (problem) { document.body.dataset.view = 'start'; part('cannot').hidden = false; part('cannot-why').textContent = problem; part('engine').hidden = true; for (const button of document.querySelectorAll<HTMLButtonElement>('[data-part=open], [data-sample]')) button.disabled = true; void refreshDrafts(); }
else {
  controls(); document.body.dataset.view = 'start'; void refreshDrafts(); core().ready.then(() => { part('engine').hidden = true; }, () => {});
  let last: string | null = null; try { last = sessionStorage.getItem('xournalpp:open'); } catch { /* Then the list has it. */ }
  if (last) void resume(last);
}
