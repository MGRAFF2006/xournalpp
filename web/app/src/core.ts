import type { FromWorker, Operations, Page, Request, Status, View } from './protocol.ts';

type Part = Extract<FromWorker, { pixels: ArrayBuffer }>;
interface Listeners { part(part: Part): void; pages(pages: Page[]): void; touched(pages: number[]): void; status(status: Status): void; fatal(message: string): void }

/** Why the core cannot run in this browser, or undefined if it should. */
export function obstacle(): string | undefined {
  if (typeof WebAssembly !== 'object' || typeof Worker !== 'function') return 'This browser is too old. Please update it.';
  if (!isSecureContext) return 'This page has to be opened with https://.';
  if (!crossOriginIsolated || typeof SharedArrayBuffer !== 'function') return 'This browser does not let the page use shared memory, which the note engine needs. A current version of Safari, Chrome or Firefox does, but not inside another app or in a private window of some browsers.';
  // Vector instructions and native exceptions, each as the smallest program that uses them
  const simd = [0, 97, 115, 109, 1, 0, 0, 0, 1, 5, 1, 96, 0, 1, 123, 3, 2, 1, 0, 10, 10, 1, 8, 0, 65, 0, 253, 15, 253, 98, 11], exceptions = [0, 97, 115, 109, 1, 0, 0, 0, 1, 4, 1, 96, 0, 0, 3, 2, 1, 0, 10, 8, 1, 6, 0, 6, 64, 25, 11, 11];
  if (![simd, exceptions].every(bytes => WebAssembly.validate(new Uint8Array(bytes)))) return 'This browser is too old for the note engine. On an iPad it needs iPadOS 16.4 or newer.';
  return undefined;
}

/** The C++ core in its worker. Operations run in the order they are asked for. */
export class CoreClient {
  private readonly worker: Worker; private readonly listeners: Listeners;
  private readonly open = new Map<number, { resolve(value: unknown): void; reject(error: Error): void }>(); private next = 1;
  readonly ready: Promise<number>; private stopped: string | undefined;

  constructor(listeners: Listeners) {
    this.listeners = listeners; let started: (threads: number) => void, refused: (error: Error) => void;
    this.ready = new Promise((resolve, reject) => { started = resolve; refused = reject; });
    this.worker = new Worker(new URL('./worker.ts', import.meta.url), { type: 'module', name: new URL('core/', document.baseURI).href });
    const stop = (message: string) => {
      if (this.stopped) return;
      this.stopped = message; this.worker.terminate(); const error = new Error(message); refused(error);
      for (const { reject } of this.open.values()) reject(error);
      this.open.clear(); listeners.fatal(message);
    };
    const patience = setTimeout(() => stop('The note engine did not start within a minute.'), 60_000);
    this.ready.then(() => clearTimeout(patience), () => clearTimeout(patience));
    this.worker.onerror = event => { event.preventDefault(); stop(event.message || 'The note engine could not be loaded.'); };
    this.worker.onmessage = ({ data }: MessageEvent<FromWorker>) => {
      if ('fatal' in data) stop(data.fatal);
      else if ('ready' in data) started(data.threads);
      else if ('pixels' in data) listeners.part(data);
      else if ('pages' in data) listeners.pages(data.pages);
      else if ('touched' in data) listeners.touched(data.touched);
      else {
        const waiting = this.open.get(data.id); this.open.delete(data.id);
        if (data.status) listeners.status(data.status);
        if (data.error === undefined) waiting?.resolve(data.value); else waiting?.reject(new Error(data.error));
      }
    };
  }
  run<K extends keyof Operations>(op: K, ...args: Parameters<Operations[K]>): Promise<ReturnType<Operations[K]>> {
    if (this.stopped) return Promise.reject(new Error(this.stopped));
    const id = this.next++, transfer = op === 'open' ? (args[0] as Parameters<Operations['open']>[0]).map(({ bytes }) => bytes) : op === 'pdf' ? [args[1] as ArrayBuffer] : [];
    return new Promise((resolve, reject) => { this.open.set(id, { resolve: resolve as (value: unknown) => void, reject }); this.worker.postMessage({ id, op, args } as Request, transfer); });
  }
  show(view: View): void { if (!this.stopped) this.worker.postMessage(view); }
}
