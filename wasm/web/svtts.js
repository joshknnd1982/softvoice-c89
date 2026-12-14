// svtts.js - SVTTS speech for web pages.  The engine runs in a worker
// (svtts-worker.js), so the page stays responsive; audio plays through the
// Web Audio API as the engine makes it, sentence by sentence.
//
//   import { SvTts } from './svtts.js';
//   const tts = new SvTts();
//   await tts.speak('Hello there.', { personality: 13, rate: 180 });
//   tts.stop();                                    // at once
//   const pcm = await tts.synthesize('Hi.');       // Uint8Array, 8-bit, 11025 Hz
//
// Options: personality, the PARAMS of svtts-core.js, trim, phonemes.
export { SAMPLE_RATE, PARAMS, PERSONALITY_COUNT, wavFile, findWords } from './svtts-core.js';
import { SAMPLE_RATE } from './svtts-core.js';

export class SvTts {
  constructor({ workerUrl } = {}) {
    this._url = workerUrl || new URL('./svtts-worker.js', import.meta.url);
    this._ctx = null;
    this._sources = new Set();
    this._startWorker();
  }

  _startWorker() {
    this._worker = new Worker(this._url, { type: 'module' });
    this._pending = new Map();
    this._nextId = 1;
    this._worker.onmessage = e => {
      const p = this._pending.get(e.data.id);
      if (p) p.onMessage(e.data);
    };
    this._worker.onerror = e => {
      e.preventDefault();
      const err = new Error(`worker: ${e.message || 'failed to start'}`);
      for (const p of this._pending.values()) p.reject(err);
      this._pending.clear();
    };
  }

  // one request; onMessage gets every reply until it calls done.  stop()
  // resolves a speech request as { stopped: true } and rejects the others.
  _request(msg, onMessage, speech = false) {
    return new Promise((resolve, reject) => {
      const id = this._nextId++;
      const finish = (f, v) => { this._pending.delete(id); f(v); };
      this._pending.set(id, {
        reject,
        stop: () => speech ? finish(resolve, { stopped: true }) : finish(reject, new Error('stopped')),
        onMessage: m => {
          if (m.type === 'error') finish(reject, new Error(m.message));
          else onMessage(m, v => finish(resolve, v));
        }
      });
      this._worker.postMessage({ id, ...msg });
    });
  }

  // { personalities: [...] }
  info() {
    return this._request({ cmd: 'info' }, (m, done) => done({ personalities: m.personalities }));
  }

  // the settings personality n starts with
  defaults(personality) {
    return this._request({ cmd: 'defaults', personality }, (m, done) => done(m.value));
  }

  // English text -> SoftVoice phonemes
  translate(text) {
    return this._request({ cmd: 'translate', text }, (m, done) => done(m.value));
  }

  _speak(text, opts, onPcm, onWord) {
    const { phonemes, ...settings } = opts || {};
    return this._request({ cmd: 'speak', text, phonemes, settings, words: !!onWord }, (m, done) => {
      if (m.type === 'pcm') onPcm(m.pcm);
      else if (m.type === 'word') onWord(m.word);
      else if (m.type === 'done') done({ rc: m.rc, error: m.error });
    }, true);
  }

  // the whole speech as one Uint8Array.  Rejects on an engine error (or
  // resolves to null if stop() was called).  opts.onWord(word) gets each
  // word of findWords(text) with word.sample, where it starts in the PCM.
  async synthesize(text, opts = {}) {
    const { onWord, ...rest } = opts;
    const parts = [];
    const r = await this._speak(text, rest, pcm => parts.push(pcm), onWord);
    if (r.stopped) return null;
    if (r.rc) throw new Error(r.error);
    const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
    let o = 0;
    for (const p of parts) { out.set(p, o); o += p.length; }
    return out;
  }

  // the AudioContext speak() plays into (made on first use; browsers allow
  // sound only after a user gesture, so call speak() from one, e.g. a click)
  get audioContext() {
    if (!this._ctx) this._ctx = new AudioContext();
    return this._ctx;
  }

  // Plays from the first synthesized sentence on; resolves when playback ends
  // or stops: { rc, error, stopped, seconds }.  opts.onStart() fires when sound
  // starts, opts.onWord({ index, start, end, text, sample }) when it reaches
  // each word of findWords(text) (all of them before resolving, unless stopped).
  async speak(text, opts = {}) {
    const { onStart, onWord, ...rest } = opts;
    const ctx = this.audioContext;
    if (ctx.state === 'suspended') await ctx.resume();
    this.stopAudio();
    let t = 0, samples = 0, last = null, started = false;
    // words wait for the block their sample is in; then for its time
    const waiting = [], timed = [];
    const words = onWord ? this._wordClock(ctx, timed, onWord) : null;
    const place = (s0, n, t0) => {
      while (waiting.length && waiting[0].sample < s0 + n) {
        const w = waiting.shift();
        timed.push({ w, at: t0 + Math.max(0, w.sample - s0) / SAMPLE_RATE });
      }
    };
    const r = await this._speak(text, rest, pcm => {
      const buf = ctx.createBuffer(1, pcm.length, SAMPLE_RATE), d = buf.getChannelData(0);
      for (let i = 0; i < pcm.length; i++) d[i] = (pcm[i] - 128) / 128;
      const src = ctx.createBufferSource();
      src.buffer = buf;
      src.connect(ctx.destination);
      // a little ahead of the clock for the first block, then back to back
      // (later if synthesis fell behind: the words follow their block)
      t = Math.max(t, ctx.currentTime + 0.05);
      src.start(t);
      if (words) place(samples, pcm.length, t);
      t += buf.duration;
      samples += pcm.length;
      this._sources.add(src);
      src.onended = () => this._sources.delete(src);
      last = src;
      if (!started) { started = true; if (onStart) onStart(); }
    }, onWord ? w => waiting.push(w) : undefined);
    // words at the very end of the audio (after its last block)
    if (words) place(samples, Infinity, t);
    const result = { rc: r.rc || 0, error: r.error || null, stopped: !!r.stopped, seconds: samples / SAMPLE_RATE };
    if (r.stopped || !last) {
      if (words) { if (r.stopped) words.cancel(); else words.flush(); }
      return result;
    }
    // wait for the sound to finish (or a stop)
    await new Promise(resolve => {
      if (!this._sources.has(last)) return resolve();
      const end = last.onended;
      last.onended = () => { end(); resolve(); };
      this._waitAudio = () => { result.stopped = true; resolve(); };
    });
    this._waitAudio = null;
    if (words) { if (result.stopped) words.cancel(); else words.flush(); }
    return result;
  }

  // fires timed words ({ w, at }: at in AudioContext time) when they are
  // heard: the context's clock minus its output latency
  _wordClock(ctx, timed, onWord) {
    const fire = upTo => {
      while (timed.length && timed[0].at <= upTo) {
        const { w } = timed.shift();
        try { onWord(w); } catch (e) { setTimeout(() => { throw e; }); }
      }
    };
    const timer = setInterval(() => fire(ctx.currentTime - (ctx.outputLatency || ctx.baseLatency || 0)), 15);
    return {
      flush: () => { clearInterval(timer); fire(Infinity); },
      cancel: () => { clearInterval(timer); timed.length = 0; }
    };
  }

  // silences what speak() has scheduled
  stopAudio() {
    for (const s of this._sources) { try { s.stop(); } catch (e) { /* not started */ } }
    this._sources.clear();
    if (this._waitAudio) this._waitAudio();
  }

  // stops sound and synthesis at once by replacing the worker
  stop() {
    this.stopAudio();
    const pending = [...this._pending.values()];
    this._worker.terminate();
    this._startWorker();
    for (const p of pending) p.stop();
  }

  // ends the worker and the audio context
  close() {
    this.stopAudio();
    this._worker.terminate();
    if (this._ctx) this._ctx.close();
  }
}
