# SoftVoice add-on for NVDA

An NVDA synthesizer driver for the reimplemented SoftVoice engine.

```
nvda/
  build_addon.bat            builds both DLLs and softvoice-<version>.nvda-addon
  dll/svttsdll.h             flat C (cdecl) interface of the engine: constants, types,
                             PFN_* typedefs for GetProcAddress/dlsym, SVD_FUNCTIONS list
  dll/svttsdll.c             its implementation, built as svtts.dll
  addon/manifest.ini
  addon/doc/en/readme.html   user documentation shown by the add-on store/manager
  addon/synthDrivers/softvoice/__init__.py     the driver
  addon/synthDrivers/softvoice/lib/x86|x64/    svtts.dll, created by the build
  test/                      Linux test harness with stand-in NVDA modules
```

## Building

Install both MinGW-w64 toolchains. With MSYS2, open the MSYS2 shell and run
`pacman -S mingw-w64-i686-gcc mingw-w64-x86_64-gcc`. Then, from a normal
command prompt:

```bat
cd nvda
build_addon.bat
```

If your toolchains are not in `C:\msys64\mingw32\bin` and `C:\msys64\mingw64\bin`,
set `MINGW32` / `MINGW64` first. The DLLs are linked statically, so they don't
need any MinGW runtime DLLs. Packaging uses the `tar.exe` that comes with
Windows 10 and later.

## Compatibility

* 32-bit NVDA 2023.1 – 2025.3 (Python 3.7/3.11) loads `lib\x86\svtts.dll`.
* 64-bit NVDA 2026.1 and later (Python 3.13) loads `lib\x64\svtts.dll`.

The driver picks the DLL by pointer size. It is written for Python 3.7
syntax and uses only long-standing NVDA APIs (`nvwave.WavePlayer`,
`synthDriverHandler` notifications, `autoSettingsUtils` settings).

## Behaviour

* **Audio** goes through `nvwave.WavePlayer` (16-bit mono, 11025 Hz) to the
  output device NVDA is configured for. Volume scaling is done in the DLL.
* **Utterances**: all text of one `speak()` call is spoken as a single
  utterance. For example, NVDA's separate strings "Start" and "button" are joined
  and get one intonation contour. A new utterance starts only where it has to:
  at a pitch, rate or volume change (e.g. capital-letter pitch) or a break.
* **Indexing / say all**: the translator puts a `{user n}` marker before the
  word following each index, without changing pronunciation or audio (the
  tests check this). The DLL splits the audio at the marker's sample and the
  driver attaches `synthIndexReached` (`onDone`) to the block before it, so it
  fires when playback gets there. Indexes at the end of the text fire after
  the last sample. `synthDoneSpeaking` follows `player.idle()`.
* **Embedded commands** (setting, off by default): when on, text may contain
  engine commands in the translator's `{{...}}` form, e.g. `{{rate 120}}`,
  `{{voice female}}`, `{{f0style sing}}{{c4}}`, lasting until the end of the
  utterance. When off, braces become parentheses, so web pages and documents
  cannot control the voice. A sentence with an invalid command is skipped (debug warning) and the rest is still spoken; indexes inside it
  are still reported. Index markers use values 20000 and up, so a user's
  `{{user n}}` doesn't trigger index notifications.
* **Shorten pauses** (setting, off by default): every utterance starts with
  `{{comma 60; dash 40; period 60}}` (engine defaults 200, 96 and 140 ms,
  before rate scaling). Indexing is unaffected. With embedded commands
  allowed, a later `{{comma n}}`, `{{dash n}}` or `{{period n}}` still wins.
* **Robust translation**: on some malformed numbers such as "(10000)" the
  original translator loops until its buffer is full, losing the rest of the
  text. The engine speaks in the translator's robust mode, which skips the
  offending character.
* **Cancel** aborts the engine (`svd_abort`), drops queued utterances and stops
  the player. **Pause** pauses the player.
* **Commands**: Index, CharacterMode (spoken in the engine's Spell speaking mode),
  Break (silence), Pitch, Rate and Volume (for capital-letter pitch and similar).
* **Latency**: the original engine padded the last 4 KB buffer of every
  sentence with silence. The DLL drops this padding and any leading silence
  (`SVD_TRIM`).
* **Text**: Unicode is reduced to the Latin-1 the translator reads: curly
  quotes and dashes become ASCII and accented letters lose their accents.
* **Threading**: speech runs on a worker thread using a private copy of the
  voice (`svd_clone`), so settings can change while speaking.

## Settings

| NVDA setting | Engine parameter | Mapping |
|---|---|---|
| Voice | personality 0–19 | loads all parameters of that voice |
| Rate | words/minute | 40 + 4.6 × value |
| Pitch | Hz | 30 × 20^(value/100) |
| Inflection | pitch range % | 3 × value |
| Volume | output gain | |
| Vocal tract | gender | Male / Female / Child / Big male |
| Glottal source | glottal | 9 waveforms |
| Voicing | voicing mode | Normal / Breathy / Whispered |
| Intonation contour | F0 style | Normal 1 / Normal 2 / Monotone / Sung / Random |
| Speaking mode | mode | Natural / Word at a time |
| Pitch perturbation | perturbation | 5 × value |
| Vowel length | vowel factor % | 10 + 4.9 × value |
| Voicing / Aspiration / Frication level | AV / AH / AF bias | value − 50 |
| Allow embedded commands | — | checkbox, off by default |
| Shorten pauses | comma / dash / period pause | checkbox, off by default: 60 / 40 / 60 instead of 200 / 96 / 140 |

All settings appear in the Voice settings panel and the synth settings ring.

## Testing without Windows

`test/run.sh` (Linux, gcc and python3) builds the engine as a shared library
and runs the driver against minimal stand-ins for NVDA's modules. It checks
that a say-all sequence or "Start" + "button" is one utterance with audio
identical to the engine speaking the joined text, index order and timing,
malformed numbers, cancel/restart, the commands, embedded commands, shorten
pauses, settings round trips, and 300 random speak/cancel/voice changes
(`stress.py`). It cannot check the real NVDA GUI or audio stack.
