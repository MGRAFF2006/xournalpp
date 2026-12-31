import type { Page, Picture } from './protocol.ts';

interface Host {
  /** A small picture of a page. */
  picture(page: number, scale: number): Promise<Picture | undefined>;
  go(page: number): void;
  move(page: number, to: number): void;
}
interface Entry { page: Page; element: HTMLElement; near: boolean; fresh: boolean }
const WIDTH = 108;

/** All pages small, below each other: to find one, and to put them into another order. */
export class PageList {
  private readonly list: HTMLElement; private readonly host: Host; private readonly watcher: IntersectionObserver; private readonly mark = document.createElement('div');
  private entries: Entry[] = []; private drawing = false; private current = 0;
  private drag: { id: number; from: number; to: number; x: number; y: number; moved: boolean; timer?: ReturnType<typeof setTimeout> } | undefined;

  constructor(list: HTMLElement, host: Host) {
    this.list = list; this.host = host; this.mark.className = 'page-mark';
    this.watcher = new IntersectionObserver(changes => { for (const { target, isIntersecting } of changes) { const entry = this.entries.find(({ element }) => element === target); if (entry) entry.near = isIntersecting; } void this.draw(); }, { root: list, rootMargin: '50% 0px' });
    list.addEventListener('pointerdown', event => this.down(event)); list.addEventListener('pointermove', event => this.move(event)); list.addEventListener('pointerup', event => this.up(event)); list.addEventListener('pointercancel', () => this.stop());
    // While a page is dragged, the list must not scroll with the finger
    list.addEventListener('touchmove', event => { if (this.drag?.moved) event.preventDefault(); }, { passive: false }); list.addEventListener('contextmenu', event => event.preventDefault());
    list.addEventListener('keydown', event => { const index = this.index(event.target); if (index === undefined) return; const by = event.key === 'ArrowUp' ? -1 : event.key === 'ArrowDown' ? 1 : 0; if (event.key === 'Enter' || event.key === ' ') { event.preventDefault(); this.host.go(index); } else if (by) { event.preventDefault(); event.stopPropagation(); const to = Math.max(0, Math.min(this.entries.length - 1, index + by)); if (event.altKey) this.host.move(index, to); else this.entries[to]!.element.focus(); } });
  }
  set(pages: readonly Page[]): void {
    this.stop(); const before = new Map(this.entries.map(entry => [entry.page.id, entry])); this.watcher.disconnect();
    this.entries = pages.map(page => before.get(page.id) ?? { page, element: this.make(page), near: false, fresh: false });
    this.list.replaceChildren(...this.entries.map(({ element }, i) => { element.querySelector('span')!.textContent = String(i + 1); element.setAttribute('aria-label', `Page ${i + 1}`); return element; }));
    for (const { element } of this.entries) this.watcher.observe(element);
    this.show(this.current);
  }
  /** The page that is worked on. */
  show(page: number): void {
    this.current = page; const now = this.entries[page]?.element; if (!now || now.getAttribute('aria-current') === 'page') return;
    this.list.querySelector('[aria-current]')?.removeAttribute('aria-current'); now.setAttribute('aria-current', 'page'); if (!this.drag) now.scrollIntoView({ block: 'nearest' });
  }
  /** These pages look different now. */
  touch(pages: readonly number[]): void { for (const page of pages) { const entry = this.entries[page]; if (entry) entry.fresh = false; } void this.draw(); }

  private make({ width, height }: Page) { const element = document.createElement('div'), canvas = document.createElement('canvas'); element.tabIndex = 0; element.setAttribute('role', 'button'); canvas.style.aspectRatio = `${width} / ${height}`; element.append(canvas, document.createElement('span')); return element; }
  private index(target: EventTarget | null) { const element = (target as HTMLElement).closest?.('[role=button]'), index = this.entries.findIndex(entry => entry.element === element); return index < 0 ? undefined : index; }
  /** One after the other, so that writing does not have to wait. Hidden lists are not drawn. */
  private async draw() {
    if (this.drawing) return;
    this.drawing = true;
    try {
      for (let entry; this.list.offsetParent && (entry = this.entries.find(({ near, fresh }) => near && !fresh));) {
        entry.fresh = true; const index = this.entries.indexOf(entry), picture = await this.host.picture(index, WIDTH * Math.min(2, devicePixelRatio || 1) / entry.page.width);
        if (!picture || !this.entries.includes(entry)) continue;
        const canvas = entry.element.querySelector('canvas')!; canvas.width = picture.width; canvas.height = picture.height; canvas.getContext('2d')!.putImageData(new ImageData(new Uint8ClampedArray(picture.pixels), picture.width, picture.height), 0, 0);
        await new Promise(done => setTimeout(done, 30));
      }
    } finally { this.drawing = false; }
  }
  refresh(): void { void this.draw(); }

  private down(event: PointerEvent) {
    const from = this.index(event.target); if (from === undefined || this.drag || (event.pointerType === 'mouse' && event.button !== 0)) return;
    this.drag = { id: event.pointerId, from, to: from, x: event.clientX, y: event.clientY, moved: false };
    // A finger scrolls the list, unless it rests first
    if (event.pointerType === 'touch') this.drag.timer = setTimeout(() => this.lift(), 350);
  }
  private lift() { if (!this.drag) return; this.drag.moved = true; this.entries[this.drag.from]!.element.classList.add('lifted'); try { this.list.setPointerCapture(this.drag.id); } catch { /* Lifted meanwhile. */ } }
  private move(event: PointerEvent) {
    const { drag } = this; if (drag?.id !== event.pointerId) return;
    if (!drag.moved) { if (Math.hypot(event.clientX - drag.x, event.clientY - drag.y) < 7) return; if (event.pointerType === 'touch') { this.stop(); return; } this.lift(); }
    event.preventDefault(); const view = this.list.getBoundingClientRect(); if (event.clientY < view.top + 40) this.list.scrollTop -= 12; else if (event.clientY > view.bottom - 40) this.list.scrollTop += 12;
    // In front of the first page whose middle is below the pointer
    let gap = this.entries.findIndex(({ element }) => { const box = element.getBoundingClientRect(); return event.clientY < box.top + box.height / 2; }); if (gap < 0) gap = this.entries.length;
    drag.to = gap > drag.from ? gap - 1 : gap; const before = this.entries[gap]?.element; if (before) before.before(this.mark); else this.list.append(this.mark); this.mark.hidden = drag.to === drag.from;
  }
  private up(event: PointerEvent) { const { drag } = this; if (drag?.id !== event.pointerId) return; this.stop(); if (!drag.moved) this.host.go(drag.from); else if (drag.to !== drag.from) this.host.move(drag.from, drag.to); }
  private stop() { if (!this.drag) return; clearTimeout(this.drag.timer); this.entries[this.drag.from]?.element.classList.remove('lifted'); this.mark.remove(); this.drag = undefined; }
}
