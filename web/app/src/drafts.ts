/** Notes with changes that are not in a copy yet, kept on this device. The files behind the pages are kept once. */
export interface Draft { id: string; /** Name of the file that was opened. */ name: string; at: number; pages: number; note: ArrayBuffer }
interface Beside { id: string; draft: string; name: string; bytes: ArrayBuffer }

let database: Promise<IDBDatabase> | undefined;
function open(): Promise<IDBDatabase> {
  return database ??= new Promise<IDBDatabase>((resolve, reject) => {
    const request = indexedDB.open('xournalpp-web', 1);
    request.onupgradeneeded = () => { request.result.createObjectStore('drafts', { keyPath: 'id' }); request.result.createObjectStore('beside', { keyPath: 'id' }).createIndex('draft', 'draft'); };
    request.onsuccess = () => { request.result.onversionchange = () => { request.result.close(); database = undefined; }; resolve(request.result); };
    request.onerror = () => { database = undefined; reject(request.error ?? new Error('The storage of this browser is not available.')); };
  });
}
async function run<T>(mode: IDBTransactionMode, work: (drafts: IDBObjectStore, beside: IDBObjectStore) => IDBRequest<T> | void): Promise<T | undefined> {
  const transaction = (await open()).transaction(['drafts', 'beside'], mode), request = work(transaction.objectStore('drafts'), transaction.objectStore('beside'));
  return new Promise((resolve, reject) => { transaction.oncomplete = () => resolve(request ? request.result : undefined); transaction.onerror = transaction.onabort = () => reject(transaction.error ?? new Error('This device could not store the note.')); });
}
/** The note and new files behind it are stored together or not at all. */
export const storeDraft = (draft: Draft, files: { name: string; bytes: ArrayBuffer }[]) => run('readwrite', (drafts, beside) => { drafts.put(draft); for (const { name, bytes } of files) beside.put({ id: `${draft.id}/${name}`, draft: draft.id, name, bytes } satisfies Beside); });
export async function listDrafts(): Promise<Omit<Draft, 'note'>[]> { return ((await run<Draft[]>('readonly', drafts => drafts.getAll())) ?? []).map(({ id, name, at, pages }) => ({ id, name, at, pages })).sort((a, b) => b.at - a.at); }
export async function loadDraft(id: string): Promise<{ draft: Draft; files: { name: string; bytes: ArrayBuffer }[] } | undefined> {
  const draft = await run<Draft>('readonly', drafts => drafts.get(id));
  return draft && { draft, files: ((await run<Beside[]>('readonly', (_, beside) => beside.index('draft').getAll(id))) ?? []).map(({ name, bytes }) => ({ name, bytes })) };
}
export const removeDraft = (id: string) => run('readwrite', (drafts, beside) => { drafts.delete(id); const keys = beside.index('draft').getAllKeys(id); keys.onsuccess = () => { for (const key of keys.result) beside.delete(key); }; });
