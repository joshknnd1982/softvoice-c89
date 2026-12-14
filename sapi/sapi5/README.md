# SVTTS SAPI 5 engine

`svtts5.dll` is a Microsoft Speech API 5 text-to-speech engine built on the
SVTTS synthesizer (`../../src`, linked statically). Each of the 20 SoftVoice
personalities is its own SAPI 5 voice, usable from any SAPI 5 application
(NVDA's SAPI 5 driver, Balabolka, the Speech control panel, `SAPI.SpVoice`
scripts, ...).

```
sapi/sapi5/
  build.bat        builds svtts5.dll (32-bit, Visual C++ 6), x64\svtts5.dll and
                   ia64\svtts5.dll (Platform SDK)
  svsapi5.h        shared declarations
  dllmain.cpp      DLL entry points, class factory, registration of the voice tokens
  engine.cpp       the engine object: ISpTTSEngine, ISpObjectWithToken
  settings.cpp     per-user voice settings and their dialog (ISpTokenUI)
  synth.cpp        text fragments -> segments -> synthesis, audio and events
  phones.cpp       SAPI phone IDs <-> SoftVoice phonemes, visemes
  voices.cpp       the 20 personalities
  guids.cpp, svtts5.def, svtts5.rc
  sapi.h, sapiddk.h, sperror.h   SAPI 5.1 headers from the Microsoft Speech SDK 5.1
  test/            sapi5test (32-bit, x64, Itanium), cmp64.sh, hkcu.bat
  ../common/       the settings dialog, shared with the SAPI 4 engine
```

## Building

The 32-bit engine is built with Visual C++ 6 in `c:\vc6` (or set `VC6`), the
64-bit ones with the AMD64 and IA64 compilers (14.00) of the Windows Server
2003 SP1 Platform SDK in `%VC6%\Microsoft Platform SDK` (or set `MSSDK`).
Neither the Speech SDK nor `sapi.lib` is needed: the headers are included
here, the GUIDs the engine uses are defined in `guids.cpp`, and the link
ignores the `sapi.lib` that `sapi.h` asks for.

```bat
cd sapi\sapi5
build.bat            & rem  -> svtts5.dll       32-bit
build.bat x64        & rem  -> x64\svtts5.dll   64-bit
build.bat ia64       & rem  -> ia64\svtts5.dll  64-bit Itanium
build.bat all        & rem  all three          (build.bat clean removes them)
```

`build.bat x64`/`ia64` set up the SDK environment themselves (as its
`SetEnv.Cmd /X64` and `/SRV64` would), so they run from any command prompt.
`set SVDEFS=-DSV_OCT95` (or `-DSV_DEC94`, `-DSV_JUL95`) builds for another
original release. All three DLLs come from the same sources; the 32-bit and
x64 ones give identical output (see Testing; the Itanium one is untested).
All use the static C runtime and import only KERNEL32, USER32, ADVAPI32,
OLE32, WINMM and COMCTL32.

## Installing

The installer (`../installer`) installs and registers both engines. By hand,
from an **elevated** command prompt:

```bat
regsvr32 svtts5.dll          & rem  for 32-bit programs
regsvr32 x64\svtts5.dll      & rem  for 64-bit programs (x64 Windows)
regsvr32 ia64\svtts5.dll     & rem  for 64-bit programs (Itanium Windows)
regsvr32 /u svtts5.dll       & rem  unregister (likewise the 64-bit DLLs)
```

`DllRegisterServer` writes two in-process COM classes (threading model Both),
the engine (`HKCR\CLSID\{FF529B01-2F30-4F27-BD90-F2B8F28265AD}`) and its
settings dialog (`{322458CC-7E13-4A79-9C63-6D268FC9B8C2}`), and one voice
token per personality under `HKLM\SOFTWARE\Microsoft\Speech\Voices\Tokens`,
each with `UI\EngineProperties` naming the dialog. The 32-bit DLL registers
in the 32-bit registry view (WOW6432Node) and the 64-bit DLL in the 64-bit
view; both use the same CLSIDs, token names and per-user settings
(`HKCU\Software\SVTTS\SAPI5`), so they are the same voices to every program.
Without administrator rights the HKLM write fails; `DllRegisterServer` then
removes what it wrote and returns `E_ACCESSDENIED`. Unregistering removes
every voice token whose CLSID is this engine's.

## Voices

| Token key | Name | Gender | Age | | Token key | Name | Gender | Age |
|---|---|---|---|---|---|---|---|---|
| `SVTTS_Male` | Male | Male | Adult | | `SVTTS_Martian` | Martian | Neutral | Adult |
| `SVTTS_Female` | Female | Female | Adult | | `SVTTS_Colossus` | Colossus | Male | Adult |
| `SVTTS_LargeMale` | Large Male | Male | Adult | | `SVTTS_FastFred` | Fast Fred | Male | Adult |
| `SVTTS_Child` | Child | Neutral | Child | | `SVTTS_OldWoman` | Old Woman | Female | Senior |
| `SVTTS_GiantMale` | Giant Male | Male | Adult | | `SVTTS_Munchkin` | Munchkin | Neutral | Child |
| `SVTTS_MellowFemale` | Mellow Female | Female | Adult | | `SVTTS_Troll` | Troll | Male | Adult |
| `SVTTS_MellowMale` | Mellow Male | Male | Adult | | `SVTTS_Nerd` | Nerd | Male | Adult |
| `SVTTS_CrispMale` | Crisp Male | Male | Adult | | `SVTTS_Milktoast` | Milktoast | Male | Adult |
| `SVTTS_TheFly` | The Fly | Neutral | Adult | | `SVTTS_Tipsy` | Tipsy | Male | Adult |
| `SVTTS_Robotoid` | Robotoid | Neutral | Adult | | `SVTTS_ChoirBoy` | Choir Boy | Male | Child |

Every token also has `Language=409` and `Vendor=SVTTS` attributes, so
`<voice required="Gender=Female;Age=Senior">` and
`ISpObjectTokenCategory::EnumTokens` queries work, and a `Personality` DWORD
(0..19) that selects the personality. Audio is 11025 Hz 16-bit mono; SAPI
converts it as needed.

## Voice settings

Each voice has a settings dialog: the **Settings...** button of the Speech
control panel, or `ISpObjectToken::DisplayUI` with `SPDUI_EngineProperties`.
It is the SAPI 4 engine's dialog (`../common/svdlg.cpp`) with the voice
fixed: rate (words per minute), pitch (Hz), pitch range (%), volume (%),
contour, voicing, pause after every word, spelling, voice quality (vowel
length, pitch perturbation, vocal tract, glottal source, voicing, aspiration
and frication biases), Defaults (the personality's preset), and a Test box
that speaks a line with the settings shown, before they are applied. Apply
and OK save them.

The settings are the voice's base for the current user in every program;
SAPI's rate, volume and pitch (`SetRate`, `SetVolume`, XML tags) adjust them
as described below. They are stored as DWORDs under
`HKCU\Software\SVTTS\SAPI5\Voices\SVTTS_<name>`: `Rate`, `Pitch`,
`PitchRange`, `Contour`, `Voicing`, `Volume`, `WordMode`, `Spell`,
`VowelLength`, `Perturbation`, `VocalTract`, `GlottalSource`, and the signed
`VoicingBias`, `AspirationBias`, `FricationBias`. Only values that differ
from the preset are kept, and the key is removed when none do. `Speak` reads
them on every call, so a change applies from the next thing spoken.

## What is supported

| SAPI 5 | Effect |
|---|---|
| `ISpVoice::SetRate`, `<rate>` | −10..10 (the two are added): ×3^(rate/10) of the voice's rate, i.e. ⅓ to 3×. `SetRate` while speaking takes effect at the next sentence |
| `ISpVoice::SetVolume`, `<volume>` | 0..100, multiplied with each other and the voice's volume; `SetVolume` while speaking takes effect with the next block of audio |
| `<pitch middle/absmiddle>` | ×2^(n/20) of the voice's pitch: −10..10 is ±half an octave; values up to ±100 are accepted (NVDA sends −25..25), with the result kept within 10..2000 Hz |
| `<pitch range/absrange>` | −10..10: pitch range × (10+n)/10, so −10 is monotone and +10 double |
| `<emph>` | 50 % wider pitch range at 90 % rate; phoneme events carry `SPVFEATURE_EMPHASIS` |
| `<silence msec>` | exact silence |
| `<bookmark mark>` | `SPEI_TTS_BOOKMARK` when the audio reaches the next word (string in lParam, its number in wParam) |
| `<spell>` | every character read by name ("3.1" -> "three point one"), as the October 1995 translator's spell flag does |
| `<pron sym>` | SAPI's American English phones mapped to SoftVoice phonemes; stress `1`/`2` becomes 5/3, and a word with no stress mark gets primary stress on its first vowel |
| `SPF_NLP_SPEAK_PUNC` | punctuation is read out ("comma", "period", ...), except periods, hyphens and apostrophes inside words and numbers |
| `ISpVoice::Skip("Sentence", n)` | forward, backward, 0 (restart the sentence); `CompleteSkip` reports how many were skipped (clamped to the text) |
| `ISpVoice::Pause/Resume`, purge | done by SAPI; the engine checks `SPVES_ABORT` every 2048 samples |
| Events | `SPEI_SENTENCE_BOUNDARY`, `SPEI_WORD_BOUNDARY` (position and length in the original text, without surrounding punctuation), `SPEI_TTS_BOOKMARK`, and, if the application asks, `SPEI_PHONEME` (SAPI phone ID, duration, next phone, stress) and `SPEI_VISEME` |

Unicode text is reduced to the Latin-1 the translator reads (curly quotes
and dashes become ASCII, accented letters lose their accents). Braces are
read as parentheses, so text cannot inject SoftVoice embedded commands.

Not supported: SAPI lexicons (`ISpLexicon` words are not looked up),
`<context>`, `<partofsp>`, `<lang>` (American English only) and
engine-specific XML tags (ignored).

## How it works

SAPI parses the XML and calls `ISpTTSEngine::Speak` on its own thread with a
list of text fragments, each with its rate, volume, pitch, emphasis and
action. The engine groups them into segments, starting a new one where rate,
pitch, range, emphasis, spelling or `<pron>` changes; sentence and word
starts, bookmarks, silences and volume changes are events at text positions
within a segment. Each segment is translated in one piece with
`sv_translate()`, which puts a `{user n}` marker before the word at each
event's position without changing the pronunciation. If the application
wants phoneme or viseme events, a marker also goes before every phoneme
(except an `R` the synthesizer merges into the preceding vowel, where a
marker would change the sound). The phonemes are narrated sentence by
sentence; the synthesizer reports each marker's sample position, and the
audio, converted to 16-bit with the volume applied, is split there so each
event is queued with `AddEvents` exactly between the samples before and
after it. A phoneme's duration is the distance to the next marker, so audio
after the last known marker is held back until the next one arrives.

`ISpVoice::Skip` restarts the pass over the segments and drops audio and
events up to the target sentence (earlier segments are not synthesized).

The samples are identical to the SVTTS command-line tool's output, minus the
silence the original padded each sentence with, and phoneme markers do not
change the audio (the test corpus, `../../test/corpus`, is bit-identical with
and without them).

## Testing

`test\build.bat` builds `sapi5test.exe`; `build.bat x64` builds
`sapi5test64.exe` (loading `..\x64\svtts5.dll`), `build.bat ia64`
`sapi5testia64.exe` (untested, no Itanium machine), `build.bat all` all
three. Each builds the matching engine DLL first if it is missing.

```bat
cd test
build.bat
sapi5test                               & rem  tagged demo through the DLL directly -> sapi5test.wav
sapi5test -voice 13 -o hi.wav "Hello there."
sapi5test -phones "Hi you."             & rem  phoneme and viseme events
sapi5test -skip 20000 1 -f text.txt     & rem  at output byte 20000, skip a sentence (also -abort, -rate, -volume)
sapi5test -phoneids                     & rem  phone table against SAPI's own phone converter
sapi5test -dlg -voice 13 "Hello."       & rem  the voice's settings dialog (ISpTokenUI), then speak
sapi5test -sapi -o out.wav "<rate speed='5'>Hi</rate>"   & rem  through ISpVoice (registered voices)
sapi5test -play "Hello."                & rem  through ISpVoice to the speakers
sh cmp64.sh                             & rem  64-bit against 32-bit
```

Direct mode loads `..\svtts5.dll` (or `-dll path`) without registration and
calls `Speak` with its own engine site and a small parser for the XML tags
above; `-sapi` goes through `ISpVoice`, so SAPI's XML parser, format
converter and event queue are used. The full option list is at the top of
`sapi5test.cpp`.

`cmp64.sh` (Git Bash, after `build.bat all`) runs `sapi5test` and
`sapi5test64` with the same arguments and compares the WAV and the printed
events: the XML demo with each voice with and without phoneme events, spoken
punctuation, rate/volume changes, skips forward and back, an abort, base rate
and volume, and every line of the English, extra, original-bug and
translator-edge corpora as plain text (the English lines also with voice 13
and phoneme events): 553 runs, all identical.

For `-sapi` without administrator rights, `hkcu.bat add` registers the DLL
and the Male and Old Woman voices for the current user only (`hkcu.bat add
x64` also registers `x64\svtts5.dll` for 64-bit programs); `hkcu.bat del`
removes them. SAPI does not list per-user voices, but `sapi5test` opens them
by token ID; `-hkcu` uses them even when the voices are also registered for
the machine.
