// browser_test.mjs - runs web/test.html in headless Microsoft Edge (or the
// browser given): the page uses the real worker API (web/svtts.js) and
// checks it against the native svtts.exe, whose results this script
// computes and serves at /__cases.  The page posts its outcome to /__result.
//
//   node wasm/test/browser_test.mjs [--browser path\to\msedge.exe] [--native svtts.exe] [--show]
//
// --show opens a visible window instead of a headless one.
import { spawn, spawnSync } from 'node:child_process';
import { readFileSync, writeFileSync, mkdtempSync, rmSync, existsSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { tmpdir } from 'node:os';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { startServer } from '../serve.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const root = join(here, '..', '..');
const arg = (name, def) => { const i = process.argv.indexOf(name); return i > 0 ? process.argv[i + 1] : def; };
const native = arg('--native', join(root, 'svtts.exe'));
const browser = arg('--browser', [
  'C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe',
  'C:\\Program Files\\Microsoft\\Edge\\Application\\msedge.exe',
  'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe'
].find(existsSync));
const show = process.argv.includes('--show');
if (!browser) { console.error('no browser found (use --browser)'); process.exit(2); }
if (!existsSync(native)) { console.error(`no ${native} (run build_cli.bat)`); process.exit(2); }

const work = mkdtempSync(join(tmpdir(), 'svtts-browser-'));
const corpus = join(root, 'test', 'corpus');
const lines = name => readFileSync(join(corpus, name), 'latin1').split(/\r?\n/).filter(l => l.trim());
const CLI = { personality: '-v', speakmode: '-mode', rate: '-rate', pitch: '-pitch', voicing: '-voicing', f0style: '-f0style', vfactor: '-vfactor' };

// expected results from the native tool
const cases = [], translations = [];
function addCase(text, settings, phonemes) {
  const inFile = join(work, 'in.txt'), out = join(work, 'out.raw');
  writeFileSync(inFile, Buffer.from(text, 'latin1'));
  const args = [];
  for (const k in settings) args.push(CLI[k], String(settings[k]));
  if (phonemes) args.push('-p');
  const r = spawnSync(native, [...args, '-r', '-o', out, '-f', inFile]);
  if (r.status !== 0) return;          // errors are tested separately
  const pcm = readFileSync(out);
  cases.push({ text, settings, phonemes, length: pcm.length, sha256: createHash('sha256').update(pcm).digest('hex') });
}
for (const l of lines('english.txt').slice(0, 20))
  for (const s of [{ personality: 0 }, { personality: 13 }, { personality: 1, rate: 250, pitch: 180 }]) addCase(l, s, false);
for (const l of lines('extra.txt')) addCase(l, { personality: 5, voicing: 2, f0style: 3 }, false);
for (const l of lines('embed.txt')) addCase(l, { personality: 0 }, true);
for (const l of lines('phon.txt').slice(0, 15)) addCase(l, { personality: 4, rate: 90, vfactor: 150 }, true);
for (const text of lines('tran_edge.txt').slice(0, 60)) {
  writeFileSync(join(work, 'in.txt'), Buffer.from(text, 'latin1'));
  const r = spawnSync(native, ['-t', '-f', join(work, 'in.txt')], { encoding: 'latin1' });
  if (r.status === 0) translations.push({ text, phonemes: r.stdout.replace(/\r?\n$/, '') });
}

let finish;
const result = new Promise(res => { finish = res; });
const server = await startServer({
  port: 0, quiet: true,
  routes: {
    '/__cases': (req, res) => {
      res.writeHead(200, { 'Content-Type': 'application/json' });
      res.end(JSON.stringify({ cases, translations }));
    },
    '/__result': (req, res, body) => {
      res.writeHead(204); res.end();
      finish(JSON.parse(body.toString('utf8')));
    }
  }
});
const url = `http://localhost:${server.address().port}/web/test.html`;
console.log(`${cases.length} syntheses, ${translations.length} translations; ${url}`);

const profile = join(work, 'profile');
const flags = [`--user-data-dir=${profile}`, '--no-first-run', '--no-default-browser-check',
  '--autoplay-policy=no-user-gesture-required', '--disable-extensions'];
if (!show) flags.push('--headless=new', '--disable-gpu', '--mute-audio');
const proc = spawn(browser, [...flags, url], { stdio: 'ignore' });

const timeout = setTimeout(() => finish({ fatal: 'timed out after 180 s' }), 180000);
const r = await result;
clearTimeout(timeout);
proc.kill();
server.close();
await new Promise(res => setTimeout(res, 500));     // let the browser let go of its profile
try { rmSync(work, { recursive: true, force: true }); } catch (e) { /* still in use */ }

for (const l of r.log || []) console.log(l);
if (r.fatal) console.log('FATAL ' + r.fatal);
if (r.userAgent) console.log(r.userAgent);
console.log(`pass=${r.pass || 0} fail=${r.fail || 0}`);
process.exit(r.fatal || r.fail || !r.pass ? 1 : 0);
