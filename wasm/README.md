# SVTTS WebAssembly port

The synthesizer (`../src`) compiled to WebAssembly with Emscripten: a
JavaScript API for web pages (the engine runs in a worker, audio plays through
the Web Audio API as it is made), a demo page, and the command line tool for
Node.js. The output is byte-identical to the native build, and so to the
original DLLs.

```
wasm/
  build.bat            builds build\ (build.bat clean removes it)
  serve.bat            local web server + opens the demo page
  serve.mjs            the server (Node.js), also used by the browser test
  svwasm.c             C side of the API: speak with PCM and word callbacks, translate
  svwasm_lib.js        the JavaScript the C side calls (emcc --js-library)
  compare.sh           CLI build against the native svtts.exe
  web/
    svtts.js           the API for pages: class SvTts (speak, stop, synthesize, ...)
    svtts-worker.js    the worker it runs the engine in
    svtts-core.js      the engine as a synchronous object (worker, Node.js)
    index.html         demo page
    test.html          the browser test page
  test/
    api_test.mjs       svtts-core.js in Node.js against the native svtts.exe
    browser_test.mjs   test.html in headless Edge against the native svtts.exe
  build/               (built) svtts.mjs + svtts.wasm: the library;
                       svtts_cli.js + svtts_cli.wasm: the command line tool
```

## Setting up (Windows)

Install the Emscripten SDK once, in `c:\emsdk` (or set `EMSDK` to where it
is):

```bat
git clone https://github.com/emscripten-core/emsdk.git c:\emsdk
cd c:\emsdk
emsdk install latest
emsdk activate latest
```

The SDK brings its own Node.js and Python, but `emsdk install` needs a Python
to start. If none is on the PATH, unpack the SDK's own
(`python-<version>-win-amd64.zip`, URL in `emsdk_manifest.json`) to a folder
*outside* `c:\emsdk` (inside, the installer overwrites the Python it runs
from), put it on the PATH for the install, and delete it afterwards.

The native reference for the tests is `svtts.exe` in the repository root
(`build_cli.bat`).

## Building

```bat
wasm\build.bat
```

It runs `emsdk_env.bat` itself (also from Git Bash) and compiles with
`-std=c89 -pedantic -Wall -Wextra` (no warnings). The library is
`build\svtts.mjs` (an ES module, about 8 KB) with `build\svtts.wasm` (about
380 KB).

## Trying it in the browser

```bat
wasm\serve.bat
```

serves `wasm\` on `http://localhost:8080/` (to this machine only) and opens
the demo page, `http://localhost:8080/web/`: text or phonemes, every voice
parameter (choosing a personality loads its settings), Speak, Stop, Save as
WAV, Show phonemes. Ctrl+C in the window stops the server.
`node wasm\serve.mjs [port]` is the same without opening the page.

The page has to come from `http://`: from `file://` the browser refuses to
load the module, the worker and the `.wasm` file. The server sends
`Cache-Control: no-store`, so a reload always gets the latest build.

## The API

```js
import { SvTts, wavFile } from './svtts.js';

const tts = new SvTts();
const { personalities } = await tts.info();          // ['Male', 'Female', ...]
await tts.speak('Hello there.', { personality: 13, rate: 180 });   // resolves when it has been heard
tts.stop();                                          // at once, also mid-sentence
const pcm = await tts.synthesize('Hi.', { trim: true });   // Uint8Array: 8-bit unsigned, mono, 11025 Hz
const file = wavFile(pcm);                           // the same WAV the CLI writes
const phonemes = await tts.translate('I have 123 apples.');
const preset = await tts.defaults(13);               // { rate: 115, pitch: 270, ... }

// word highlighting: called when the sound reaches each word
await tts.speak(text, { onWord: w => highlight(w.start, w.end) });   // w: { index, start, end, text, sample }
const words = findWords(text);                       // the same words, to prepare the display
```

Settings: `personality` 0..19 (starts the voice afresh, as a new `sv_open`
would), and the engine's parameters `rate` `pitch` `gender` `glottal`
`perturb` `f0range` `f0style` `vfactor` `voicing` `avbias` `ahbias`
`afbias` `speakmode` (ranges in `svtts-core.js`); `trim` drops the silence
the original padded every sentence with; `phonemes` says the text is
SoftVoice phonemes. A value out of range rejects with a `RangeError`; an
engine error (e.g. a phoneme code error) is reported with the audio made
before it.

`speak()` plays each block (about 0.37 s) as soon as the worker makes it, so
long texts start at once. Browsers allow sound only after a user gesture: call
`speak()` from a click. `stop()` silences the audio and replaces the worker
(without threads, and so without special server headers, a running synthesis
cannot be interrupted otherwise); pending `speak` / `synthesize` calls resolve
as `{ stopped: true }` / `null`, other requests reject.

Text is converted to the Latin-1 the translator reads; curly quotes and
dashes become ASCII, other characters outside Latin-1 become spaces.
`{{...}}` in text passes SoftVoice embedded commands to the engine, as in the
CLI.

### Words

With `onWord`, `speak()` reports each word when its sound is heard: the
word's position in the text (`start`, `end`: string indices, without the
punctuation around it), its `text`, its `index` in `findWords(text)`, and
`sample`, where it starts in the audio. A word is a run of characters
between spaces that has a letter or digit, outside `{...}` groups. Every
word is reported, in order, before `speak()` resolves (unless stopped:
`stop()` ends the events at once). `synthesize(text, { onWord })`
reports the same words with their samples without playing anything. Words
are for text, not for `phonemes`.

How: `sv_speak_marked` puts a `{user n}` marker before each word without
changing the pronunciation, and the synthesizer reports the sample where the
audio reaches it; the audio is the same with or without words (the tests
check this). A last word with no phonemes (such as `Ω`) would leave a marker
alone at the end, which the synthesizer rejects, so that marker is dropped and
the word reported at the end of the audio. `speak()` times each word from the
block its sample is in, so timing stays right if playback waits for synthesis.

The demo page shows the text in a reading view while it speaks, with the
current word highlighted (the "Highlight words" checkbox).

`svtts-core.js` is the same engine without the worker, for Node.js or a
worker of your own: `const eng = await loadEngine(); eng.configure({...});
eng.synthesize(text)` (synchronous; `eng.speak(text, { onChunk, onWord })`
for blocks and words as they are made).

## Testing

Three levels, each against the native `svtts.exe`, byte for byte:

```sh
node wasm/test/browser_test.mjs     # the API and the demo page in headless Edge, ~15 s
node wasm/test/api_test.mjs         # svtts-core.js in Node.js, ~25 s
sh wasm/compare.sh                  # the CLI build, ~6 min (compare.sh quick: ~40 s)
```

(`node` is the SDK's: `c:\emsdk\node\24.19.0_64bit\node.exe`.)

* **browser_test.mjs** computes the expected PCM (SHA-256) and phonemes with
  `svtts.exe`, serves them with `serve.mjs`, and opens `web/test.html` in
  headless Edge. The page checks 129 syntheses of corpus lines (several voices)
  through the worker, translates 60 lines, checks error reporting, that
  `speak()` plays to the end, that `stop()` ends a long text within 200 ms
  and the engine works afterwards, word events (all, in order, timed within
  150 ms of their audio: under 20 ms measured; none after `stop()`), and then
  drives the demo page through its controls (voices, presets, Show phonemes,
  Speak with the highlighted reading view, Stop, a bad value). It posts the
  outcome back. `--show` runs a visible window, `--browser` picks another
  browser, `--native` another `svtts.exe`. Result with Edge 147: 204 checks, all passed.
* **api_test.mjs**: every line of the English and phoneme corpora with six
  and two voice settings, and every line of `tran_edge.txt`, with and
  without word events (the same audio both ways, every word once and in
  order); the translator corpus, word positions with non-Latin-1 text, last
  words without phonemes, spelled words, the WAV writer, trim, a fresh voice
  per personality, errors: 2289 checks, all passed.
* **compare.sh** runs `build\svtts_cli.js` and `svtts.exe` with the same
  arguments and compares the WAV, output, messages and exit code: 1248
  checks, all passed (Emscripten 7.0.1). `NATIVE` and `NODE` override the two
  programs. To see that it catches differences, give it a native tool that
  changes something, e.g. a wrapper that appends `-rate 101` to the
  arguments: every PCM check then fails.
