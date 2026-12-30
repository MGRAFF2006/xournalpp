// Writes the samples of the start page to public/samples: node scripts/samples.mjs [SCAN.pdf]
import { chromium } from '@playwright/test';
import { copyFileSync, mkdirSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { gzipSync } from 'node:zlib';

const folder = fileURLToPath(new URL('../public/samples/', import.meta.url)); mkdirSync(folder, { recursive: true });

// A note
let seed = 7; const random = () => (seed = seed * 48271 % 2147483647) / 2147483647 - .5;
const stroke = (points, color = '#000000ff', width = 1.41, tool = 'pen') => `<stroke tool="${tool}" color="${color}" width="${width}">${points.map(([x, y]) => `${x.toFixed(2)} ${y.toFixed(2)}`).join(' ')}</stroke>`;
const path = (from, to, steps = 24, shake = 1.2) => Array.from({ length: steps + 1 }, (_, i) => [from[0] + (to[0] - from[0]) * i / steps + random() * shake, from[1] + (to[1] - from[1]) * i / steps + random() * shake]);
const loop = (x, y, a, b) => Array.from({ length: 49 }, (_, i) => [x + a * Math.cos(i / 48 * 6.4) + random(), y + b * Math.sin(i / 48 * 6.4) + random()]);
const words = (x, y, size, text, color = '#000000ff') => `<text font="Sans" size="${size}" x="${x}" y="${y}" color="${color}">${text}</text>`;
const page = (style, content) => `<page width="595.275591" height="841.889764"><background type="solid" color="#ffffffff" style="${style}"/><layer>${content.join('')}</layer></page>`;
const wave = Array.from({ length: 161 }, (_, i) => [90 + i * 2.5, 250 - 75 * Math.exp(-i / 60) * Math.cos(i / 9)]);
writeFileSync(`${folder}Things to try.xopp`, gzipSync(`<?xml version="1.0" standalone="no"?>\n<xournal creator="xournalpp-web samples" fileversion="4"><title>Things to try</title>${[
  page('lined', [
    words(80, 80, 22, 'Things to try', '#3333ccff'),
    words(80, 128, 12, '1. Write here, slowly and quickly, then small. Does the line follow the pen?\n2. Two fingers scroll and zoom. One finger scrolls. The pen always writes.\n3. Select: draw around the shapes below, drag them, turn them with the upper dot.\n4. Shape: draw a rough line, triangle, rectangle or circle. It becomes even.\n5. Text: tap an empty line and type. Tap the text again to change it.\n6. Eraser: rub through a line, then try “whole strokes”.\n7. Undo everything, redo everything.\n8. Reload the page. Your changes should still be there.\n9. Save a copy and open it with Xournal++ on the laptop.'),
    stroke([...path([110, 380], [230, 382]), ...path([230, 382], [228, 460]), ...path([228, 460], [111, 458]), ...path([111, 458], [110, 380])], '#ff0000ff', 2.26),
    stroke(loop(330, 420, 48, 42), '#008000ff', 2.26),
    stroke([...path([420, 460], [470, 380]), ...path([470, 380], [520, 460]), ...path([520, 460], [420, 460])], '#3333ccff', 2.26),
    stroke(path([110, 520], [500, 522], 40, .8), '#ffff007f', 14, 'highlighter'), words(112, 511, 14, 'Rub over this line with the eraser'),
  ]),
  page('graph', [
    words(80, 60, 18, 'Damped oscillation'), stroke([[90, 250], [510, 250]], '#000000ff', .85), stroke([[90, 350], [90, 150]], '#000000ff', .85), stroke(wave, '#3333ccff', 1.41),
    words(300, 160, 12, 'x(t) = A · exp(−δt) · cos(ωt)'), stroke(path([330, 178], [250, 215], 14), '#ff0000ff', 1.41),
  ]),
  page('plain', [words(80, 60, 12, 'An empty page')]),
].join('')}</xournal>\n`));

// A PDF
const browser = await chromium.launch(), tab = await browser.newPage();
const chapter = (number, title, body) => `<section><h1>${number} ${title}</h1>${body}</section>`, curve = (d, w) => `<svg viewBox="0 0 400 150" width="100%"><path d="M20 75H390M20 140V10" stroke="#000" fill="none"/><path fill="none" stroke="#2347ae" stroke-width="2" d="M${Array.from({ length: 181 }, (_, i) => `${20 + i * 2} ${(75 - 58 * Math.exp(-i * d) * Math.cos(i * w)).toFixed(2)}`).join('L')}"/></svg>`;
const mass = 'A mass <i>m</i> on a spring with stiffness <i>k</i> is pulled back towards its rest position with a force that grows with the distance. Friction takes energy out of the motion, so that every swing is a little smaller than the one before. ';
await tab.setContent(`<style>@page{size:A4;margin:25mm}body{font:11.5pt/1.55 serif}section{break-after:page}h1{font-size:19pt}math{font-size:15pt;margin:14pt 0}.task{border:1px solid #888;padding:10pt;min-height:60mm}</style>${[
  chapter(1, 'Oscillations', `<p>${mass.repeat(2)}</p><math display="block"><mrow><mi>m</mi><mover><mi>x</mi><mo>¨</mo></mover><mo>+</mo><mi>c</mi><mover><mi>x</mi><mo>˙</mo></mover><mo>+</mo><mi>k</mi><mi>x</mi><mo>=</mo><mn>0</mn></mrow></math><p>${mass}</p>${curve(.012, .16)}<p>Figure 1: The distance over time with little friction.</p>`),
  chapter(2, 'Weak damping', `<p>${mass.repeat(3)}</p>${curve(.03, .22)}<p>${mass.repeat(2)}</p>`),
  chapter(3, 'Strong damping', `<p>${mass.repeat(2)}</p>${curve(.05, .02)}<p>${mass.repeat(3)}</p>`),
  chapter(4, 'Exercise', `<p>A mass of 0.5 kg hangs on a spring with 200 N/m. How long does one swing take without friction?</p><div class="task">Your answer:</div><p>Draw the motion for the first second:</p><div class="task"></div>`),
].join('')}`);
await tab.pdf({ path: `${folder}Lecture.pdf`, preferCSSPageSize: true }); await browser.close();
if (process.argv[2]) copyFileSync(process.argv[2], `${folder}Scanned book.pdf`);
