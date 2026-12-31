/** What the interface and the worker with the C++ core say to each other. Lengths are page units unless they say pixels. */
export interface Area { x: number; y: number; width: number; height: number }
export interface PageSize { width: number; height: number }
/** `id` stays with a page when it moves. */
export interface Page extends PageSize { id: number }
export interface Opened { pages: Page[]; /** Name of the PDF that has to be chosen. */ missing: string; threads: number }
export interface Selection { count: number; area: Area; onlyInk: boolean }
export interface Picture { width: number; height: number; pixels: ArrayBuffer }
/** The text being typed. `cursor` counts as strings do here. `above` and `below` are the places one line further, if there is one. `follow` keeps it to the lines of the page. */
export interface TextState { content: string; cursor: number; above: number | undefined; below: number | undefined; frame: Area; caret: Area; color: number; size: number; follow: boolean; around: boolean }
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
  /** A setsquare or compass of a size in cm on nothing, `left` and `top` of its origin. All in page units. */
  guide(compass: boolean, size: number, scale: number, area: Area): Picture | undefined;
  lift(): void;
  drop(fx: number, fy: number, dx: number, dy: number, angle: number): Selection | undefined;
  remove(): void;
  duplicate(by: number): Selection | undefined;
  recolor(color: number): Selection | undefined;
  /** Types into the text at a place, or a new one with these looks. */
  textBegin(page: number, x: number, y: number, looks: Pick<TextState, 'color' | 'size' | 'follow' | 'around'>): TextState | undefined;
  textSet(content: string, cursor: number, anchor: number): TextState | undefined;
  textCursor(cursor: number, anchor: number): TextState | undefined;
  textStyle(looks: Pick<TextState, 'color' | 'size' | 'follow' | 'around'>, cursor: number): TextState | undefined;
  textFind(x: number, y: number): number;
  textEnd(): void;
  /** An empty page in front of page `at`. */
  pageAdd(at: number): void;
  pageDuplicate(page: number): void;
  pageDelete(page: number): void;
  pageMove(page: number, to: number): void;
  /** A small picture. */
  thumbnail(page: number, scale: number): Picture | undefined;
  undo(): void;
  redo(): void;
  /** The document as it is kept on this device. The PDF does not change, so it comes only the first time or with `all`. */
  draft(all: boolean): { note: ArrayBuffer; beside: { name: string; bytes: ArrayBuffer }[] };
  /** One file with everything inside. */
  copy(): ArrayBuffer;
  /** All pages as they look. */
  exportPdf(): ArrayBuffer;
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
  /** The pages were rearranged. Everything after it counts them in this order. */
  | { pages: Page[] }
  /** These look different now. */
  | { touched: number[] }
  /** The core cannot go on. */
  | { fatal: string };
