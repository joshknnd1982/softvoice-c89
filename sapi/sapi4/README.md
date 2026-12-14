# SVTTS SAPI 4 engine

`svtts4.dll` is a Microsoft Speech API 4 text-to-speech engine built on the
SVTTS synthesizer (`../../src`, linked statically). Any SAPI 4 application
(Microsoft Agent, Speakonia, TextAloud, old screen readers, the SDK samples,
...) can use it like any other SAPI 4 voice.

```
sapi/sapi4/
  build.bat        builds svtts4.dll with Visual C++ 6
  svsapi.h         shared declarations
  dllmain.cpp      DLL entry points, class factory, mode enumerator, registration
  voices.cpp       the 20 personalities as SAPI modes
  mode.cpp         the selected mode: ITTSCentral, ITTSAttributes, IAttributes, ITTSDialogs
  synth.cpp        control tags, text preparation, synthesis worker thread
  dialog.cpp       ITTSDialogs::GeneralDlg on the shared settings dialog
  guids.cpp, svtts4.def, svtts4.rc
  speech.h         SAPI 4 header from the Microsoft Speech SDK 4.0
  test/            sapi4test.exe: drives the DLL without registering it
  ../common/       the settings dialog, shared with the SAPI 5 engine
```

## Building

Visual C++ 6 in `c:\vc6` (or set `VC6`). `speech.h` is included here, so
the Speech SDK is not needed:

```bat
cd sapi\sapi4
build.bat            & rem  -> svtts4.dll   (build.bat clean removes it)
```

`set SVDEFS=-DSV_OCT95` (or `-DSV_DEC94`, `-DSV_JUL95`) builds for another
original release. The DLL uses the static C runtime and imports only
KERNEL32, USER32, ADVAPI32, OLE32, WINMM and COMCTL32, so it needs nothing
besides the SAPI 4 runtime.

## Installing

The installer (`../installer`) installs and registers it. By hand, from an
**elevated** command prompt:

```bat
regsvr32 svtts4.dll          & rem  register
regsvr32 /u svtts4.dll       & rem  unregister
```

`DllRegisterServer` writes the COM class
(`HKCR\CLSID\{DD970609-136A-494A-9531-51A1E0D5F047}`, apartment-threaded
in-process server) and the SAPI engine entry, a value `SVTTS` holding the
CLSID under `HKLM\SOFTWARE\Voice\TextToSpeech\Engine`. The DLL is 32-bit,
so on 64-bit Windows these land in the 32-bit registry view (WOW6432Node)
that SAPI 4 applications read. Without administrator rights the HKLM write
fails; `DllRegisterServer` then removes what it wrote and returns
`E_ACCESSDENIED`.

## Modes

One mode per SoftVoice personality, named after it, with mode ID
`{CD147DEE-1790-4E48-9C9D-16E82E2800nn}` (`nn` = 00..13 hex):

| # | Speaker | Gender | Age | | # | Speaker | Gender | Age |
|---|---|---|---|---|---|---|---|---|
| 0 | Male | male | adult | | 10 | Martian | neutral | adult |
| 1 | Female | female | adult | | 11 | Colossus | male | adult |
| 2 | Large Male | male | adult | | 12 | Fast Fred | male | adult |
| 3 | Child | neutral | child | | 13 | Old Woman | female | elderly |
| 4 | Giant Male | male | adult | | 14 | Munchkin | neutral | child |
| 5 | Mellow Female | female | adult | | 15 | Troll | male | adult |
| 6 | Mellow Male | male | adult | | 16 | Nerd | male | adult |
| 7 | Crisp Male | male | adult | | 17 | Milktoast | male | adult |
| 8 | The Fly | neutral | adult | | 18 | Tipsy | male | adult |
| 9 | Robotoid | neutral | adult | | 19 | Choir Boy | male | child |

Language: English (US). Features: any word, volume, speed, pitch, tagged
text, word position, PC optimized, SAPI 4. Audio: 11025 Hz 16-bit mono
(8-bit if the audio destination refuses 16-bit).

## Interfaces

* **ITTSEnumW/A**: the 20 modes; `Select` creates the mode on any SAPI audio
  destination (speakers, `CLSID_AudioDestFile`, ...).
* **ITTSCentralW/A**: `TextData` (plain or tagged, ANSI or Unicode, or
  SoftVoice phonemes with `CHARSET_ENGINEPHONETIC`), `Inject`, `AudioPause`,
  `AudioResume`, `AudioReset`, `PosnGet`, `ToFileTime`, `ModeGet`,
  `Register`/`UnRegister` (ITTSNotifySink and ITTSNotifySink2, W or A), and
  `Phoneme` (text to SoftVoice phonemes, `CHARSET_ENGINEPHONETIC`).
* **ITTSBufNotifySink**: `TextDataStarted`, `TextDataDone` (with
  `TTSBNS_ABORTED` after `AudioReset`), `BookMark` and `WordPosition`, timed
  to the audio through the destination's bookmarks. Word offsets are byte
  offsets into the application's buffer (ANSI bytes for the A interface,
  2 × character index for Unicode).
* **ITTSNotifySink**: `AttribChanged`, `AudioStart`, `AudioStop`.
* **ITTSAttributesW/A**: pitch in Hz (10–2000), speed in words per minute
  (20–500), volume (low word left, high word right; the louder is used),
  real time (stored only).
* **IAttributesW/A** (DWORD values): `TTSATTR_PITCH`, `SPEED`, `VOLUME`,
  `REALTIME`, their `DEFAULT`/`MIN`/`MAX`, `PITCHRELATIVE` and
  `SPEEDRELATIVE` (0x10000 = the voice's default) with min/max,
  `PITCHRANGE` (+ default/min/max/relative), `VOLUMEDEFAULT`,
  `THREADPRIORITY` (of the synthesis thread), `SINKFLAGS` (stored only).
* **ITTSDialogsW/A**: `GeneralDlg` is the settings dialog shared with the
  SAPI 5 engine: voice (choosing one loads its preset but keeps volume,
  pause and spelling), rate, pitch, pitch range, volume, contour, voicing,
  pause after every word, spelling, voice quality (vowel length, pitch
  perturbation, vocal tract, glottal source, voicing, aspiration and
  frication biases), Defaults (the mode's own preset), and a Test box that
  speaks a line with the settings shown, before they are applied. Apply and
  OK act like the attributes (from the next sentence, with `AttribChanged`
  for pitch, speed and volume); the settings last as long as the mode and are
  not saved. `AboutDlg` and `LexiconDlg` are message boxes; `TranslateDlg`
  is not supported.

Speed, pitch and volume set through the attributes take effect at the next
sentence synthesized (synthesis runs up to one second ahead of playback).

## Control tags

Tags are recognised when `TextData` gets `TTSDATAFLAG_TAGGED`, and in
`Inject`, where the voice-changing tags and `\Vol\` change the settings at
once (heard from the next sentence) and `\Mrk\` adds a bookmark ahead of the
audio not yet handed to the destination; other tags are ignored there.
Names are case-insensitive; `\\` is a literal backslash; an unclosed tag at
the end is ignored. Tag settings persist across `TextData` calls until
`\Rst\` or `\Vce\`.

| Tag | Effect |
|---|---|
| `\Mrk=n\` | bookmark `n` (`ITTSBufNotifySink::BookMark`) when the audio reaches the next word; `0` is not reported |
| `\Pau=ms\` | silence of exactly `ms` milliseconds (not rate-scaled) |
| `\Spd=wpm\`, `\RSpd=%\` | speed in words per minute / percent of the voice's default |
| `\Pit=Hz\`, `\RPit=%\` | base pitch in Hz / percent of the voice's default |
| `\Vol=n\` | volume 0–65535 (or a left/right DWORD), from that word on |
| `\Pra=Hz\`, `\RPrn=%\` | pitch range; SoftVoice's range is a percentage of its normal contour, so Hz are converted with 100 % = half the base pitch |
| `\Chr=…\` | `Normal`, `Monotone`, `Whisper`, `Breathy`, `Sing`/`Singsong` (comma-separated) |
| `\Vce=…\` | switch personality: `Speaker=<name>` (e.g. `"Old Woman"`), `Gender=Male/Female/Neutral`, `Age=Child/Adult/Elderly/…`, `Style=…`; earlier characteristics weigh more. All settings revert to the new voice's defaults and `ModeGet` reports the new mode |
| `\Rst\` | back to the defaults of the selected mode |
| `\Pro=0/1\` | prosody off (monotone contour) / on |
| `\RmS=0/1\` | spell character by character, punctuation named (the October 1995 translator's spell mode) |
| `\RmW=0/1\` | SoftVoice's word-at-a-time speaking mode |
| `\Eng:cmd\`, `\Eng;{GUID}:cmd\` | a SoftVoice embedded command, e.g. `\Eng:f0style sing\`, `\Eng:vibrato 80; mod 100\` (with a GUID, only if it is this engine's CLSID); lasts until the end of the buffer or the next voice-changing tag |
| `\Com\`, `\Ctx\`, `\Dem\`, `\Emp\`, `\Prn\`, `\Prt\` | accepted and ignored |

Voice-changing tags (all but `Mrk`, `Pau`, `Vol`, `Eng` and the ignored
ones) take effect at the following word. The text before them is
synthesized as one phrase, so a voice change mid-sentence also makes a
phrase boundary.

Braces in plain text are read as parentheses, so text cannot inject
SoftVoice commands except through `\Eng\`. Unicode text is reduced to the
Latin-1 the translator reads (curly quotes and dashes become ASCII, accented
letters lose their accents).

## How it works

`ITTSCentral::TextData` queues the text and returns. A worker thread splits
it into segments at the voice-changing tags, translates each segment with
`sv_translate()` (which puts a `{user n}` marker before the word at every
word start, bookmark, pause and volume change without changing the
pronunciation), and narrates it sentence by sentence with the current
settings. The synthesizer reports each marker's sample position; the audio
is converted to the output format with the volume applied, split at the
markers, and queued with the events. On the application's thread (through a
hidden message window) the queue is fed into the audio destination as it
reports free space; each word/bookmark event becomes an
`IAudioDest::BookMark`, so the application is notified when that point is
actually played. When everything has been handed over, the engine
`UnClaim`s the device; the destination finishes playing and reports
`AudioStop`.

The samples are identical to the SVTTS command-line tool's output, minus
the silence the original padded each sentence with, and markers do not
change the audio.

## Testing

`test\build.bat` builds `sapi4test.exe` (build `svtts4.dll` first), which
loads `..\svtts4.dll` directly (no registration needed) and prints every
notification:

```bat
cd test
build.bat
sapi4test -list                         & rem  the 20 modes, then the default tagged demo to sapi4test.wav
sapi4test -mode 13 -o hi.wav "Hello there."
sapi4test -play -pause 900 "One, two, three, four."   & rem  speakers, pause/resume
sapi4test -multi | -phonetic | -reset 1200 | -release 1500 | -ansi | -phon
sapi4test -f tagged.txt                 & rem  text from a file
sapi4test -dlg "Hello."                 & rem  General dialog first, then speak with its settings
sapi4test -after "Still fast?" "\Spd=250\ Fast."   & rem  a second TextData 300 ms later: tag settings carry over
sapi4test -dll other\svtts4.dll "Hi."   & rem  another copy of the DLL
```

## Not supported

IPA phonemes (`CHARSET_IPAPHONETIC`), a user lexicon (`ILexPronounce`) and
`Visual` (mouth shape) notifications.
