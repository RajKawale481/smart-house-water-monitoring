import { createServer } from 'node:http';
import { readFile, mkdir } from 'node:fs/promises';
import { join, extname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { createApp } from './src/app.js';

// Resolve bundled static files from the Vercel project root. The local server
// still resolves relative to this module so `npm start` works from any cwd.
const root = process.env.VERCEL
  ? process.cwd()
  : fileURLToPath(new URL('.', import.meta.url));
// Vercel functions have a read-only project directory. Keep the demo database
// in its per-instance scratch directory there; local development keeps data/.
const dataDir = process.env.VERCEL
  ? join(process.env.TMPDIR || '/tmp', 'smart-house-water-monitoring')
  : join(root, 'data');
await mkdir(dataDir, { recursive: true });
const app = await createApp(join(dataDir, 'water.sqlite'));
const types = { '.html':'text/html; charset=utf-8', '.css':'text/css; charset=utf-8', '.js':'text/javascript; charset=utf-8', '.svg':'image/svg+xml' };
const server = createServer(async (req, res) => {
  try {
    const url = new URL(req.url, 'http://localhost');
    if (url.pathname.startsWith('/api/')) return await app.handle(req, res, url);
    const rel = url.pathname === '/' ? 'public/index.html' : `public${decodeURIComponent(url.pathname)}`;
    if (rel.includes('..')) { res.writeHead(400).end('Bad path'); return; }
    const body = await readFile(join(root, rel));
    res.writeHead(200, { 'Content-Type': types[extname(rel)] || 'application/octet-stream', 'Cache-Control':'no-cache' }); res.end(body);
  } catch (error) { res.writeHead(error.code === 'ENOENT' ? 404 : 500, { 'Content-Type':'text/plain' }).end(error.code === 'ENOENT' ? 'Not found' : 'Server error'); }
});
server.listen(Number(process.env.PORT || 3000), () => console.log(`Smart Water Management running at http://localhost:${server.address().port}`));
