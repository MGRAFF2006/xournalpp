/** What the interface and the worker with the C++ core say to each other. Lengths are page units unless they say pixels. */
export interface Area { x: number; y: number; width: number; height: number }
export interface PageSize { width: number; height: number }
export interface Opened { pages: PageSize[]; /** Name of the PDF that has to be chosen. */ missing: string; threads: number }
export interface Selection { count: number; area: Area; onlyInk: boolean }
export interface Picture { width: number; height: number; pixels: ArrayBuffer }
/** What the steps back and forward are, and whether something changed since the last `save`. */
export interface Status { undo: boolean; redo: boolean; changed: boolean }

export interface Operations {
  open(files: { name: string; bytes: ArrayBuffer }[], main: string): Opened;
  /** Adds the PDF that was missing. */
  pdf(name: string, bytes: ArrayBuffer): void;
  stroke(page: number, points: Float64Array, color: number, width: number, highlighter: boolean, even: boolean): boolean;
  erase(page: number, spots: Float64Array, half: number, whole: boolean): void;
  eraseEnd(): void;
  select(page: number, outline: Float64Array, box: boolean): Selection | undefined;
  selectAt(page: number, x: number, y: number, reach: number): Selection | undefined;
  selectAll(page: number): Selection | undefined;
  selectNone(): void;
  /** The selection alone, on nothing. */
  picture(scale: number): Picture | undefined;
  lift(): void;
  drop(fx: number, fy: number, dx: number, dy: number, angle: number): Selection | undefined;
  remove(): void;
  duplicate(by: number): Selection | undefined;
  recolor(color: number): Selection | undefined;
  undo(): void;
  redo(): void;
  /** The document as it is kept on this device. The PDF does not change, so it comes only the first time or with `all`. */
  draft(all: boolean): { note: ArrayBuffer; beside: { name: string; bytes: ArrayBuffer }[] };
  /** One file with everything inside. */
  copy(): ArrayBuffer;
}
export type Request = { [K in keyof Operations]: { id: number; op: K; args: Parameters<Operations[K]> } }[keyof Operations];
/** Pages to keep drawn, the most urgent first, with the part that can be seen. */
export interface View { show: { page: number; scale: number; top: number; bottom: number }[] }
export type ToWorker = Request | View;

export type FromWorker =
  | { ready: true; threads: number }
  | { id: number; value?: unknown; error?: string; status?: Status }
  /** A finished part of a page, for a canvas of this scale. `last` completes the page. */
  | { page: number; scale: number; x: number; y: number; width: number; height: number; pixels: ArrayBuffer; last: boolean }
  /** The core cannot go on. */
  | { fatal: string };
