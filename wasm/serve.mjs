// serve.mjs - static server for wasm/ on http://localhost:<port>/ (default
// 8080), local only.  Modules, workers and .wasm don't load from file://.
//
//   node wasm/serve.mjs [port]           then open http://localhost:8080/web/
import { createServer } from 'node:http';
import { readFile, stat } from 'node:fs/promises';
import { extname, join, normalize, resolve, sep, dirname } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const TYPES = {
  '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8', '.wasm': 'application/wasm',
  '.json': 'application/json', '.css': 'text/css; charset=utf-8',
  '.wav': 'audio/wav', '.txt': 'text/plain; charset=utf-8', '.md': 'text/plain; charset=utf-8'
};

// routes: { '/path': async (req, res, body) => ... } handled before files
export function startServer({ root, port = 8080, routes = {}, quiet = false } = {}) {
  root = resolve(root || dirname(fileURLToPath(import.meta.url)));
  const server = createServer(async (req, res) => {
    try {
      const url = new URL(req.url, 'http://localhost');
      if (routes[url.pathname]) {
        const chunks = [];
        for await (const c of req) chunks.push(c);
        return await routes[url.pathname](req, res, Buffer.concat(chunks));
      }
      if (req.method !== 'GET' && req.method !== 'HEAD') { res.writeHead(405); return res.end(); }
      let path = normalize(join(root, decodeURIComponent(url.pathname)));
      if (path !== root && !path.startsWith(root + sep)) { res.writeHead(403); return res.end(); }
      let st = await stat(path).catch(() => null);
      if (st && st.isDirectory()) {
        if (!url.pathname.endsWith('/')) { res.writeHead(301, { Location: url.pathname + '/' }); return res.end(); }
        path = join(path, 'index.html');
        st = await stat(path).catch(() => null);
      }
      if (!st || !st.isFile()) { res.writeHead(404, { 'Content-Type': 'text/plain' }); return res.end('not found'); }
      const body = await readFile(path);
      res.writeHead(200, {
        'Content-Type': TYPES[extname(path).toLowerCase()] || 'application/octet-stream',
        'Content-Length': body.length,
        'Cache-Control': 'no-store'              // always the latest build
      });
      res.end(req.method === 'HEAD' ? undefined : body);
    } catch (err) {
      if (!res.headersSent) res.writeHead(500, { 'Content-Type': 'text/plain' });
      res.end(String(err));
    }
  });
  return new Promise((ok, fail) => {
    server.once('error', fail);
    server.listen(port, '127.0.0.1', () => {
      if (!quiet) console.log(`Serving ${root} on http://localhost:${server.address().port}/  (Ctrl+C stops)`);
      ok(server);
    });
  });
}

if (import.meta.url === pathToFileURL(process.argv[1]).href) {
  const port = Number(process.argv[2]) || 8080;
  startServer({ port }).then(() => console.log(`Open http://localhost:${port}/web/`))
    .catch(err => { console.error(err.message); process.exit(1); });
}
