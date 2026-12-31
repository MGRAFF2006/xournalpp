/// <reference lib="webworker" />
import type { Area, FromWorker, Operations, Page, Selection, Status, TextState, ToWorker, View } from './protocol.ts';

/** The C++ core, see wasm/core.h. */
interface Core {
  FS: { writeFile(path: string, data: Uint8Array): void; readFile(path: string): Uint8Array; readdir(path: string): string[]; mkdir(path: string): void; unlink(path: string): void };
  ccall(name: string, returns: string | null, types: string[], args: unknown[]): number;
  UTF8ToString(at: number): string;
  _malloc(size: number): number; _free(at: number): void;
  [name: `_core_${string}`]: (...args: number[]) => number;
}
declare const self: DedicatedWorkerGlobalScope;

const send = (message: FromWorker, transfer: Transferable[] = []) => self.postMessage(message, transfer);
/** Rows of a page that are drawn at once. What was written meanwhile comes in between. */
const ROWS = 640;
const HOME = '/note';

let core: Core, shared: WebAssembly.Memory;
/** The memory of the core. It may have grown since the last look, also by one of its threads. */
const bytes = () => new Uint8Array(shared.buffer), doubles = () => new Float64Array(shared.buffer);
let sizes: Page[] = [], version = 0;
let wanted: View['show'] = [];
/** Pages that are drawn, or on their way: rows still missing, by page. */
const drawn = new Map<number, { scale: number; missing: { from: number; to: number }[] }>();
let changed = false, running = false, failed = false;

const message = () => core.UTF8ToString(core._core_error!());
const pixels = (length: number) => Math.max(1, Math.round(length));
function memory<T>(bytes: number, use: (at: number) => T): T {
  const at = core._malloc(bytes);
  if (!at) throw new Error('There is not enough memory.');
  try { return use(at); } finally { core._free(at); }
}
const withNumbers = <T>(numbers: Float64Array, use: (at: number) => T) => memory(Math.max(8, numbers.length * 8), at => { doubles().set(numbers, at / 8); return use(at); });
/** The memory of the core is shared between threads, which browsers do not take for pictures, hence the copy. */
const copyOut = (at: number, length: number) => bytes().slice(at, at + length).buffer as ArrayBuffer;

function drawPart(page: number, scale: number, x: number, y: number, width: number, height: number, last: boolean) {
  const data = memory(width * height * 4, at => { if (core._core_render!(page, scale, x, y, width, height, at)) throw new Error(`Page ${page + 1} could not be drawn.`); return copyOut(at, width * height * 4); });
  send({ page, scale, x, y, width, height, pixels: data, last }, [data]);
}
/** Draws again what an operation changed, on every page that is shown. */
function sendChanges() {
  if (version !== core._core_pages_version!()) followPages();
  const touched = new Set<number>();
  memory(40, at => {
    while (core._core_take_change!(at, at + 8)) {
      const page = new Int32Array(shared.buffer, at, 1)[0]!, [x, y, w, h] = doubles().subarray(at / 8 + 1, at / 8 + 5) as unknown as [number, number, number, number], shown = drawn.get(page), size = sizes[page]; touched.add(page);
      if (!shown || !size) continue;
      const { scale } = shown, left = Math.max(0, Math.floor(x * scale) - 2), top = Math.max(0, Math.floor(y * scale) - 2);
      const right = Math.min(pixels(size.width * scale), Math.ceil((x + w) * scale) + 2), bottom = Math.min(pixels(size.height * scale), Math.ceil((y + h) * scale) + 2);
      if (right <= left || bottom <= top) continue;
      // Much of a page takes its time, so it is drawn like a page that comes into view
      if (bottom - top > ROWS) { shown.missing.push({ from: top, to: bottom }); void draw(); }
      else drawPart(page, scale, left, top, right - left, bottom - top, false);
    }
  });
  if (touched.size) send({ touched: [...touched] });
}

const readPages = () => { version = core._core_pages_version!(); return Array.from({ length: core._core_page_count!() }, (_, i): Page => ({ id: core._core_page_id!(i), width: core._core_page_width!(i), height: core._core_page_height!(i) })); };
/** Pages were added, removed or moved. What is drawn stays with its page. */
function followPages() {
  const before = new Map([...drawn].map(([page, shown]) => [sizes[page]!.id, shown])); sizes = readPages(); drawn.clear(); wanted = [];
  sizes.forEach(({ id }, page) => { const shown = before.get(id); if (shown) drawn.set(page, shown); });
  send({ pages: sizes });
}

/** Missing rows of one page: first what can be seen, then the rest. */
function nextPart(): { page: number; from: number; to: number } | undefined {
  for (const visible of [true, false]) for (const { page, top, bottom } of wanted) {
    const missing = drawn.get(page)?.missing;
    if (!missing?.length) continue;
    for (const [i, part] of missing.entries()) {
      const from = visible ? Math.max(part.from, top) : part.from, to = Math.min(part.to, from + ROWS, visible ? bottom : Infinity);
      if (to <= from) continue;
      missing.splice(i, 1, ...[{ from: part.from, to: from }, { from: to, to: part.to }].filter(({ from, to }) => to > from));
      return { page, from, to };
    }
  }
  return undefined;
}
const pause = new MessageChannel(); let resume = () => {}; pause.port1.onmessage = () => resume();
async function draw() {
  if (running) return;
  running = true;
  try {
    for (let part = nextPart(); part && !failed; part = nextPart()) {
      const { page, from, to } = part, { scale, missing } = drawn.get(page)!;
      drawPart(page, scale, 0, from, pixels(sizes[page]!.width * scale), to - from, !missing.length);
      // Lets writing and everything else come first
      await new Promise<void>(done => { resume = done; pause.port2.postMessage(0); });
    }
  } catch (error) { fail(error); } finally { running = false; }
}
function show(view: View) {
  wanted = view.show;
  const keep = new Set(wanted.map(({ page }) => page));
  for (const page of [...drawn.keys()]) if (!keep.has(page)) drawn.delete(page);
  for (const { page, scale } of wanted) if (drawn.get(page)?.scale !== scale && sizes[page]) drawn.set(page, { scale, missing: [{ from: 0, to: pixels(sizes[page].height * scale) }] });
  void draw();
}

function selection(): Selection | undefined {
  const count = core._core_selected!();
  if (!count) return undefined;
  return memory(32, at => { core._core_selection_area!(at); const [x, y, width, height] = doubles().subarray(at / 8, at / 8 + 4) as unknown as [number, number, number, number], area: Area = { x, y, width, height }; return { count, area, onlyInk: !!core._core_selection_only_ink!() }; });
}
/** The core counts bytes of UTF-8, a browser counts UTF-16. */
let typed = '';
const encoder = new TextEncoder(), decoder = new TextDecoder();
const byteAt = (place: number) => encoder.encode(typed.slice(0, place)).length, placeAt = (byte: number) => decoder.decode(encoder.encode(typed).subarray(0, byte)).length;
function textState(cursor: number): TextState | undefined {
  if (core._core_text_page!() < 0) return undefined;
  const flow = core._core_text_flow!();
  return memory(64, at => {
    core._core_text_areas!(at); const [x, y, width, height, cx, cy, cw, ch] = doubles().subarray(at / 8, at / 8 + 8) as unknown as [number, number, number, number, number, number, number, number];
    core._core_text_lines!(at); const [above, below] = [...new Int32Array(shared.buffer, at, 2)].map(place => place < 0 ? undefined : placeAt(place));
    return { content: typed, cursor, above, below, frame: { x, y, width, height }, caret: { x: cx, y: cy, width: cw, height: ch }, color: core._core_text_color!(), size: core._core_text_size!(), follow: !!(flow & 1), around: !!(flow & 2) };
  });
}
const safe = (name: string) => name.replace(/[/\\\0]/g, '_') || 'note.xopp';
const read = (path: string) => core.FS.readFile(path).slice().buffer as ArrayBuffer;
function clear(folder: string) { for (const name of core.FS.readdir(folder)) if (name !== '.' && name !== '..') core.FS.unlink(`${folder}/${name}`); }
let beside: string[] = [];

const operations: Operations = {
  open(files, main) {
    drawn.clear(); wanted = []; sizes = []; changed = false; beside = [];
    clear(HOME); for (const { name, bytes } of files) core.FS.writeFile(`${HOME}/${safe(name)}`, new Uint8Array(bytes));
    const pages = core.ccall('core_open', 'number', ['string'], [`${HOME}/${safe(main)}`]);
    if (pages < 1) throw new Error(message() || 'This file has no pages.');
    sizes = readPages();
    return { pages: sizes, missing: core.UTF8ToString(core._core_missing_pdf!()).split(/[/\\]/).at(-1)!, threads };
  },
  pdf(name, bytes) { const path = `${HOME}/${safe(name)}`; core.FS.writeFile(path, new Uint8Array(bytes)); if (core.ccall('core_set_pdf', 'number', ['string'], [path])) throw new Error(message()); changed = true; },
  stroke(page, points, color, width, highlighter, even) { withNumbers(points, at => core._core_add_stroke!(page, at, points.length / 3, color, width, highlighter ? 1 : 0, even ? 1 : 0)); changed = true; return !!core._core_recognized!(); },
  erase(page, spots, half, whole) { for (let i = 0; i < spots.length; i += 2) core._core_erase!(page, spots[i]!, spots[i + 1]!, half, whole ? 1 : 0); changed = true; },
  eraseEnd() { core._core_erase_end!(); },
  select(page, outline, box) { withNumbers(outline, at => core._core_select!(page, at, outline.length / 2, box ? 1 : 0)); return selection(); },
  selectAt(page, x, y, reach) { core._core_select_at!(page, x, y, reach); return selection(); },
  selectAll(page) { core._core_select_all!(page); return selection(); },
  selectNone() { core._core_select_none!(); },
  picture(scale) {
    const chosen = selection();
    if (!chosen) return undefined;
    const { area } = chosen, width = Math.ceil(area.width * scale), height = Math.ceil(area.height * scale);
    if (width < 1 || height < 1 || width * height > 12_000_000) return undefined;
    return memory(width * height * 4, at => core._core_render_selection!(scale, area.x * scale, area.y * scale, width, height, at) ? undefined : { width, height, pixels: copyOut(at, width * height * 4) });
  },
  guide(compass, size, scale, area) {
    const width = Math.ceil(area.width * scale), height = Math.ceil(area.height * scale);
    if (width < 1 || height < 1 || width * height > 12_000_000) return undefined;
    return memory(width * height * 4, at => core._core_render_guide!(compass ? 1 : 0, size, scale, area.x * scale, area.y * scale, width, height, at) ? undefined : { width, height, pixels: copyOut(at, width * height * 4) });
  },
  lift() { core._core_selection_lift!(); },
  drop(fx, fy, dx, dy, angle) { core._core_selection_drop!(fx, fy, dx, dy, angle); changed = true; return selection(); },
  remove() { core._core_selection_delete!(); changed = true; },
  duplicate(by) { core._core_selection_duplicate!(by, by); changed = true; return selection(); },
  recolor(color) { core._core_selection_color!(color); changed = true; return selection(); },
  textBegin(page, x, y, { color, size, follow, around }) {
    const begun = core.ccall('core_text_begin', 'number', ['number', 'number', 'number', 'number', 'string', 'number'], [page, x, y, color, 'Sans', size]);
    if (!begun) return undefined;
    typed = core.UTF8ToString(core._core_text_content!()); if (begun === 2) core._core_text_style!(color, size, (follow ? 1 : 0) | (around ? 2 : 0));
    const at = core._core_text_find!(x, y); core._core_text_cursor!(at, at); return textState(placeAt(at));
  },
  textSet(content, cursor, anchor) { typed = content; core.ccall('core_text_set', null, ['string', 'number', 'number'], [content, byteAt(cursor), byteAt(anchor)]); changed = true; return textState(cursor); },
  textCursor(cursor, anchor) { core._core_text_cursor!(byteAt(cursor), byteAt(anchor)); return textState(cursor); },
  textStyle({ color, size, follow, around }, cursor) { core._core_text_style!(color, size, (follow ? 1 : 0) | (around ? 2 : 0)); changed = true; return textState(cursor); },
  textFind(x, y) { return placeAt(core._core_text_find!(x, y)); },
  textEnd() { core._core_text_end!(); },
  pageAdd(at) { core._core_page_add!(at); changed = true; },
  pageDuplicate(page) { core._core_page_duplicate!(page); changed = true; },
  pageDelete(page) { if (core._core_page_delete!(page)) throw new Error('A note needs at least one page.'); changed = true; },
  pageMove(page, to) { core._core_page_move!(page, to); changed = true; },
  thumbnail(page, scale) {
    const size = sizes[page]; if (!size) return undefined;
    const width = pixels(size.width * scale), height = pixels(size.height * scale);
    return memory(width * height * 4, at => core._core_render!(page, scale, 0, 0, width, height, at) ? undefined : { width, height, pixels: copyOut(at, width * height * 4) });
  },
  undo() { core._core_undo!(); changed = true; },
  redo() { core._core_redo!(); changed = true; },
  draft(all) {
    if (core.ccall('core_save', 'number', ['string'], ['/draft/note.xopp'])) throw new Error(message());
    // The PDF is written the first time only, and pictures behind pages do not change either
    const names = core.FS.readdir('/draft').filter(name => name.startsWith('note.xopp.')), fresh = names.filter(name => all || !beside.includes(name)); beside = names; changed = false;
    return { note: read('/draft/note.xopp'), beside: fresh.map(name => ({ name, bytes: read(`/draft/${name}`) })) };
  },
  exportPdf() { clear('/copy'); if (core.ccall('core_export_pdf', 'number', ['string'], ['/copy/note.pdf'])) throw new Error(message() || 'The PDF could not be made.'); const bytes = read('/copy/note.pdf'); clear('/copy'); return bytes; },
  copy() { clear('/copy'); if (core.ccall('core_save_copy', 'number', ['string'], ['/copy/note.xopp'])) throw new Error(message()); const bytes = read('/copy/note.xopp'); clear('/copy'); return bytes; },
};
const transfers = (value: unknown): Transferable[] => value instanceof ArrayBuffer ? [value] : value && typeof value === 'object' ? 'pixels' in value ? [value.pixels as ArrayBuffer] : 'note' in value ? [value.note as ArrayBuffer, ...(value as unknown as ReturnType<Operations['draft']>).beside.map(({ bytes }) => bytes)] : [] : [];

function fail(error: unknown) {
  if (failed) return;
  failed = true; const text = error instanceof Error ? error.message : String(error);
  send({ fatal: /memory|allocat/i.test(text) ? 'The browser ran out of memory.' : text || 'The document engine stopped.' });
}
let threads = 1;
const early: ToWorker[] = []; let ready = false;
function handle(data: ToWorker) {
  if (failed) return;
  if ('show' in data) { show(data); return; }
  const { id, op, args } = data;
  try {
    if (op === 'open') clear('/draft');
    const value = (operations[op] as (...args: unknown[]) => unknown)(...args); sendChanges();
    const status: Status = { undo: !!core._core_can_undo!(), redo: !!core._core_can_redo!(), changed };
    send({ id, value, status }, transfers(value));
  } catch (error) {
    // An error of the core itself leaves it in an unknown state. Our own are only answers.
    if (error instanceof WebAssembly.RuntimeError || error instanceof RangeError) fail(error);
    send({ id, error: error instanceof Error ? error.message : String(error) });
  }
}
self.onmessage = ({ data }: MessageEvent<ToWorker>) => { if (ready) handle(data); else early.push(data); };
self.addEventListener('unhandledrejection', event => fail(event.reason));

async function start() {
  // The page passes the address of the core as the name of this worker
  const base = self.name;
  const { default: load } = await import(/* @vite-ignore */ new URL('xournalpp-core.js', base).href) as { default: (options: object) => Promise<Core> };
  threads = Math.max(1, Math.min(6, (navigator.hardwareConcurrency || 2) - 1));
  // Tablets often refuse to reserve much at once, so ask for less until it fits
  for (const megabytes of [2048, 1024, 512]) { try { shared = new WebAssembly.Memory({ initial: 1024, maximum: megabytes * 16, shared: true }); break; } catch { /* The next one is smaller. */ } }
  if (!shared) throw new Error('The browser does not give enough memory.');
  core = await load({ wasmMemory: shared, locateFile: (name: string) => new URL(name, base).href, onAbort: (reason: unknown) => fail(new Error(`The document engine stopped. ${String(reason ?? '')}`)) });
  for (const folder of [HOME, '/draft', '/copy']) core.FS.mkdir(folder);
  core._core_set_threads!(threads); ready = true; send({ ready: true, threads });
  for (const data of early.splice(0)) handle(data);
}
start().catch(fail);
