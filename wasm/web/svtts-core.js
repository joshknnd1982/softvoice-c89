// svtts-core.js - the engine (build/svtts.mjs) as a synchronous JavaScript
// object, for Node.js or a worker.  Pages use svtts.js, which runs it in a
// worker so the page stays responsive and speech can be stopped.
//
//   const eng = await loadEngine();
//   eng.configure({ personality: 13, rate: 180 });
//   const pcm = eng.synthesize('Hello there.');   // Uint8Array, 8-bit, 11025 Hz
import createModule from '../build/svtts.mjs';

export const SAMPLE_RATE = 11025;

// the engine's SvParam values (src/svtts.h) and their ranges
export const PARAMS = {
  rate:      { id: 0,  min: 20, max: 500 },
  pitch:     { id: 1,  min: 10, max: 2000 },
  gender:    { id: 2,  min: 0,  max: 3 },     // vocal tract: male, female, child, giant
  glottal:   { id: 3,  min: 0,  max: 8 },     // glottal source waveform
  perturb:   { id: 4,  min: 0,  max: 500 },   // F0 jitter
  f0range:   { id: 5,  min: 0,  max: 500 },   // intonation range, %
  f0style:   { id: 6,  min: 0,  max: 4 },     // normal 1, normal 2, monotone, sing, random
  vfactor:   { id: 7,  min: -32768, max: 32767 },   // vowel duration, %
  voicing:   { id: 8,  min: 0,  max: 2 },     // normal, breathy, whispered
  avbias:    { id: 9,  min: -32768, max: 32767 },
  ahbias:    { id: 10, min: -32768, max: 32767 },
  afbias:    { id: 11, min: -32768, max: 32767 },
  speakmode: { id: 12, min: 0,  max: 3 }      // natural, word by word, spell, (none)
};

export const PERSONALITY_COUNT = 20;

// common non-Latin-1 characters; the rest become spaces
const MAP = {
  0x2018: "'", 0x2019: "'", 0x201A: "'", 0x201B: "'", 0x2032: "'",
  0x201C: '"', 0x201D: '"', 0x201E: '"', 0x2033: '"',
  0x2010: '-', 0x2011: '-', 0x2012: '-', 0x2013: '-', 0x2014: '-', 0x2015: '-', 0x2212: '-',
  0x2026: '...', 0x20AC: ' euro ', 0x2022: ' '
};

// JS string -> NUL-terminated Latin-1 bytes.  With offsets, also returns
// where each string index (UTF-16 unit) starts in the bytes.
export function toLatin1(s, offsets = false) {
  const out = [], at = [];
  s = String(s);
  for (let i = 0; i < s.length; ) {
    const c = s.codePointAt(i), units = c > 0xFFFF ? 2 : 1;
    for (let u = 0; u < units; u++) at.push(out.length);
    if (c < 0x100) out.push(c);
    else for (const m of MAP[c] || ' ') out.push(m.charCodeAt(0));
    i += units;
  }
  at.push(out.length);
  out.push(0);
  const bytes = Uint8Array.from(out);
  return offsets ? { bytes, at } : bytes;
}

// the words speak() reports: [{ index, start, end, text, tokenStart }], string
// indices.  A word is a whitespace-separated run containing a letter or digit,
// outside {...} groups; start..end exclude surrounding punctuation, tokenStart
// is where the run (and the translator's word) starts.
export function findWords(text) {
  const words = [], s = String(text), alnum = /[\p{L}\p{N}]/u;
  let i = 0, depth = 0;
  while (i < s.length) {
    if (s[i] === '{') { depth++; i++; continue; }
    if (s[i] === '}') { if (depth) depth--; i++; continue; }
    if (depth || /\s/.test(s[i])) { i++; continue; }
    let j = i;
    while (j < s.length && !/\s/.test(s[j]) && s[j] !== '{') j++;
    const tok = s.slice(i, j);
    let a = 0, b = tok.length;
    while (a < b && !alnum.test(tok[a])) a++;
    while (b > a && !alnum.test(tok[b - 1])) b--;
    if (a < b) words.push({ index: words.length, start: i + a, end: i + b, text: tok.slice(a, b), tokenStart: i });
    i = j;
  }
  return words;
}

export async function loadEngine(moduleOptions) {
  return new Engine(await createModule(moduleOptions || {}));
}

export class Engine {
  constructor(M) {
    this.M = M;
    this.v = M._sv_open();
    if (!this.v) throw new Error('sv_open failed');
    this._sink = null;
    this._nextId = 1;
    this._marks = null;
    M.onPcm = (id, view) => { if (this._sink && id === this._sinkId) this._sink(view); };
    M.onMark = (id, value, sample) => { if (this._marks && id === this._sinkId) this._marks(value, sample); };
  }

  close() {
    if (this.v) this.M._sv_close(this.v);
    this.v = 0;
  }

  errorText(rc) { return this.M.UTF8ToString(this.M._sv_error_text(rc)); }

  personalityName(n) {
    const p = this.M._sv_personality_name(n);
    return p ? this.M.UTF8ToString(p) : null;
  }

  personalities() {
    const r = [];
    for (let i = 0; i < PERSONALITY_COUNT; i++) r.push(this.personalityName(i));
    return r;
  }

  // the parameter values personality n starts with
  defaults(n) {
    const M = this.M, v = M._sv_open(), r = { personality: n };
    try {
      this._check(M._sv_set_personality(v, n), 'personality');
      for (const k in PARAMS) r[k] = M._sv_get_param(v, PARAMS[k].id);
    } finally { M._sv_close(v); }
    return r;
  }

  get(name) { return this.M._sv_get_param(this.v, PARAMS[name].id); }

  // { personality, rate, pitch, ..., trim }.  A personality restarts the voice
  // as a new sv_open would (dropping earlier changes, including embedded
  // commands); then the given parameters are set.
  configure(opts = {}) {
    const M = this.M;
    if (opts.personality !== undefined) {
      const n = opts.personality | 0;
      if (n < 0 || n >= PERSONALITY_COUNT) throw new RangeError(`personality: ${n} out of range`);
      const trim = this._trim;
      M._sv_close(this.v);
      this.v = M._sv_open();
      if (!this.v) throw new Error('sv_open failed');
      if (trim) M._sv_set_trim(this.v, 1);
      this._check(M._sv_set_personality(this.v, n), 'personality');
    }
    for (const k in PARAMS)
      if (opts[k] !== undefined) this._check(M._sv_set_param(this.v, PARAMS[k].id, opts[k] | 0), k);
    // trim: drop the silence padding each sentence's last 4 KB buffer
    if (opts.trim !== undefined) {
      this._trim = !!opts.trim;
      M._sv_set_trim(this.v, this._trim ? 1 : 0);
    }
  }

  _check(rc, what) {
    if (rc) throw new RangeError(`${what}: ${this.errorText(rc)}`);
  }

  _string(s) {
    const b = toLatin1(s), p = this.M._malloc(b.length);
    if (!p) throw new Error('out of memory');
    this.M.HEAPU8.set(b, p);
    return p;
  }

  // onChunk(Uint8Array) gets each PCM block (a copy).  onWord({ index, start,
  // end, text, sample }) is called for each word of findWords(text) before the
  // block holding its first sample; text only, the audio is unchanged.
  // Returns 0 or the engine's error (audio before it is still delivered).
  speak(text, { phonemes = false, onChunk, onWord } = {}) {
    const M = this.M, id = this._nextId++;
    const words = onWord && !phonemes ? findWords(text) : null;
    const { bytes, at } = toLatin1(text, true);
    const p = M._malloc(bytes.length);
    if (!p) throw new Error('out of memory');
    M.HEAPU8.set(bytes, p);
    let offs = 0;
    this._sinkId = id;
    this._sink = view => { if (onChunk) onChunk(view.slice()); };
    try {
      if (!words) return M._svw_speak(this.v, id, p, phonemes ? 1 : 0);
      offs = M._malloc(4 * Math.max(1, words.length));
      if (!offs) throw new Error('out of memory');
      const o32 = new Int32Array(M.HEAPU8.buffer, offs, words.length);
      words.forEach((w, i) => { o32[i] = at[w.tokenStart]; });
      let next = 0;
      this._marks = (value, sample) => {
        // values repeat every 30000 words; they come in text order
        for (let k = next; k < words.length; k++)
          if (k % 30000 + 1 === value) {
            for (; next <= k; next++) onWord({ ...words[next], sample });
            return;
          }
      };
      const rc = M._svw_speak_words(this.v, id, p, offs, words.length);
      // after an error, words the audio never reached are not reported
      return rc;
    } finally {
      this._sink = null;
      this._marks = null;
      if (offs) M._free(offs);
      M._free(p);
    }
  }

  // the whole text as one Uint8Array; throws on an engine error
  synthesize(text, opts = {}) {
    const parts = [];
    let n = 0;
    const rc = this.speak(text, { ...opts, onChunk: c => { parts.push(c); n += c.length; } });
    if (rc) throw new Error(this.errorText(rc));
    const out = new Uint8Array(n);
    let o = 0;
    for (const c of parts) { out.set(c, o); o += c.length; }
    return out;
  }

  // English text -> SoftVoice phonemes
  translate(text) {
    const M = this.M, p = this._string(text);
    try {
      const r = M._svw_translate(p);
      if (!r) throw new Error('translation failed');
      const s = M.UTF8ToString(r);
      M._free(r);
      return s;
    } finally { M._free(p); }
  }
}

// 8-bit PCM -> a WAV file (Uint8Array), as the command line tool writes it
export function wavFile(pcm) {
  const out = new Uint8Array(44 + pcm.length), d = new DataView(out.buffer);
  const str = (o, s) => { for (let i = 0; i < s.length; i++) out[o + i] = s.charCodeAt(i); };
  str(0, 'RIFF'); d.setUint32(4, 36 + pcm.length, true);
  str(8, 'WAVEfmt '); d.setUint32(16, 16, true);
  d.setUint16(20, 1, true); d.setUint16(22, 1, true);
  d.setUint32(24, SAMPLE_RATE, true); d.setUint32(28, SAMPLE_RATE, true);
  d.setUint16(32, 1, true); d.setUint16(34, 8, true);
  str(36, 'data'); d.setUint32(40, pcm.length, true);
  out.set(pcm, 44);
  return out;
}
