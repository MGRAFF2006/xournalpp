import { chromium } from '@playwright/test';
import { spawn } from 'node:child_process';
const server = spawn('node', ['../serve.mjs', 'dist', '8792']); await new Promise(r => setTimeout(r, 500));
const b = await chromium.launch(); b.on('disconnected', () => console.log('browser gone'));
const p = await (await b.newContext({ viewport: { width: 1180, height: 820 } })).newPage(); p.on('crash', () => console.log('CRASH')); p.on('console', m => console.log(m.text())); await p.goto('http://127.0.0.1:8792/');
const order = process.argv.slice(2);
await p.evaluate(async order => {
  const url = performance.getEntriesByType('resource').map(e => e.name).find(n => /worker/.test(n));
  const w = new Worker(url, { type: 'module', name: new URL('core/', document.baseURI).href }); let id = 0; const waits = new Map(); let onpart = () => {};
  let ready; const isReady = new Promise(r => ready = r); w.onmessage = ({ data }) => { if (data.ready) ready(data); else if (data.id) waits.get(data.id)(data); else if (data.last) onpart(); else if (data.fatal) onpart(data.fatal); };
  const run = (op, ...args) => new Promise(r => { waits.set(++id, r); w.postMessage({ id, op, args }); });
  await isReady; const files = { t: 'Things to try.xopp', l: 'Lecture.pdf', s: 'Scanned book.pdf' };
  for (const c of order) {
    const name = files[c[0]], n = Number(c.slice(1)); const t = performance.now();
    if (await Promise.race([run('open', [{ name, bytes: await (await fetch('samples/' + name)).arrayBuffer() }], name), new Promise(r => setTimeout(r, 9000, 'HANG'))]) === 'HANG') { console.log(c, 'open HANG'); return; }
    for (let i = 0; i < n; i++) { const scale = 1 + i * .37 % 1.3, done = new Promise(r => onpart = r); w.postMessage({ show: [{ page: 0, scale, top: 0, bottom: 500 }] }); const how = await Promise.race([done, new Promise(r => setTimeout(r, 9000, 'HANG'))]); if (how) { console.log(c, how, 'at', i); return; } }
    console.log(c, 'ok', Math.round(performance.now() - t));
  }
}, order).catch(e => console.log(e.message.slice(0, 200)));
await b.close(); server.kill(); process.exit();
