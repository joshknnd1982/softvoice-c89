# SVTTS — SoftVoice text-to-speech, reimplemented in portable C89

This is a clean reimplementation of the two Windows 3.x DLLs of the SoftVoice
speech engine (SoftVoice Inc., Joseph Katz / Mark Barton, 1993-95, the
lineage of the Amiga `narrator.device` / `translator.library`):

| original      | what it does                         | here |
|---------------|--------------------------------------|------|
| `SVTRAN.DLL`  | English text → phoneme string        | `src/sv_tran.c` |
| `SVTTS.DLL`   | phoneme string → 11025 Hz 8-bit PCM  | `src/sv_*.c` |

Both parts are **bit-exact**: for the same input and voice settings the
reimplementation writes the same phoneme bytes and the same PCM samples as the
original DLLs (verified by running the DLLs in an x86 emulator; see
*Verification* below).

The code is strict ISO C89 (`-std=c89 -pedantic -Wall -Wextra` clean), needs
only the standard library, makes no assumption about byte order, and computes
all 16-bit fixed-point arithmetic of the original through explicit wrap
helpers, so it gives the same output on any host where `long` has at least 32
bits.

## Building

```sh
make            # builds libsvtts.a and the svtts command line tool
make tests      # also the stage-dump / translator test drivers
```

On Windows with MinGW-w64, `build_cli_mingw.bat` builds a static `svtts.exe`
(32-bit) and `x64\svtts.exe` (64-bit); it needs both toolchains (set `MINGW32`
and `MINGW64` if they are not in `C:\msys64\mingw32\bin` and
`C:\msys64\mingw64\bin`). `build_cli_mingw.bat clean` removes them.
`build_cli.bat` builds `svtts.exe` with Visual C++ 6; `build_cli.bat x64`,
`ia64` or `all` also build `x64\svtts.exe` / `ia64\svtts.exe` with the
Windows Server 2003 SP1 Platform SDK, as for the SAPI 5 engine below.

Any C89 compiler works; there is no configuration step. On non-Unix systems
simply compile every file in `src/` except `svtts_cli.c` into a library.

### Other original releases

By default the output matches the April 22 1995 DLLs, the most widespread
release and the one this reimplementation was reverse engineered from.
Defining one of these macros for the whole library matches another release
instead (`make clean; make DEFS=-DSV_DEC94`, or `set SVDEFS=-DSV_DEC94` for
the `.bat` builds):

| macro | release | differences from April 1995 |
|---|---|---|
| `SV_DEC94` | SVTTS Dec 29 1994, SVTRAN Dec 28 1994 | generator starts 6 frames earlier (about 50 ms more leading silence per sentence), 3000-byte wave buffers (at least two per sentence), older letter-to-sound rules and dictionary, older error texts |
| `SV_JUL95` | SVTTS Jul 19 1995, SVTRAN Sep 21 1995 | `@w<n>` word-sync markers in phoneme input and `{usync n}` (both silent); synthesis as in April. Translator: about 240 pronunciation updates, a final "?" stays "?" (rising end) instead of becoming ".", new flags (below) |
| `SV_OCT95` | SVTTS Oct 21 1995, SVTRAN Oct 30 1995 (includes `SV_JUL95`) | L/W/Y after a consonant no longer shortened, velar loci before AX/IX/UL, `{f0style natural}` replaces `style1`, newer error texts. Translator: more pronunciation updates (word-initial `/H` written `HH`), the Spanish accented letters are kept, a spell flag, user dictionaries, a negative return value on overflow |

Each variant is bit-exact against its DLL on the phoneme corpora (also with
loud voices that drive the output-clipping table past its end, which reads
DLL-specific data), and the translator against its SVTRAN.DLL. Not
replicated: the SVWARP export (internal to SVTRAN; SVTTS is
`sv_speak_phonemes()`), and the July/October bit encoding of
SvSetSpeakingMode (`sv_set_speaking_mode()` keeps the `SV_SPEAK_*` values).

The translator flags of the original (`sv_text_to_phonemes()`) change with
the release; the macros in `svtts.h` have the right values for the build:

| flag | April / December | September (`SV_JUL95`) | October (`SV_OCT95`) |
|---|---|---|---|
| `SV_TR_STRESS_ALL` stress every unstressed word | 0x01 | 0x02 | 0x02 |
| `SV_TR_SPELL_CHARS` name every character ("ABC!" -> `EY5 BIY5 SIY5 EH1KSKLAXMEY5SHUN POY5NT`, words separated by ", ") | | | 0x04 |
| `SV_TR_WORD_SYNC` `" @w<n> "` before each word, n = its offset in the text | | 0x08 | 0x08 |
| `SV_TR_NO_EMBED` no `{{...}}` pass-through | | 0x10 | 0x10 |
| `SV_TR_QUESTION_PERIOD` "?" becomes "." as before | | 0x40 | 0x40 |

With `SV_OCT95` a voice can have a user dictionary, looked up before the
built-in one by `sv_speak()` and `sv_text_to_phonemes_voice()`:
`sv_load_user_dictionary(v, "words.dic")` / `sv_unload_user_dictionary(v)`
(SvLoadUserDictionary / SvUnloadUserDictionary; errors `SV_ERR_UDICT_OPEN`,
`_EOF`, `_FORMAT`), or `svtts -d words.dic`. The files are SoftVoice's
binary "SVXF" format; `re/tools/mkudict.py words.txt words.dic` makes one
from lines like `softvoice SAO5FTVOYS` (`=NASA NAE5SAX` for a case-sensitive
entry). An entry is used for a whole word or the start of one followed by a
non-letter ("softvoice's").

The tables are generated from the DLLs with
`re/tools/gen_tables.py dll_apr95/Svtts.dll src/sv_tables.c --variants re/tools/variants.json`
and the same for `gen_tran.py dll_apr95/Svtran.dll src/sv_trtab.c`; the DLL paths
are listed in `re/tools/variants.json`, the data-segment tables used (only their
reachable part) in `re/tools/tables.json` and `re/tools/trtables.json`.

## Command line

```sh
./svtts -o hello.wav "Hello world, this is a test."
./svtts -v 1 -rate 180 -o female.wav -f story.txt        # personality 1
./svtts -p -o p.wav "/HEH5LOW WER5LD."                    # phonemes in
./svtts -t "I have 123 apples and \$4.50."                 # translate only
./svtts -l                                                # personalities
```

Options: `-o FILE` (default `out.wav`, `-` = stdout), `-f FILE` (read text,
`-` = stdin), `-p` (input is phonemes), `-t` (print phonemes), `-r` (raw PCM
instead of WAV), `-srate N` (11025 or 8000), `-d FILE` (user dictionary,
`SV_OCT95` builds only), `-l` (list personalities), `-v N` (personality
0..19), the voice parameters `-rate -pitch -gender -glottal -perturb -f0range
-f0style -vfactor -voicing -mode -avbias -ahbias -afbias` (same ranges as the
original API), and `-S N=V` (call the original setter with ordinal N; used by
the tests). `--` ends the options.

Output is mono unsigned 8-bit PCM at 11025 Hz (8000 Hz with `-srate 8000`).

## Windows workbench

`notetalk/` contains **NoteTalk**, a Notepad-style Win32 program (plain C) for
experimenting with the synthesizer: playback with pause and stop, a settings
dialog for every voice parameter, and WAV export. See `notetalk/README.md`.

## NVDA add-on

`nvda/` contains an NVDA synthesizer driver (32- and 64-bit NVDA) with the
engine built as `svtts.dll`; `nvda\build_addon.bat` produces the
`.nvda-addon` package. See `nvda/README.md`.

## WebAssembly

`wasm/` builds the engine with Emscripten (`wasm\build.bat`): a JavaScript
API for web pages (`SvTts`: speak, with word events for highlighting, stop,
synthesize, translate; the engine runs in a worker and the audio streams
through Web Audio), a demo page with a highlighted reading view
(`wasm\serve.bat` serves it on localhost), and the command line tool for
Node.js. Tests in Node.js and headless Edge check that the output is
byte-identical to the native `svtts.exe`. See `wasm/README.md`.

## SAPI engines

`sapi/` holds the Microsoft Speech API engines, which link the synthesizer
statically, and their installer. They are built with Visual C++ 6; the 64-bit
SAPI 5 engines with the AMD64 and IA64 compilers of the Windows Server 2003
SP1 Platform SDK.

```
sapi/
  sapi4/       SAPI 4 engine, svtts4.dll        (sapi\sapi4\build.bat)
  sapi5/       SAPI 5 engine, svtts5.dll and    (sapi\sapi5\build.bat all)
               x64\svtts5.dll, ia64\svtts5.dll (64-bit)
  common/      the voice settings dialog both engines use
  installer/   Inno Setup script for both       (sapi\installer\build.bat)
```

**SAPI 4** (`sapi/sapi4/`): the 20 personalities as SAPI modes; speed, pitch
and volume, bookmarks, word positions and the SAPI control tags, a settings
dialog with a test, and self-registration with `regsvr32`. See
`sapi/sapi4/README.md`.

**SAPI 5** (`sapi/sapi5/`): one voice token per personality; rate, volume,
pitch and pitch range, emphasis, silences, bookmarks, spelling, `<pron>`
phonemes, spoken punctuation, sentence skipping, sentence, word, phoneme and
viseme events, and a per-voice settings dialog (the Speech control panel's
Settings button); for 32-bit and 64-bit programs (the x64 build gives output
identical to 32-bit; the Itanium build is untested). See
`sapi/sapi5/README.md`.

**Settings dialog** (`sapi/common/`): `svdlg.cpp` and its template `svdlg.rc`,
the voice parameters and a test that speaks with them, shared by both engines.

**Installer** (`sapi/installer/`): `svtts.iss` is an Inno Setup 5.4.3 script
that installs and registers both engines (each a selectable component), plus
the 64-bit SAPI 5 engine on x64 or Itanium Windows. Setup runs on Windows 95 /
NT 4.0 and later and warns if a selected engine's SAPI runtime is missing.
`build.bat` builds the DLLs, then `sapi\installer\Output\svtts-sapi-<version>.exe` (needs
`iscc` on the PATH).

## Library API (`src/svtts.h`)

```c
SvVoice *v = sv_open();                 /* SVOPENSPEECH, SV_PERSONALITY_MALE */
sv_set_personality(v, SV_PERSONALITY_OLD_WOMAN);  /* SVSETPERSONALITY */
sv_set_rate(v, 140);                    /* SVSETRATE ... all SVSET* exist */
sv_set_voicing_mode(v, SV_VOICING_BREATHY);  /* named values: SV_GENDER_*,
                      SV_GLOTTAL_*, SV_F0STYLE_*, SV_VOICING_*, SV_SPEAK_* */
sv_get_voice_info(v, SV_VOICE_CURRENT, &vi, sizeof vi);  /* SVGETVOICEINFO; 0..19: a preset */
sv_set_voice_info(v, &vi, sizeof vi);   /* SVSETVOICEINFO */
sv_set_sample_rate(v, SV_SAMPLE_RATE_8K);  /* 8000 Hz instead of 11025 */
sv_get_version_info(&ver);              /* SVGETVERSIONINFO: the replicated release's */
sv_speak(v, "Good morning.", sink, fp); /* text -> speech */
sv_speak_phonemes(v, text, sink, fp, &ph);  /* SVTTS: also returns the phonemes (free(ph)) */
sv_speak_marked(v, text, offs, vals, n, sink, fp);  /* reports vals[i] at word offs[i] */
sv_speak_phonemes_marked(v, text, offs, vals, n, sink, fp, &ph);  /* both: ph keeps the markers */
sv_narrate(v, "GUH4D MOH5RNIHNX.", sink, fp);  /* SVNARRATE */
sv_text_to_phonemes(text, buf, size, 0);/* SVTEXTTOPHON */
ph = sv_translate(v, text, SV_TR_ROBUST, NULL, NULL, 0, &err);  /* malloc'd, grows */
k = sv_strip_trailing_marks(ph, tail, n);  /* before sv_narrate(ph): end markers -> tail[] */
v2 = sv_clone(v);                       /* same settings, for another thread */
sv_close(v);
```

`sink(user, pcm, n)` receives the audio in exactly the buffers the original
queued to the wave device: 8192 bytes at the start of every sentence, then
4096-byte buffers (3000 bytes throughout with `SV_DEC94`), the last one padded
with silence (0x80). Setters return the original error codes (`SV_ERR_RANGE`
= 0x1B62, ...); `sv_error_text()` gives the original messages.

* `sv_get_voice_info` / `sv_set_voice_info` save and restore the 0x6A-byte
  voice block as SVGETVOICEINFO/SVSETVOICEINFO do. The getter also reads any
  personality's preset without changing the voice; the setter validates
  pitch, rate, glottal source, perturbation, F0 range and F0 style through
  their setters; a size other than `SV_VOICEINFO_SIZE` copies the parameters
  but not the name.
* `sv_set_sample_rate()` selects the original synthesizer's 8000 Hz mode,
  which its DLLs contain but never use (formants scaled by 11/8 into the
  11025 Hz tables; the mode's growing F4/F5 is reproduced, see `svtts.h`).
* `sv_get_param` / `sv_set_param` access every parameter generically,
  `SV_PARAM_SAMPLE_RATE` included.
* `sv_abort()` stops a narration running on another thread.
* `sv_set_trim()` drops the silence padding of the wave buffers.
* `sv_set_skip_errors()` skips a sentence with a phoneme or embedded-command
  error instead of stopping.
* `sv_set_mark_callback()` reports `{user n}` position markers by sample;
  `sv_text_to_phonemes_marked()` places them in text without changing the
  pronunciation.
* `sv_set_event_mask()` enables the word and mouth-shape notifications
  (`SV_EV_WORD`, `SV_EV_MOUTH`) the original sent to its notification window.
* Translator flag `SV_TR_ROBUST` avoids the original's endless loop on
  malformed numbers such as "(10000)"; `sv_speak` uses it.
* Translator flag `SV_TR_SPELL` spells the text with the October 1995
  translator's spelling code (`SV_TR_SPELL_CHARS`) in every build: each
  character by name, punctuation included ("3.1" -> "three point one"), with
  a pause after each word; characters >= 0x80 are skipped rather than filling
  the output. `sv_speak` uses it for speaking mode 2 (Spell), which the
  original accepted but ignored.

### Input

*Phonemes* use the Amiga narrator alphabet with stress digits, e.g.
`DHAX KWIH5K BRAW4N FAA5KS.` — vowels such as `IY IH EH AE AA AH AO UH ER AX
IX EY AY OY AW OW UW`, consonants such as `/H CH SH TH DH NX ZH`, digits 1–9
for stress, and `. ? , - ( )` for phrasing. Sentences end at `.` or `?`.
Embedded commands in braces change the voice mid-utterance, e.g.
`{rate 120; pitch 200}`, `{voice female}`, `{f0style sing}{c4}`,
`{vibrato 80; mod 100}`. All the original's command names are supported (57;
58 with `usync` from July 1995), see `src/sv_embed.c`.

*Text* may contain numbers, money (`$4.50`), percentages, phone numbers,
times, dates, years, zip codes and `{{...}}` pass-through embedded commands.

## Source map

| file | original | content |
|------|----------|---------|
| `sv_api.c` | SVOPENSPEECH, SVSET\*, SVNARRATE, 2262, WndProc | API, sentence loop, buffering |
| `sv_parse.c` | 2A88, 7DF6, 5550, 7F80 | phoneme parser, allophone rules, syllables |
| `sv_embed.c` | 31BA | embedded command parser |
| `sv_syl.c` | 894C, 8532.., 2808 | syllable arrays and stress levels |
| `sv_into.c` | A150.. | intonation (phrase contours, accents) |
| `sv_dur.c` | 73E6, CEEA, C06C | durations, tempo, frame allocation |
| `sv_targets.c` | 8A50, 5BBA, B63E | formant / source / noise targets |
| `sv_frames.c` | 387C, 817E | track interpolation, 8 ms frame generator |
| `sv_pitch.c` | 6888, 6D98, 6F96, A038, B4BE, 625E | F0 contour, styles, smoothing, vibrato/jitter |
| `sv_synth.c` | 188A (386 asm) | waveform generator |
| `sv_voice.c` | C1E0, BF1A | personalities, narration init |
| `sv_math.c` | MS C runtime (`__aFlmul`, ...) | 16/32-bit wrapping arithmetic |
| `sv_tran.c` | SVTRAN 084A.. | text-to-phoneme translator |
| `sv_tables.c`, `sv_trtab.c` | data segments | constant tables (generated) |

## How the synthesizer works

1. **Parsing** turns the phoneme string into codes, stresses and flags and
   applies 48 allophone rules (`[R]` after vowels, flapping, glottal stops...).
2. **Prosody**: syllables are found, each phrase gets a declination line,
   accents on stressed syllables and a terminal contour (fall for `.`, rise for
   `?`); durations come from per-phoneme tables scaled by stress, position and
   speaking rate.
3. **Frames**: 17 parameter tracks (F0, F1–F3, B1–B3, AV, AF, AH, AK, K1, Q1,
   tilt, …) are interpolated between phoneme targets with coarticulation
   shapes and quantised into 32-byte frames every 8 ms.
4. **Waveform**: a Klatt-style cascade formant synthesizer in 16-bit fixed
   point. The voice source is one of twelve stored glottal pulses (crossfaded),
   differentiated, passed through a spectral-tilt resonator; aspiration noise
   is added and the signal runs through F5, F1, F3, F4, F2. A parallel
   frication branch (K1/Q1 resonator) is added, and a clipping table produces
   8-bit PCM. Each resonator is computed in the original's difference form
   `y = x + (y1−x)·B/2¹⁴ − (y2−x)·C/2¹⁵` with coefficients ramped per sample.

## How the translator works

Per word: `{{...}}` pass-through, then a ~10 000-entry exception dictionary
(sorted per initial letter), then the number reader (patterns like
`###-####`, `#:##`, `##/##/##`, `####`, money and decimals), then NRL-style
letter-to-sound rules `left[body]right=phonemes` (≈850 rules), and finally
automatic primary stress on the first vowel of unstressed words.

## Verification

`re/` contains the tools used: an NE-format loader and 80386 interpreter
(`re/emu`) that runs the original DLLs with stubbed Windows/MMSYSTEM calls
and records the wave buffers, a disassembler driver and table extractors
(`re/tools`). With the DLLs available the tests in `test/` compare:

* every pipeline stage (records, syllable arrays, frames) against memory
  snapshots of the original (`test/stages.sh`, `cmp*.sh`);
* final PCM for phoneme input (`test/regress_pcm.sh`) and English text end
  to end (`test/regress_api.sh`);
* translator output (`test/tran_cmp.sh`), and with a user dictionary against
  the October 1995 DLL (`test/udict.sh`);
* behaviour with a 32-bit `long` (Windows, 32-bit Unix), simulated under
  UBSan/ASan on a 64-bit host (`test/llp64_check.sh`).

To run them, build the emulator (`make -C re/emu`), `make tests`, and point
`DLLDIR` at the directory holding `Svtts.dll` and `Svtran.dll`:

```sh
DLLDIR=/path/to/dlls test/regress_pcm.sh test/corpus/all.txt 15=4   # ord=value: voice setter
DLLDIR=/path/to/dlls test/regress_8k.sh test/corpus/all.txt 15=4    # same at 8000 Hz (patched DLL copy)
DLLDIR=/path/to/dlls test/regress_api.sh test/corpus/english.txt
DLLDIR=/path/to/dlls test/tran_cmp.sh test/corpus/tran_big.txt
```

`test/variants.sh` runs all of these for every build configuration (April,
`SV_DEC94`, `SV_JUL95`, `SV_OCT95`) against that release's DLLs (default
directories `dll_apr95/`, `dll_dec94/`, `dll_jul95/`, `dll_oct95/`; override
with `DLL_APR` etc.). It builds each configuration into `$WORK` (default
`/tmp/svtts_variants`) and compares the PCM of all phoneme corpora with all
20 personalities, the same corpora at 8000 Hz against a DLL copy whose
narration init is patched to 8000 Hz, English text end to end, and the
translator with every flag of that release (October: also with a user
dictionary, `test/udict.sh`). It exits with status 1 if anything differs
beyond the known differences below. It also sets the
emulator's `WPORD` variable, the NarratorWndProc ordinal, which moved between
releases (27 / 28 / 30).

```sh
make -C re/emu
test/variants.sh            # or e.g. test/variants.sh oct
```

`re/RE_NOTES.md` has the working notes (structure layouts, addresses).

Results at release: PCM identical for the phoneme corpora with all 20
personalities, every parameter at its limits, 30 random parameter
combinations and 42 embedded-command cases; text-to-speech identical end to
end on about 500 varied sentences; translator identical on 6 964 lines (dictionary
words, synthetic rule words, numbers in every format, punctuation, high-bit
characters, overflow of small output buffers), except the three lines noted
below.

## Known differences

All are cases where the original reads memory it does not own; the results
there depend on the state of the Windows heap, so no implementation can match
them in general.

* Translator: rule contexts that look past the end of the text (for example
  `the` as the very last word) see zero bytes here; the original sees whatever
  follows its heap block.
* Synthesizer: a phrase without a terminating punctuation makes the original
  scan beyond its phoneme array; here the scan stops at the end of the array.
  A phoneme stress of `0` or a stressed `RX`/`LX` sends one of the original's
  loops through the data segment; here it is bounded (`test/corpus/orig_bug.txt`).
* Very loud signals overrun the 8-bit clipping table into neighbouring data,
  part of which the original fills at run time (a window handle and
  `timeGetTime()`); fixed reference values are used (`sv_api.c`).
* Where the original would hang (unknown pattern characters in the
  dictionary, a zero-length user dictionary record), the code continues.
* Two embedded commands make every original DLL divide by zero and fault
  (#DE, which takes down the host process). Here they behave like their
  nearest working value; all other values are unchanged:
  * `{rate n}` stores n / 2 in a byte, so rates whose half is a nonzero
    multiple of 256 (`{rate 512}`, `{rate 513}`, `{rate 1024}`,
    `{rate 511%}` ...) wrap to 0, which the generator divides by. Here 0 is
    read as 256, i.e. the speed of `{rate 512}` (`sv_synth.c`).
  * `{modramp 0}` (or `0%`) divides by the ramp length at the command and,
    because it stays set for the narration, at the start of every later
    sentence. Here 0 means no ramp: the modulation depth reaches its target
    in one frame (`sv_pitch.c`).

  The API setters can't reach either case (`sv_set_rate` allows 20..500;
  there is no modramp setter), only embedded commands in the text can.
* September/October translator with `SV_TR_WORD_SYNC`: when the `@w` marker
  of the very first word does not fit (an output buffer of 6 bytes or less)
  the original returns and writes through uninitialised stack variables;
  here the output is empty and the return value 1 (September) or -1.
* October user dictionaries: a failed load leaves the original with a
  half-filled dictionary that later lookups read through a null pointer;
  here nothing is loaded. A character >= 0x80 just before a word makes the
  original read its class from outside the data segment; here it counts as
  a non-letter.

Bugs that do not depend on heap contents are reproduced deliberately (stale
stack variables in the noise targets, table over-reads, zero-padded date
numbers such as "twenty zero").

## Sona Linux and NixOS

SoftVoice speaks on [Sona Linux](https://www.sonalinux.com) and NixOS (64-bit PCs) through Speech Dispatcher, so Linda, Orca and Fenrir can use it.

1. From the release named "Sona Linux and NixOS" on the [releases page](https://github.com/joshknnd1982/softvoice-c89/releases), download `softvoice-speechd-1.0.0-x86_64-linux.nix-closure.xz` and `softvoice-speechd-1.0.0-x86_64-linux.store-path.txt`.
2. In a terminal, in the folder with both files:

   ```sh
   xz -dc softvoice-speechd-1.0.0-x86_64-linux.nix-closure.xz | sudo nix-store --import
   nix profile add $(cat softvoice-speechd-1.0.0-x86_64-linux.store-path.txt)
   softvoice-voice-setup
   ```

   Instead of the last command you can use the new menu entry, "Set up the SoftVoice voice".

3. Choose the voice in Sona Manager, Speech, or try it: `spd-say -o softvoice hello`

`softvoice-voice-setup --remove` takes the voice out again.

Fenrir, the screen reader of the text consoles, runs as root and has a Speech Dispatcher of its own. `softvoice-voice-setup --console` adds the voice there too; it asks for your password. On NixOS, [nixos-module.nix](nixos-module.nix) adds the voice for everybody on the computer.

Rate, pitch, volume, voice and language are set in the screen reader. The engine's own settings have a command, and a change is heard in the next words spoken:

```sh
softvoice-settings                 # lists them, and what they are now
softvoice-settings EndPause 100   # changes one
softvoice-settings --help          # says the rest
```

To build it yourself instead, in this folder: `nix-build -E 'with import <nixpkgs> { config.allowUnfree = true; }; callPackage ./package.nix { }'`

## Legal

The rule dictionary and numeric tables in `sv_tables.c` / `sv_trtab.c` are
extracted from the original DLLs; the code is a new implementation written
from analysis of the binaries. Check the licensing situation of the original
SoftVoice data before redistributing.

## License

The code is free software under the [MIT License](LICENSE). The voice data built into it comes from the original program and is not covered by that license; [NOTICE](NOTICE) says more.
