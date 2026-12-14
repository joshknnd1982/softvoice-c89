// svtts-worker.js - runs svtts-core.js in a module worker for svtts.js.
// Requests are { id, cmd, ... }; replies { id, type, ... }.  A speak posts
// pcm blocks (transferred) and, if asked, each word before the block holding
// word.sample, then done.  It can't be interrupted: svtts.js terminates the worker.
import { loadEngine } from './svtts-core.js';

const ready = loadEngine();

self.onmessage = async (e) => {
  const { id, cmd } = e.data;
  try {
    const eng = await ready;
    switch (cmd) {
    case 'info':
      self.postMessage({ id, type: 'info', personalities: eng.personalities() });
      break;
    case 'defaults':
      self.postMessage({ id, type: 'result', value: eng.defaults(e.data.personality | 0) });
      break;
    case 'translate':
      self.postMessage({ id, type: 'result', value: eng.translate(e.data.text) });
      break;
    case 'speak': {
      eng.configure(e.data.settings || {});
      const rc = eng.speak(e.data.text, {
        phonemes: !!e.data.phonemes,
        onChunk: pcm => self.postMessage({ id, type: 'pcm', pcm }, [pcm.buffer]),
        onWord: e.data.words ? word => self.postMessage({ id, type: 'word', word }) : undefined
      });
      self.postMessage({ id, type: 'done', rc, error: rc ? eng.errorText(rc) : null });
      break;
    }
    default:
      throw new Error(`unknown request ${cmd}`);
    }
  } catch (err) {
    self.postMessage({ id, type: 'error', message: err && err.message ? err.message : String(err) });
  }
};
