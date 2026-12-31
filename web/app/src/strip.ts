import type { FromWorker, Page, PageSize, View } from './protocol.ts';

type Part = Extract<FromWorker, { pixels: ArrayBuffer }>;
interface Leaf { id: number; page: number; element: HTMLElement; size: PageSize; near: boolean; canvas?: HTMLCanvasElement; /** Pixels per page unit of the canvas. */ scale: number }

/** Browsers on tablets refuse larger canvases. */
const MOST_PIXELS = 12_000_000;
export function pixelScale({ width, height }: PageSize, zoom: number): number { return Math.min(zoom * (devicePixelRatio || 1), Math.sqrt(MOST_PIXELS / width / height)); }

/** All pages below each other. The core draws those in or near view; the others are empty sheets of their size. */
export class PageStrip {
  private readonly scroll: HTMLElement; private readonly strip: HTMLElement; private readonly ask: (view: View) => void; private readonly watcher: IntersectionObserver;
  private leaves: Leaf[] = []; private zoom = 1; private asked = ''; private waiting: number | undefined;

  constructor(scroll: HTMLElement, strip: HTMLElement, ask: (view: View) => void) {
    this.scroll = scroll; this.strip = strip; this.ask = ask;
    this.watcher = new IntersectionObserver(changes => {
      for (const { target, isIntersecting } of changes) { const leaf = this.leaves[Number((target as HTMLElement).dataset.key)]; if (leaf?.element === target) { leaf.near = isIntersecting; if (!isIntersecting) this.drop(leaf); } }
      this.refresh();
    }, { root: scroll, rootMargin: '60% 0px' });
    // What can be seen is drawn before the rest, also in the middle of a page.
    scroll.addEventListener('scroll', () => { this.waiting ??= requestAnimationFrame(() => { this.waiting = undefined; this.refresh(); }); });
  }
  clear(): void { this.watcher.disconnect(); for (const leaf of this.leaves) leaf.element.remove(); this.leaves = []; this.asked = ''; }
  /** Shows these pages. Those that were there before stay as they are drawn, also in another order. */
  set(pages: readonly Page[]): void {
    const before = new Map(this.leaves.map(leaf => [leaf.id, leaf])); this.asked = '';
    this.leaves = pages.map((size, page) => {
      const old = before.get(size.id); if (old) { before.delete(size.id); old.page = page; old.element.dataset.key = String(page); old.canvas?.setAttribute('aria-label', `Page ${page + 1}`); return old; }
      const element = document.createElement('div'); element.className = 'leaf'; element.dataset.key = String(page); element.style.setProperty('--width', String(size.width)); element.style.setProperty('--height', String(size.height));
      this.watcher.observe(element); return { id: size.id, page, element, size, near: false, scale: 0 };
    });
    for (const { element } of before.values()) { this.watcher.unobserve(element); element.remove(); }
    // Moves only what is not in its place, as moving an element makes it blink
    this.leaves.forEach(({ element }, i) => { if (this.strip.children[i] !== element) this.strip.insertBefore(element, this.strip.children[i] ?? null); });
  }
  id(page: number): number | undefined { return this.leaves[page]?.id; }
  indexOf(id: number | undefined): number { return this.leaves.findIndex(leaf => leaf.id === id); }
  get count() { return this.leaves.length; }
  element(page: number): HTMLElement | undefined { return this.leaves[page]?.element; }
  size(page: number): PageSize | undefined { return this.leaves[page]?.size; }
  widest(): number { return Math.max(...this.leaves.map(({ size }) => size.width)); }
  /** The page at a place of the window. */
  at(x: number, y: number): number | undefined { for (const { page, element, near } of this.leaves) if (near) { const box = element.getBoundingClientRect(); if (x >= box.left && x <= box.right && y >= box.top && y <= box.bottom) return page; } return undefined; }
  /** The page nearest to a height of the window. */
  nearest(y: number): number | undefined {
    let best: number | undefined, least = Infinity;
    for (const { page, element, near } of this.leaves) if (near) { const box = element.getBoundingClientRect(), away = Math.max(box.top - y, y - box.bottom, 0); if (away < least) { least = away; best = page; } }
    return best;
  }
  /** Shows the pages at another size at once, blurred until `refresh`. */
  setZoom(zoom: number): void { this.zoom = zoom; this.strip.style.setProperty('--zoom', String(zoom)); }
  /** Asks for everything near that is not drawn for this zoom yet. */
  refresh(): void {
    const view = this.scroll.getBoundingClientRect(), near = this.leaves.filter(leaf => leaf.near).map(leaf => { const box = leaf.element.getBoundingClientRect(); return { leaf, top: Math.max(0, view.top - box.top), bottom: Math.min(box.height, view.bottom - box.top), away: Math.max(box.top - view.bottom, view.top - box.bottom, 0) }; }).sort((a, b) => a.away - b.away);
    const show = near.map(({ leaf, top, bottom }) => { const scale = pixelScale(leaf.size, this.zoom), ratio = scale / this.zoom; return { page: leaf.page, scale, top: Math.floor(top * ratio), bottom: Math.ceil(bottom * ratio) }; });
    for (const { leaf } of near) this.prepare(leaf, pixelScale(leaf.size, this.zoom));
    const asked = JSON.stringify(show); if (asked !== this.asked) { this.asked = asked; this.ask({ show }); }
  }
  /** A canvas for this scale, which holds the old picture until the new one is there. */
  private prepare(leaf: Leaf, scale: number) {
    if (leaf.canvas && leaf.scale === scale) return;
    const old = leaf.canvas, canvas = document.createElement('canvas'); canvas.width = Math.max(1, Math.round(leaf.size.width * scale)); canvas.height = Math.max(1, Math.round(leaf.size.height * scale));
    canvas.setAttribute('role', 'img'); canvas.setAttribute('aria-label', `Page ${leaf.page + 1}`);
    const context = canvas.getContext('2d')!; if (old) context.drawImage(old, 0, 0, canvas.width, canvas.height); else { context.fillStyle = '#fff'; context.fillRect(0, 0, canvas.width, canvas.height); }
    leaf.element.prepend(canvas); old?.remove(); if (old) old.width = old.height = 0; leaf.canvas = canvas; leaf.scale = scale; leaf.element.setAttribute('aria-busy', 'true');
  }
  private drop(leaf: Leaf) { leaf.canvas?.remove(); /* Safari frees the memory only then. */ if (leaf.canvas) leaf.canvas.width = leaf.canvas.height = 0; delete leaf.canvas; leaf.scale = 0; leaf.element.removeAttribute('aria-busy'); }
  /** Puts a drawn part in its place. */
  put({ page, scale, x, y, width, height, pixels, last }: Part): void {
    const leaf = this.leaves[page];
    if (!leaf?.canvas || leaf.scale !== scale) return;
    leaf.canvas.getContext('2d')!.putImageData(new ImageData(new Uint8ClampedArray(pixels), width, height), x, y);
    if (last) leaf.element.removeAttribute('aria-busy');
  }
  /** Draws onto a page what the core will draw in a moment, in page units, so that nothing disappears in between. */
  sketch(page: number, draw: (context: CanvasRenderingContext2D) => void): void {
    const leaf = this.leaves[page], context = leaf?.canvas?.getContext('2d');
    if (!leaf || !context) return;
    context.save(); context.scale(leaf.scale, leaf.scale); draw(context); context.restore();
  }
}
