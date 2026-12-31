import { expect, test } from '@playwright/test';
import type { CDPSession, Page } from '@playwright/test';
import { readFileSync } from 'node:fs';
import { gunzipSync } from 'node:zlib';

const problems: string[] = [];
test.beforeEach(({ page }) => { problems.length = 0; page.on('pageerror', error => problems.push(error.message)); });
test.afterEach(() => { expect(problems).toEqual([]); });

const open = async (page: Page, sample = 'Things to try') => { await page.goto('./'); await page.getByRole('button', { name: sample, exact: false }).first().click(); await whole(page); };
/** Shows a whole page, so that a test reaches everything on it */
const whole = async (page: Page) => { await drawn(page); for (let i = 0; i < 4; i++) await page.getByRole('button', { name: 'Smaller' }).click(); await drawn(page); };
/** Until everything near is drawn */
const drawn = async (page: Page) => { await expect(page.locator('.leaf canvas').first()).toBeVisible(); await expect(page.locator('.leaf[aria-busy]')).toHaveCount(0); };
const kept = (page: Page) => expect(page.locator('[data-part=state]')).toContainText('Kept on this device');
/** Pixels of a page that are not white, in page units */
const ink = (page: Page, x: number, y: number, width: number, height: number, leaf = 0) => page.locator('.leaf').nth(leaf).locator(':scope > canvas').evaluate((canvas: HTMLCanvasElement, [x, y, width, height]) => {
  const scale = canvas.width / parseFloat(canvas.parentElement!.style.getPropertyValue('--width')), { data } = canvas.getContext('2d')!.getImageData(x! * scale, y! * scale, width! * scale, height! * scale);
  let count = 0; for (let i = 0; i < data.length; i += 4) if (data[i]! + data[i + 1]! + data[i + 2]! < 500) count++; return count;
}, [x, y, width, height]);
/** Drags over the page through places in page units. */
async function drag(page: Page, spots: [number, number][], leaf = 0) {
  const at = await page.locator('.leaf').nth(leaf).evaluate(element => { const { x, y, width } = element.getBoundingClientRect(); return { x, y, zoom: width / parseFloat(element.style.getPropertyValue('--width')) }; });
  const place = ([x, y]: [number, number]) => [at.x + x * at.zoom, at.y + y * at.zoom] as const;
  await page.mouse.move(...place(spots[0]!)); await page.mouse.down(); for (const spot of spots.slice(1)) await page.mouse.move(...place(spot), { steps: 6 }); await page.mouse.up();
}
const tool = (page: Page, name: string) => page.getByRole('toolbar').getByRole('button', { name, exact: true }).click();
const EMPTY: [number, number, number, number] = [100, 570, 300, 40];

test('writes, undoes and redoes', async ({ page }) => {
  await open(page); const before = await ink(page, ...EMPTY);
  await drag(page, [[110, 580], [390, 600]]);
  await expect.poll(() => ink(page, ...EMPTY)).toBeGreaterThan(before + 100); const after = await ink(page, ...EMPTY);
  await page.getByRole('button', { name: 'Undo' }).click(); await expect.poll(() => ink(page, ...EMPTY)).toBe(before);
  await page.keyboard.press('Control+y'); await expect.poll(() => ink(page, ...EMPTY)).toBe(after); await expect(page.locator('[data-part=message]')).toBeEmpty();
});
test('smooths shaky lines only when asked to', async ({ page }) => {
  await open(page); const zigzag = Array.from({ length: 60 }, (_, i): [number, number] => [110 + i * 4.5, 590 + (i % 2 ? 12 : -12)]), edge = () => ink(page, 150, 582, 200, 3);
  await drag(page, zigzag); await expect.poll(() => ink(page, ...EMPTY)).toBeGreaterThan(100); await expect.poll(edge).toBeGreaterThan(20); await page.getByRole('button', { name: 'Undo' }).click(); await expect.poll(edge).toBe(0);
  const loaded = page.waitForResponse(/xournalpp-tools\.wasm/); await page.locator('[data-part=lines]').selectOption('strong'); await loaded; await page.waitForTimeout(300);
  await drag(page, zigzag); await expect.poll(() => ink(page, ...EMPTY)).toBeGreaterThan(100); await kept(page); expect(await edge()).toBe(0);
  // It ends where the pen was, and the choice stays
  expect(await ink(page, 366, 580, 14, 20)).toBeGreaterThan(5); await page.reload(); await expect(page.locator('[data-part=lines]')).toHaveValue('strong');
});
test('makes a rough rectangle even', async ({ page }) => {
  await open(page); await tool(page, 'Shape'); await drag(page, [[110, 575], [380, 577], [378, 700], [112, 698], [110, 576]]);
  await expect(page.getByRole('button', { name: 'Undo' })).toBeEnabled(); await kept(page);
  await page.keyboard.press('Control+a'); await expect(page.locator('[data-part=chosen]')).toContainText('things'); await expect(page.locator('[data-part=message]')).toBeEmpty();
});
test('draws shapes and axes from one place to another', async ({ page }) => {
  await open(page); await tool(page, 'Shape'); await expect(page.getByLabel('Equal')).toBeHidden(); await page.locator('[data-part=form]').selectOption('Rectangle'); await page.waitForTimeout(500);
  await drag(page, [[120, 560], [200, 570], [180, 640]]);
  for (const [x, y, w, h] of [[118, 590, 5, 20], [178, 590, 5, 20], [140, 558, 20, 5], [140, 638, 20, 5]] as const) await expect.poll(() => ink(page, x, y, w, h)).toBeGreaterThan(5);
  expect(await ink(page, 130, 575, 40, 50)).toBe(0); await page.getByRole('button', { name: 'Undo' }).click(); await expect.poll(() => ink(page, 118, 590, 5, 20)).toBe(0);
  await page.locator('[data-part=form]').selectOption('Axes'); await page.getByLabel('Centred').check(); await drag(page, [[250, 660], [340, 570]]);
  await expect.poll(() => ink(page, 248, 580, 5, 60)).toBeGreaterThan(20); expect(await ink(page, 270, 658, 60, 5)).toBeGreaterThan(20); expect(await ink(page, 260, 580, 70, 70)).toBe(0);
  await kept(page); await page.reload(); await whole(page); await tool(page, 'Shape'); await expect(page.locator('[data-part=form]')).toHaveValue('axes'); expect(await ink(page, 248, 580, 5, 60)).toBeGreaterThan(20);
});
test('draws a curve through places and takes the last one back', async ({ page }) => {
  await open(page); await tool(page, 'Shape'); await page.locator('[data-part=form]').selectOption('Curve'); await page.waitForTimeout(500); const done = page.getByRole('button', { name: 'Finish curve' });
  await drag(page, [[120, 650], [120, 590]]); await expect(done).toBeVisible(); await drag(page, [[260, 650], [260, 710]]); await drag(page, [[380, 600], [380, 600]]);
  await page.getByRole('button', { name: 'Undo' }).click(); await done.click(); await expect(done).toBeHidden();
  // Bent upwards between the first two, nothing at the third
  await expect.poll(() => ink(page, 170, 595, 40, 20)).toBeGreaterThan(10); expect(await ink(page, 150, 640, 80, 20)).toBe(0); expect(await ink(page, 300, 590, 90, 60)).toBe(0);
  await page.getByRole('button', { name: 'Undo' }).click(); await expect.poll(() => ink(page, 170, 595, 40, 20)).toBe(0);
  // Closed at the first place, and kept
  for (const spot of [[120, 580], [200, 580], [200, 650], [120, 580]] as [number, number][]) await drag(page, [spot, spot]);
  await expect(done).toBeHidden(); await expect.poll(() => ink(page, 140, 577, 40, 6)).toBeGreaterThan(20); expect(await ink(page, 197, 600, 6, 30)).toBeGreaterThan(20); await kept(page);
  // Another tool finishes an open one
  await drag(page, [[260, 580], [260, 580]]); await drag(page, [[340, 580], [340, 580]]); await tool(page, 'Pen'); await expect.poll(() => ink(page, 280, 577, 40, 6)).toBeGreaterThan(20);
});
test('draws along a setsquare and around a compass', async ({ page }) => {
  await open(page); const guide = page.locator('.guide'), face = guide.locator('canvas'), choose = page.locator('[data-part=guide]'), CM = 28.34;
  /** Its origin in page units */
  const origin = () => guide.evaluate((box: HTMLElement) => { const leaf = box.closest<HTMLElement>('.leaf')!, zoom = leaf.getBoundingClientRect().width / parseFloat(leaf.style.getPropertyValue('--width')); return { x: parseFloat(box.style.left) / zoom, y: parseFloat(box.style.top) / zoom }; });
  /** Drags a handle to a place of the page */
  const pull = async (name: string, x: number, y: number) => { const grip = (await guide.locator(`[data-grip=${name}]`).boundingBox())!, leaf = (await page.locator('.leaf').first().boundingBox())!, zoom = await page.locator('.leaf').first().evaluate((e: HTMLElement) => e.getBoundingClientRect().width / parseFloat(e.style.getPropertyValue('--width'))); await page.mouse.move(grip.x + grip.width / 2, grip.y + grip.height / 2); await page.mouse.down(); await page.mouse.move(leaf.x + x * zoom, leaf.y + y * zoom, { steps: 5 }); await page.mouse.up(); };
  await choose.selectOption('setsquare'); await expect(face).toBeVisible(); await expect.poll(() => face.evaluate((c: HTMLCanvasElement) => c.width)).toBeGreaterThan(300);
  // Below everything on the page, then a shaky line along its long side
  await pull('move', 297, 560 + .3 * 8 * CM); const at = await origin(); expect(Math.abs(at.y - 560)).toBeLessThan(3);
  await drag(page, [[at.x - 120, at.y + 4], [at.x - 60, at.y + 9], [at.x, at.y - 5], [at.x + 120, at.y + 8]]);
  await expect.poll(() => ink(page, at.x - 110, at.y - 2, 220, 4)).toBeGreaterThan(100); expect(await ink(page, at.x - 110, at.y + 3, 220, 10)).toBe(0); await page.getByRole('button', { name: 'Undo' }).click();
  // Turned by a right angle
  await pull('turn', at.x - .2 * 8 * CM, at.y + .55 * 8 * CM); await expect(guide.locator('output')).toHaveText('90.0°');
  await choose.selectOption('compass'); await expect(guide.locator('output')).toHaveText('0.0°'); await pull('move', 300, 640 + .3 * 3 * CM); const middle = await origin(), r = 3 * CM - 5;
  await drag(page, [[middle.x + r, middle.y], [middle.x + r * .7, middle.y + r * .7], [middle.x, middle.y + r], [middle.x - r, middle.y]]);
  await expect.poll(() => ink(page, middle.x - 20, middle.y + 3 * CM - 5, 40, 8)).toBeGreaterThan(15); expect(await ink(page, middle.x - 6, middle.y + 60, 12, 15)).toBe(0); expect(await ink(page, middle.x - 6, middle.y - 3 * CM - 3, 12, 6)).toBe(0);
  await choose.selectOption(''); await expect(face).toBeHidden(); await kept(page);
});
test('erases a part and whole strokes', async ({ page }) => {
  await open(page); await drag(page, [[110, 590], [390, 590]]); await expect.poll(() => ink(page, 230, 570, 40, 40)).toBeGreaterThan(20);
  await tool(page, 'Eraser'); await drag(page, [[250, 575], [250, 605]]);
  await expect.poll(() => ink(page, 247, 585, 6, 10)).toBe(0); expect(await ink(page, 120, 585, 60, 10)).toBeGreaterThan(20);
  await page.getByLabel('Removes').selectOption('whole'); await drag(page, [[150, 575], [150, 605]]); await expect.poll(() => ink(page, 120, 585, 60, 10)).toBe(0); expect(await ink(page, 300, 585, 60, 10)).toBeGreaterThan(20);
});
test('selects with a lasso, moves, resizes, turns, recolours and deletes', async ({ page }) => {
  await open(page); await tool(page, 'Select'); await drag(page, [[95, 365], [245, 365], [245, 475], [95, 475], [95, 366]]);
  const box = page.getByRole('group', { name: 'Selection' }); await expect(box).toBeVisible(); await expect(page.locator('[data-part=chosen]')).toHaveText('1 thing');
  await drag(page, [[170, 420], [170, 640]]); await expect.poll(() => ink(page, 100, 590, 140, 100)).toBeGreaterThan(500); expect(await ink(page, 105, 390, 10, 50)).toBe(0);
  await page.keyboard.press('Control+z'); await expect.poll(() => ink(page, 105, 390, 10, 50)).toBeGreaterThan(20); await expect(box).toBeHidden();
  // A tap takes the uppermost thing
  await drag(page, [[111, 420], [111, 420]]); await expect(box).toBeVisible();
  const turn = (await box.locator('[data-handle=turn]').boundingBox())!, frame = (await box.boundingBox())!; await page.mouse.move(turn.x + 17, turn.y + 17); await page.mouse.down(); await page.mouse.move(frame.x + frame.width + 80, frame.y + frame.height / 2, { steps: 8 }); await page.mouse.up();
  await expect.poll(async () => { const now = (await box.boundingBox())!; return now.height > now.width; }).toBe(true);
  await page.getByRole('button', { name: 'Green' }).click(); await page.getByRole('button', { name: 'Duplicate' }).click(); await page.getByRole('button', { name: 'Delete' }).click(); await expect(box).toBeHidden(); await kept(page);
});
test('types a text, changes it and undoes', async ({ page }) => {
  await open(page); await tool(page, 'Text'); const area = [100, 560, 300, 60] as const, before = await ink(page, ...area);
  await drag(page, [[120, 590], [120, 590]]); await page.keyboard.type('Größe 12'); await expect.poll(() => ink(page, ...area)).toBeGreaterThan(before + 40); const one = await ink(page, ...area);
  await page.keyboard.press('Enter'); await page.keyboard.type('zwei'); await page.waitForTimeout(300); await page.keyboard.press('ArrowUp'); await page.keyboard.press('Home'); await page.keyboard.type('Die '); await page.keyboard.press('Escape');
  await expect(page.locator('.text-frame')).toHaveCount(0); await kept(page); expect(await ink(page, ...area)).toBeGreaterThan(one);
  // Reload, open it again and look at the whole text
  await page.reload(); await whole(page); await tool(page, 'Text'); await drag(page, [[130, 580], [130, 580]]); await expect(page.getByLabel('Text on the page')).toHaveValue('Die Größe 12\nzwei');
  await page.keyboard.press('Control+a'); await page.keyboard.press('Delete'); await tool(page, 'Pen'); await expect.poll(() => ink(page, ...area)).toBe(before);
  await page.getByRole('button', { name: 'Undo' }).click(); await expect.poll(() => ink(page, ...area)).toBeGreaterThan(one);
});
test('keeps a text that is still being typed', async ({ page }) => {
  await open(page); await tool(page, 'Text'); await drag(page, [[120, 590], [120, 590]]); await page.keyboard.type('unfertig'); await kept(page); await expect(page.locator('.text-frame')).toBeVisible();
  await page.reload(); await whole(page); await tool(page, 'Text'); await drag(page, [[130, 580], [130, 580]]); await expect(page.getByLabel('Text on the page')).toHaveValue('unfertig');
  // At once somewhere else: both are kept
  await drag(page, [[120, 660], [120, 660]]); await page.keyboard.type('zweiter'); await tool(page, 'Select'); await page.keyboard.press('Control+a'); await expect.poll(() => ink(page, 100, 640, 200, 40)).toBeGreaterThan(20);
});
test('keeps changes over a reload and saves a copy', async ({ page }) => {
  await open(page); await drag(page, [[110, 580], [390, 600]]); await expect.poll(() => ink(page, ...EMPTY)).toBeGreaterThan(100); await kept(page); const written = await ink(page, ...EMPTY);
  await page.reload(); await whole(page); expect(await ink(page, ...EMPTY)).toBe(written); await expect(page.locator('[data-part=name]')).toHaveText('Things to try.xopp');
  const [download] = await Promise.all([page.waitForEvent('download'), page.getByRole('button', { name: 'Save a copy' }).click()]); expect(download.suggestedFilename()).toMatch(/^Things.to.try-copy\.xopp$/);
  const xml = gunzipSync(readFileSync(await download.path())).toString(); expect(xml).toContain('fileversion="4"'); expect(xml.match(/<stroke /g)!.length).toBeGreaterThan(5);
  await page.getByRole('button', { name: 'Close' }).click(); await expect(page.getByRole('button', { name: /^Things to try-?.*pages/ })).toBeVisible();
});
test('writes on a PDF, keeps it over a reload and saves one file with the PDF inside', async ({ page }) => {
  await open(page, 'Lecture'); expect(await ink(page, 60, 60, 460, 300)).toBeGreaterThan(1000);
  const before = await ink(page, 60, 700, 300, 100); await drag(page, [[70, 760], [350, 780]]); await expect.poll(() => ink(page, 60, 700, 300, 100)).toBeGreaterThan(before + 100); await kept(page); const written = await ink(page, 60, 700, 300, 100);
  await page.reload(); await whole(page); expect(Math.abs(await ink(page, 60, 700, 300, 100) - written)).toBeLessThan(4); expect(await ink(page, 60, 60, 460, 300)).toBeGreaterThan(1000);
  const [download] = await Promise.all([page.waitForEvent('download'), page.getByRole('button', { name: 'Save a copy' }).click()]), file = await download.path(); expect(readFileSync(file).subarray(0, 2).toString()).toBe('PK');
  await page.getByRole('button', { name: 'Close' }).click(); await page.locator('[data-part=files]').setInputFiles({ name: 'again.xopp', mimeType: 'application/octet-stream', buffer: readFileSync(file) }); await whole(page); expect(Math.abs(await ink(page, 60, 700, 300, 100) - written)).toBeLessThan(4);
});
test('makes a PDF of the pages with everything on them', async ({ page }) => {
  await open(page, 'Lecture'); await drag(page, [[70, 760], [350, 780]]); await kept(page); const written = await ink(page, 60, 700, 300, 100), text = await ink(page, 60, 60, 460, 300);
  const [download] = await Promise.all([page.waitForEvent('download'), page.getByRole('button', { name: 'PDF', exact: true }).click()]); expect(download.suggestedFilename()).toBe('Lecture-notes.pdf'); const bytes = readFileSync(await download.path());
  await page.getByRole('button', { name: 'Close' }).click(); await page.locator('[data-part=files]').setInputFiles({ name: 'made.pdf', mimeType: 'application/pdf', buffer: bytes }); await whole(page); await expect(page.locator('[data-part=count]')).toHaveText('of 4');
  expect(Math.abs(await ink(page, 60, 700, 300, 100) / written - 1)).toBeLessThan(.15); expect(Math.abs(await ink(page, 60, 60, 460, 300) / text - 1)).toBeLessThan(.15);
});
test('adds, moves, duplicates and deletes pages', async ({ page }) => {
  await open(page, 'Lecture'); const count = page.locator('[data-part=count]'), first = await ink(page, 60, 480, 460, 200), second = await ink(page, 60, 480, 460, 200, 1); expect(Math.abs(first - second)).toBeGreaterThan(500); // Letters are smoothed a little differently, depending on the size a page was drawn in before
  const same = (now: number, page: number) => expect(Math.abs(now - page)).toBeLessThan(250);
  await page.getByRole('button', { name: 'Pages', exact: true }).click(); await drawn(page);
  const list = page.locator('.pages [role=button]'); await expect(list).toHaveCount(4); await expect.poll(() => list.nth(1).locator('canvas').evaluate((canvas: HTMLCanvasElement) => canvas.width)).toBeGreaterThan(90);
  // The first page below the second, with the mouse
  const from = (await list.nth(0).boundingBox())!, to = (await list.nth(1).boundingBox())!; await page.mouse.move(from.x + 40, from.y + 40); await page.mouse.down(); await page.mouse.move(to.x + 40, to.y + to.height - 8, { steps: 8 }); await page.mouse.up();
  await expect.poll(async () => Math.abs(await ink(page, 60, 480, 460, 200, 1) - first)).toBeLessThan(250); await drawn(page); same(await ink(page, 60, 480, 460, 200, 0), second); await expect(page.locator('[data-part=page]')).toHaveValue('2');
  await page.getByRole('button', { name: 'Add a page' }).click(); await expect(count).toHaveText('of 5'); await expect(page.locator('[data-part=page]')).toHaveValue('3'); await drawn(page); expect(await ink(page, 60, 480, 460, 200, 2)).toBe(0);
  await page.getByRole('button', { name: 'Copy', exact: true }).click(); await expect(count).toHaveText('of 6'); for (let i = 0; i < 3; i++) { await page.getByRole('button', { name: 'Undo' }).click(); await page.waitForTimeout(200); } await expect(count).toHaveText('of 4'); await list.nth(0).click(); await expect(page.locator('[data-part=page]')).toHaveValue('1'); await drawn(page); same(await ink(page, 60, 480, 460, 200, 0), first);
  await list.nth(0).click(); await page.getByRole('button', { name: 'Delete', exact: true }).click(); await expect(count).toHaveText('of 3'); await drawn(page); same(await ink(page, 60, 480, 460, 200, 0), second); await kept(page);
  await page.reload(); await whole(page); await expect(count).toHaveText('of 3'); same(await ink(page, 60, 480, 460, 200, 0), second);
});
test('asks for a PDF that was moved', async ({ page }) => {
  await page.goto('./'); const note = '<?xml version="1.0"?><xournal creator="test" fileversion="4"><page width="595.3" height="841.9"><background type="pdf" domain="absolute" filename="/home/someone/Lecture.pdf" pageno="1"/><layer/></page></xournal>';
  await page.locator('[data-part=files]').setInputFiles({ name: 'moved.xopp', mimeType: 'application/octet-stream', buffer: Buffer.from(note) }); await drawn(page); await expect(page.locator('[data-part=missing]')).toContainText('Lecture.pdf');
  await page.locator('[data-part=pdf]').setInputFiles('public/samples/Lecture.pdf'); await expect(page.locator('[data-part=missing]')).toBeHidden(); await expect.poll(() => ink(page, 60, 60, 460, 300)).toBeGreaterThan(1000);
});
test('says why a file cannot be opened', async ({ page }) => {
  await page.goto('./'); await page.locator('[data-part=files]').setInputFiles({ name: 'broken.xopp', mimeType: 'application/octet-stream', buffer: Buffer.from('nothing') }); await expect(page.locator('[data-part=message]')).not.toBeEmpty(); await expect(page.locator('#start')).toBeVisible();
  await page.getByRole('button', { name: 'Lecture' }).click(); await drawn(page); await expect(page.locator('[data-part=message]')).toBeEmpty();
});
test('jumps through a long scan', async ({ page }) => {
  await open(page, 'Scanned'); const field = page.locator('[data-part=page]'); await field.fill('150'); await field.press('Enter');
  await expect.poll(() => page.locator('.leaf').nth(149).locator('canvas').count()).toBeGreaterThan(0); await drawn(page); await expect(field).toHaveValue('150');
  await drag(page, [[100, 100], [300, 130]], 149); await kept(page); expect(await page.locator('.leaf > canvas').count()).toBeLessThan(8);
});

test.describe('with fingers', () => {
  test.skip(({ browserName }) => browserName !== 'chromium', 'Only Chromium lets a test touch with two fingers');
  let client: CDPSession; test.beforeEach(async ({ page }) => { client = await page.context().newCDPSession(page); });
  const touch = (type: 'touchStart' | 'touchMove' | 'touchEnd', ...points: [number, number][]) => client.send('Input.dispatchTouchEvent', { type, touchPoints: points.map(([x, y], id) => ({ x, y, id })) });
  test('one finger scrolls and leaves the note alone', async ({ page }) => {
    await open(page); await touch('touchStart', [600, 600]); for (let y = 580; y >= 300; y -= 20) await touch('touchMove', [600, y]); await touch('touchEnd');
    expect(await page.locator('.scroll').evaluate(element => element.scrollTop)).toBeGreaterThan(200); await expect(page.getByRole('button', { name: 'Undo' })).toBeDisabled();
  });
  test('two fingers zoom the pages, not the window, around the fingers', async ({ page }) => {
    await open(page); const wide = () => page.locator('.leaf').first().evaluate(element => element.getBoundingClientRect().width), before = await wide();
    await touch('touchStart', [560, 500]); await touch('touchStart', [560, 500], [640, 500]); for (let by = 10; by <= 80; by += 10) await touch('touchMove', [560 - by, 500], [640 + by, 500]); await touch('touchEnd');
    expect(await wide() / before).toBeGreaterThan(1.8); expect(await page.evaluate(() => visualViewport!.scale)).toBe(1); await drawn(page); await expect(page.getByRole('button', { name: 'Undo' })).toBeDisabled();
  });
  test('a finger writes if it may', async ({ page }) => {
    await open(page); await page.getByLabel('Finger draws').check(); await touch('touchStart', [500, 780]); for (let x = 510; x < 640; x += 10) await touch('touchMove', [x, 780]); await touch('touchEnd'); await expect(page.getByRole('button', { name: 'Undo' })).toBeEnabled();
  });
});
test('a hand on the screen does not disturb the pen', async ({ page }) => {
  await open(page); await page.locator('[data-testid=live]').evaluate((canvas: HTMLCanvasElement) => {
    const box = canvas.getBoundingClientRect(), send = (type: string, pointerType: string, pointerId: number, x: number, y: number) => canvas.dispatchEvent(new PointerEvent(type, { bubbles: true, cancelable: true, pointerType, pointerId, isPrimary: pointerId < 6, clientX: box.x + x, clientY: box.y + y, pressure: .5, buttons: type === 'pointerup' ? 0 : 1 }));
    canvas.setPointerCapture = () => {}; send('pointerdown', 'pen', 2, 100, 480); for (let x = 100; x < 200; x += 10) send('pointermove', 'pen', 2, x, 480);
    send('pointerdown', 'touch', 5, 250, 520); send('pointerdown', 'touch', 6, 280, 540); send('pointermove', 'touch', 5, 200, 500);
    for (let x = 200; x < 300; x += 10) send('pointermove', 'pen', 2, x, 480); send('pointerup', 'pen', 2, 300, 480); send('pointerup', 'touch', 5, 250, 520); send('pointerup', 'touch', 6, 280, 540);
  });
  await expect(page.getByRole('button', { name: 'Undo' })).toBeEnabled(); await expect.poll(() => ink(page, 115, 580, 230, 40)).toBeGreaterThan(100);
});
test('says clearly when the browser does not share memory', async ({ page }) => {
  await page.route('**/*', async route => { const answer = await route.fetch(), headers = answer.headers(); delete headers['cross-origin-opener-policy']; delete headers['cross-origin-embedder-policy']; await route.fulfill({ response: answer, headers }); });
  await page.goto('./'); await expect(page.locator('[data-part=cannot]')).toContainText('shared memory'); await expect(page.getByRole('button', { name: 'Open a PDF' })).toBeDisabled();
});
