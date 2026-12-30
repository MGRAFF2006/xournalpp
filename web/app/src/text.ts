import type { Operations, TextState } from './protocol.ts';
import type { Spot } from './select.ts';

interface Host {
  run<K extends 'textBegin' | 'textSet' | 'textCursor' | 'textStyle' | 'textEnd' | 'textFind'>(op: K, ...args: Parameters<Operations[K]>): Promise<ReturnType<Operations[K]> | undefined>;
  /** Typing began, ended, or the text looks different. */
  changed(state: TextState | undefined): void;
}
/** What was typed before the core answered goes where the cursor is. */
function joined({ content, cursor }: TextState, typed: string) { return { content: content.slice(0, cursor) + typed + content.slice(cursor), at: cursor + typed.length }; }
export type Looks = Pick<TextState, 'color' | 'size' | 'follow' | 'around'>;

/**
 * Typing on a page. An invisible text field takes the input, so that on-screen keyboards, input methods, spelling and
 * the clipboard work as everywhere. The core draws the text and knows where each character is.
 */
export class Typing {
  private readonly stage: HTMLElement; private readonly host: Host;
  private readonly field = document.createElement('textarea'); private readonly frame = document.createElement('div'); private readonly caret = document.createElement('div');
  private state: TextState | undefined; private zoom = 1;
  /** Counts texts, so that late answers for an earlier one are ignored. */
  private round = 0; private sent = { content: '', cursor: 0, anchor: 0 }; private sending = false;
  private starting: Promise<TextState | undefined> | undefined; private ending = Promise.resolve();

  constructor(stage: HTMLElement, host: Host) {
    this.stage = stage; this.host = host; this.frame.className = 'text-frame'; this.caret.className = 'text-caret'; this.field.className = 'text-field'; this.field.wrap = 'off'; this.field.setAttribute('aria-label', 'Text on the page'); this.field.autocapitalize = 'sentences';
    this.field.addEventListener('input', () => void this.send()); document.addEventListener('selectionchange', () => { if (document.activeElement === this.field) void this.send(); });
    this.field.addEventListener('keydown', event => this.key(event));
    for (const type of ['focus', 'blur'] as const) this.field.addEventListener(type, () => this.caret.classList.toggle('resting', type === 'blur'));
    // The press of a mouse would take the focus away
    stage.addEventListener('mousedown', event => { if (this.state) event.preventDefault(); });
  }
  get active() { return !!this.state || !!this.starting; }
  get current(): TextState | undefined { return this.state; }
  has({ x, y }: Spot): boolean { if (!this.state) return false; const { frame } = this.state, room = 6 / this.zoom; return x >= frame.x - room && x <= frame.x + frame.width + room && y >= frame.y - room && y <= frame.y + frame.height + room; }

  /** Has to be called while a tap or click is handled: tablets show their keyboard only then. */
  begin(page: number, spot: Spot, looks: Looks): void {
    const before = this.end(), round = ++this.round;
    this.stage.append(this.frame, this.caret, this.field); this.field.value = ''; this.put(this.field, spot.x, spot.y); this.frame.hidden = this.caret.hidden = true; this.field.focus({ preventScroll: true });
    const starting = this.starting = before.then(() => this.host.run('textBegin', page, spot.x, spot.y, looks));
    void starting.then(state => {
      if (this.round !== round) return;
      this.starting = undefined;
      if (!state) { this.close(); return; }
      this.sent = { content: state.content, cursor: state.cursor, anchor: state.cursor };
      const { content, at } = joined(state, this.field.value); this.field.value = content; this.field.setSelectionRange(at, at); this.show(state); void this.send();
    });
  }
  /** The text becomes part of the page. */
  end(): Promise<void> {
    if (!this.starting && !this.state) return this.ending;
    const { starting, state } = this, content = this.field.value, changed = state && content !== this.sent.content; this.close();
    return this.ending = (async () => {
      const begun = await starting; let last = changed ? content : undefined;
      if (begun && content) last = joined(begun, content).content;
      if (last !== undefined) await this.host.run('textSet', last, last.length, last.length);
      await this.host.run('textEnd');
    })();
  }
  private close() { this.round++; this.state = undefined; this.starting = undefined; this.frame.remove(); this.caret.remove(); this.field.blur(); this.field.remove(); this.host.changed(undefined); }
  focus(): void { if (this.state) this.field.focus({ preventScroll: true }); }
  /** Puts the cursor to a place, or the end of the selection. */
  async point({ x, y }: Spot, extend: boolean): Promise<void> {
    const round = this.round, place = await this.host.run('textFind', x, y);
    if (place === undefined || this.round !== round || !this.state) return;
    this.select(extend ? this.anchor() : place, place); await this.send();
  }
  async restyle(looks: Partial<Looks>): Promise<void> { if (!this.state) return; const round = this.round, state = await this.host.run('textStyle', { ...this.state, ...looks }, this.cursor()); if (state && this.round === round) this.show(state); this.focus(); }
  setZoom(zoom: number): void { this.zoom = zoom; this.place(); }

  private anchor() { return this.field.selectionDirection === 'backward' ? this.field.selectionEnd : this.field.selectionStart; }
  private cursor() { return this.field.selectionDirection === 'backward' ? this.field.selectionStart : this.field.selectionEnd; }
  private select(anchor: number, cursor: number) { this.field.setSelectionRange(Math.min(anchor, cursor), Math.max(anchor, cursor), cursor < anchor ? 'backward' : 'forward'); }
  /** Passes on what the field contains. While the core is busy, only the newest state waits. */
  private async send(): Promise<void> {
    if (this.sending || !this.state) return;
    const { round } = this; this.sending = true;
    try {
      while (this.round === round) {
        const now = { content: this.field.value, cursor: this.cursor(), anchor: this.anchor() }, { sent } = this;
        if (now.content === sent.content && now.cursor === sent.cursor && now.anchor === sent.anchor) break;
        this.sent = now; const state = await (now.content === sent.content ? this.host.run('textCursor', now.cursor, now.anchor) : this.host.run('textSet', now.content, now.cursor, now.anchor));
        if (!state) break;
        if (this.round === round) this.show(state);
      }
    } finally { this.sending = false; }
  }
  private key(event: KeyboardEvent) {
    if (event.isComposing) return;
    if (event.key === 'Escape') { event.preventDefault(); event.stopPropagation(); void this.end(); return; }
    if ((event.key === 'ArrowUp' || event.key === 'ArrowDown') && !event.ctrlKey && !event.metaKey && !event.altKey) {
      event.preventDefault(); const extend = event.shiftKey, down = event.key === 'ArrowDown', { round } = this;
      const go = () => { if (!this.state) return; const to = (down ? this.state.below : this.state.above) ?? (down ? this.field.value.length : 0); this.select(extend ? this.anchor() : to, to); void this.send(); };
      // Usually the answer is here already, and the next key finds the cursor in its new line
      if (!this.sending) go(); else void (async () => { while (this.sending && this.round === round) await new Promise(done => setTimeout(done, 1)); if (this.round === round) go(); })();
    }
  }
  private show(state: TextState) { this.state = state; this.place(); this.host.changed(state); }
  private place() {
    if (!this.state) return;
    const { frame, caret } = this.state, { zoom } = this; this.frame.hidden = this.caret.hidden = false;
    this.put(this.frame, frame.x, frame.y); this.frame.style.width = `${frame.width * zoom}px`; this.frame.style.height = `${frame.height * zoom}px`;
    this.put(this.caret, caret.x, caret.y); this.caret.style.height = `${caret.height * zoom}px`; this.put(this.field, caret.x, caret.y); this.field.style.height = `${caret.height * zoom}px`;
    // Starts the blinking again, so that a moving cursor can always be seen
    for (const animation of this.caret.getAnimations?.() ?? []) animation.currentTime = 0;
  }
  private put(element: HTMLElement, x: number, y: number) { element.style.left = `${x * this.zoom}px`; element.style.top = `${y * this.zoom}px`; }
}
