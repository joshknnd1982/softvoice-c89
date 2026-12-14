// svwasm_lib.js - JavaScript functions the C code calls (emcc --js-library).
addToLibrary({
  // pcm is a view into wasm memory, valid only during the call
  svw_js_pcm: function (id, pcm, n) {
    if (Module['onPcm']) Module['onPcm'](id, HEAPU8.subarray(pcm, pcm + n));
  },
  // called before the PCM block containing sample
  svw_js_mark: function (id, value, sample) {
    if (Module['onMark']) Module['onMark'](id, value, sample);
  }
});
