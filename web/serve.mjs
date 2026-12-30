// Serves the built program (default: app/dist beside this file) for this machine only: node serve.mjs [FOLDER] [PORT]
// The note engine uses threads, which browsers allow only with the two Cross-Origin headers below.
import { createReadStream } from 'node:fs';
import { stat } from 'node:fs/promises';
import { createServer } from 'node:http';
import { extname, join, normalize } from 'node:path';
import { fileURLToPath } from 'node:url';

const folder = process.argv[2] ?? fileURLToPath(new URL('app/dist', import.meta.url)), port = Number(process.argv[3] ?? 8790);
const types = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.css': 'text/css', '.wasm': 'application/wasm', '.svg': 'image/svg+xml', '.pdf': 'application/pdf' };
const size = path => stat(path).then(found => found.isFile() ? found : undefined, () => undefined);

createServer(async (request, response) => {
  const headers = { 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp', 'Cross-Origin-Resource-Policy': 'same-origin', 'X-Content-Type-Options': 'nosniff' };
  if (request.method !== 'GET' && request.method !== 'HEAD') { response.writeHead(405, headers).end(); return; }
  let path;
  try { path = normalize(decodeURIComponent(new URL(request.url, 'http://localhost').pathname)); } catch { response.writeHead(400, headers).end(); return; }
  if (path.endsWith('/')) path += 'index.html';
  const plain = await size(join(folder, path));
  if (!plain) { response.writeHead(404, headers).end('Not found'); return; }
  // Written by the build next to large files
  const small = /\bbr\b/.test(request.headers['accept-encoding'] ?? '') ? await size(join(folder, `${path}.br`)) : undefined, file = small ?? plain;
  const tag = `"${file.size.toString(36)}-${Math.floor(file.mtimeMs).toString(36)}"`;
  Object.assign(headers, { 'Content-Type': types[extname(path)] ?? 'application/octet-stream', ETag: tag, Vary: 'Accept-Encoding', 'Cache-Control': path.startsWith('/assets/') ? 'max-age=31536000, immutable' : 'no-cache' });
  if (request.headers['if-none-match'] === tag) { response.writeHead(304, headers).end(); return; }
  if (small) headers['Content-Encoding'] = 'br';
  response.writeHead(200, { ...headers, 'Content-Length': file.size });
  if (request.method === 'HEAD') { response.end(); return; }
  createReadStream(join(folder, small ? `${path}.br` : path)).on('error', () => response.destroy()).pipe(response);
}).listen(port, '127.0.0.1', () => console.log(`http://127.0.0.1:${port}/ shows ${folder}`));
