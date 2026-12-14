// api_test.mjs - checks the JavaScript API (web/svtts-core.js on
// build/svtts.mjs) against the native svtts.exe: the same PCM for the same
// text and settings, byte for byte, and the same phonemes for -t.
//
//   node wasm/test/api_test.mjs [path-to-svtts.exe]
import { spawnSync } from 'node:child_process';
import { readFileSync, writeFileSync, mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { loadEngine, PARAMS, wavFile, findWords } from '../web/svtts-core.js';

const here = dirname(fileURLToPath(import.meta.url));
const root = join(here, '..', '..');
const native = process.argv[2] || join(root, 'svtts.exe');
const corpus = join(root, 'test', 'corpus');
const work = mkdtempSync(join(tmpdir(), 'svtts-api-'));

// CLI option for each API setting
const CLI = { personality: '-v', speakmode: '-mode' };
for (const k in PARAMS) if (!CLI[k]) CLI[k] = '-' + k;

function runNative(text, opts, phonemes) {
  const inFile = join(work, 'in.txt'), out = join(work, 'out.raw');
  writeFileSync(inFile, Buffer.from(text, 'latin1'));
  const args = [];
  for (const k of Object.keys(opts)) args.push(CLI[k], String(opts[k]));
  if (phonemes) args.push('-p');
  args.push('-r', '-o', out, '-f', inFile);
  const r = spawnSync(native, args);
  return { rc: r.status, pcm: r.status === 0 || r.status === 1 ? readFileSync(out) : null };
}

function lines(name) {
  return readFileSync(join(corpus, name), 'latin1').split(/\r?\n/).filter(l => l.trim());
}

const eng = await loadEngine();
let pass = 0, fail = 0;
const failed = (what, detail) => { fail++; console.log(`FAIL ${what}${detail ? ': ' + detail : ''}`); };

// PCM: text and phoneme corpora, several settings
const TEXT_SETS = [{ personality: 0 }, { personality: 13 },
  { personality: 1, rate: 250, pitch: 180 }, { personality: 9, speakmode: 1 },
  { personality: 5, voicing: 2, f0style: 3 }, { personality: 3, speakmode: 2 }];
const PHON_SETS = [{ personality: 0 }, { personality: 4, rate: 90, vfactor: 150 }];
const cases = [];
for (const f of ['english.txt', 'extra.txt', 'orig_bug.txt'])
  for (const l of lines(f)) for (const s of TEXT_SETS) cases.push([f, l, s, false]);
// odd input for the translator, and so for the word markers
for (const l of lines('tran_edge.txt')) cases.push(['tran_edge.txt', l, { personality: 0 }, false]);
for (const f of ['phon.txt', 'all.txt', 'embed.txt'])
  for (const l of lines(f)) for (const s of PHON_SETS) cases.push([f, l, s, true]);

for (const [f, text, set, phonemes] of cases) {
  const what = `${f} ${JSON.stringify(set)} ${text.slice(0, 50)}`;
  const n = runNative(text, set, phonemes);
  eng.configure({ trim: false, ...set });
  const parts = [];
  const rc = eng.speak(text, { phonemes, onChunk: c => parts.push(c) });
  const pcm = Buffer.concat(parts.map(c => Buffer.from(c)));
  // the CLI exits 1 on an engine error, after writing the audio before it
  if ((rc ? 1 : 0) !== n.rc) failed(what, `result ${rc} vs exit ${n.rc}`);
  else if (!n.pcm || !pcm.equals(n.pcm)) failed(what, `${pcm.length} vs ${n.pcm && n.pcm.length} bytes`);
  else pass++;

  // with word events: the same audio, and every word once, in order
  if (!phonemes) {
    eng.configure({ trim: false, ...set });
    const parts2 = [], got = [];
    const rc2 = eng.speak(text, { onChunk: c => parts2.push(c), onWord: w => got.push(w) });
    const pcm2 = Buffer.concat(parts2.map(c => Buffer.from(c)));
    const want = findWords(text);
    let order = got.length === want.length || rc2 !== 0;
    for (let i = 0; i < got.length && order; i++)
      order = got[i].index === i && got[i].start === want[i].start &&
              got[i].sample >= (i ? got[i - 1].sample : 0) && got[i].sample <= pcm2.length;
    if (rc2 !== rc || !pcm2.equals(pcm)) failed('words: ' + what, `audio differs (${pcm2.length} vs ${pcm.length}, rc ${rc2})`);
    else if (!order) failed('words: ' + what, `${got.length}/${want.length} words: ` +
      got.map(w => `${w.text}@${w.sample}`).join(' ').slice(0, 200));
    else pass++;
  }
}

// word timing: the words of a known text start where the speech does
{
  const text = 'Hello. -- {rate 300} 123 apples, "quoted" words; and no final period --';
  eng.configure({ personality: 0, trim: true });
  const got = [], parts = [];
  const rc = eng.speak(text, { onChunk: c => parts.push(c), onWord: w => got.push(w) });
  const total = parts.reduce((n, c) => n + c.length, 0);
  const names = got.map(w => w.text).join(' ');
  const rising = got.every((w, i) => !i || w.sample > got[i - 1].sample);
  if (rc === 0 && names === 'Hello 123 apples quoted words and no final period' && rising &&
      got[0].sample < 2000 && got[got.length - 1].sample < total) pass++;
  else failed('word list', `rc ${rc}: ${got.map(w => `${w.text}@${w.sample}`).join(' ')} (total ${total})`);
  // spelled: the words still come, each later than the one before
  eng.configure({ personality: 0, speakmode: 2, trim: true });
  const sp = [];
  eng.speak('abc def ghi', { onWord: w => sp.push(w.sample) });
  if (sp.length === 3 && sp[0] < sp[1] && sp[1] < sp[2]) pass++; else failed('spelled words', sp.join(' '));
  // a word after the last phonemes (here "--" has none, "x" does): no phoneme error
  eng.configure({ personality: 0, trim: false });
  const tail = [];
  const rc3 = eng.speak('Hello there 9', { onWord: w => tail.push(w.text) });
  if (rc3 === 0 && tail.join(' ') === 'Hello there 9') pass++; else failed('last word', `rc ${rc3}: ${tail.join(' ')}`);
  // a last word the translator drops (no phonemes): its marker would end
  // the phoneme string, so it is reported at the end of the audio instead
  for (const t of ['Hello there Ω', 'Hello there ð', 'Hello there ª', 'One. Two Ω Ω']) {
    eng.configure({ personality: 0, trim: false });
    const plain = eng.synthesize(t);
    const ws = [], parts3 = [];
    const rc4 = eng.speak(t, { onChunk: c => parts3.push(c), onWord: w => ws.push(w) });
    const pcm3 = Buffer.concat(parts3.map(c => Buffer.from(c)));
    const want = findWords(t);
    if (rc4 === 0 && pcm3.equals(Buffer.from(plain)) && ws.length === want.length &&
        ws[ws.length - 1].sample === pcm3.length) pass++;
    else failed('dropped last word ' + JSON.stringify(t), `rc ${rc4}, ${ws.map(w => `${w.text}@${w.sample}`).join(' ')} (${pcm3.length} vs ${plain.length})`);
  }
  // characters outside Latin-1 and the BMP keep the string positions right
  const emoji = 'Café \u{1F600} naïve “quote” end.';
  const ew = [];
  eng.speak(emoji, { onWord: w => ew.push(emoji.slice(w.start, w.end)) });
  if (ew.join('|') === 'Café|naïve|quote|end') pass++; else failed('word positions', ew.join('|'));
}

// translation
for (const text of lines('tran_edge.txt')) {
  const inFile = join(work, 'in.txt');
  writeFileSync(inFile, Buffer.from(text, 'latin1'));
  const r = spawnSync(native, ['-t', '-f', inFile], { encoding: 'latin1' });
  const want = r.stdout.replace(/\r?\n$/, '');
  let got;
  try { got = eng.translate(text); } catch (e) { got = 'ERROR ' + e.message; }
  if (got === want) pass++; else failed(`translate ${text.slice(0, 50)}`, `${got} | ${want}`);
}

// the WAV writer matches the CLI's file
{
  const text = 'Hello there.';
  const inFile = join(work, 'in.txt'), out = join(work, 'out.wav');
  writeFileSync(inFile, text);
  spawnSync(native, ['-v', '13', '-o', out, '-f', inFile]);
  eng.configure({ personality: 13, trim: false });
  if (Buffer.from(wavFile(eng.synthesize(text))).equals(readFileSync(out))) pass++;
  else failed('wavFile');
}

// trim: the same speech without the padding, so shorter but never longer
{
  eng.configure({ personality: 0, trim: false });
  const full = eng.synthesize('One. Two. Three.');
  eng.configure({ trim: true });
  const trimmed = eng.synthesize('One. Two. Three.');
  eng.configure({ trim: false });
  if (trimmed.length > 0 && trimmed.length < full.length) pass++;
  else failed('trim', `${trimmed.length} vs ${full.length}`);
}

// errors: a bad parameter value, a phoneme error
try { eng.configure({ rate: 5 }); failed('range check', 'no error'); } catch (e) { e instanceof RangeError ? pass++ : failed('range check', e.message); }
eng.configure({ personality: 0 });
if (eng.speak('XYZ5.', { phonemes: true }) !== 0) pass++; else failed('phoneme error', 'no error');
// a fresh voice for each personality: spell mode does not carry over
eng.configure({ personality: 0, speakmode: 2 });
eng.configure({ personality: 0 });
if (eng.get('speakmode') === 0) pass++; else failed('fresh voice', 'speakmode kept');
if (eng.personalities().length === 20 && eng.personalities()[13] === 'Old Woman') pass++; else failed('personalities');
if (eng.defaults(13).rate === 115 && eng.defaults(13).pitch === 270) pass++; else failed('defaults', JSON.stringify(eng.defaults(13)));

rmSync(work, { recursive: true, force: true });
console.log(`pass=${pass} fail=${fail}`);
process.exit(fail ? 1 : 0);
