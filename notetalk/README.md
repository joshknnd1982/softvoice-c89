# NoteTalk — a Win32 workbench for the SoftVoice synthesizer

A plain C, no-framework Win32 program in the spirit of the original
16-bit NoteTalker: a Notepad-style editor that reads its text aloud with
the reimplemented SoftVoice engine (`../src`).

## Menus

| Menu | Items |
|------|-------|
| File | New (Ctrl+N), Open (Ctrl+O), Save (Ctrl+S), Save As, Print (Ctrl+P), Print Setup, Export WAV (Ctrl+E), Recent Files (last 8), Exit |
| Edit | Undo, Cut, Copy, Paste, Delete, Find (Ctrl+F), Find Next (F3), Replace (Ctrl+H), Select All (Ctrl+A) |
| Format | Word Wrap, Font |
| Speech | Play (F5), Pause/Resume (F6), Stop (F7), Voice ▸ (the 20 personalities), Settings (Ctrl+T), Phoneme Input (Ctrl+Shift+P) |
| View | Toolbar, Status Bar |
| Help | About |

A toolbar mirrors the main commands, and the status bar shows the playback
state and the current personality. Files can also be dropped on the window or
given on the command line.

## Speech

* Play reads the selection, or the whole document if nothing is selected.
* Export WAV saves the same text as 11025 Hz, 8-bit mono PCM.
* With Phoneme Input checked, Play and Export WAV treat the text as a
  SoftVoice phoneme string instead of English, e.g. `/HEH5LOW WER5LD.`.
  Line breaks and tabs count as spaces, and a phoneme error stops speech with
  an error message. The Settings dialog's Test field is always English.
* Play and Export WAV are unavailable while speech is playing; Play comes back
  to resume when paused. As in the original NoteTalker, Play, Save, Print,
  Find, Replace and Select All stay available when the document is empty.

## Printing

Print prints the document, or the selection if Selection is picked in the
dialog, in the editor's font. Lines wrap to the page, margins are 3/4 inch,
and each page has the file name at the top and the page number at the bottom.
The printer chosen in Print or Print Setup is kept until NoteTalk exits.

## Settings dialog

* Combo boxes: Personality, Vocal tract (Male / Female / Child / Big Male),
  Glottal source (9 waveforms), Voicing (Normal / Breathy / Whispered),
  Contour (Normal 1 / Normal 2 / Monotone / Sung / Random), Speaking
  (Natural / Word at a time / Spell).
* Numeric fields with spin buttons: rate, pitch, pitch range, pitch
  perturbation, vowel length, and the AV / AH / AF source-level biases.
* Test field with Speak/Stop, so changes can be heard before pressing OK.
  Picking a personality loads that preset; **Defaults** reloads it.

Settings, phoneme input, word wrap, font and the toolbar/status bar
visibility are stored in `HKCU\Software\SVTTS\NoteTalk`; the recent files
list is in its `Recent` subkey.

## Building

MinGW-w64, both toolchains (gcc and windres; defaults `C:\msys64\mingw32\bin`
and `C:\msys64\mingw64\bin`, override with `MINGW32` / `MINGW64`). Builds
`notetalk.exe` (32-bit) and `x64\notetalk.exe` (64-bit):

```bat
cd notetalk
build_mingw.bat
```

Visual C++ 6 for 32-bit, and the AMD64 / IA64 compilers of the Windows Server
2003 SP1 Platform SDK for 64-bit (any prompt; set `VC6` if it is not installed
in `c:\vc6`, and `MSSDK` if the SDK is not in `%VC6%\Microsoft Platform SDK`):

```bat
cd notetalk
build.bat           rem notetalk.exe
build.bat x64       rem x64\notetalk.exe
build.bat ia64      rem ia64\notetalk.exe
build.bat all       rem all three
build.bat clean
```

`notetalk.ico` holds uncompressed (DIB) 16, 32 and 48 pixel frames, because
VC6's resource compiler cannot read PNG-compressed icon frames.

Links against comctl32, comdlg32, winmm, shell32, gdi32, user32 and advapi32.
The manifest turns on visual styles (Common Controls 6) and system DPI
awareness.

## Implementation notes

* Synthesis runs on a worker thread. Each buffer the engine produces goes to
  `waveOut` with `CALLBACK_WINDOW`, the same arrangement the original DLL
  used. At most 24 buffers (about 9 s) are queued ahead, so memory stays
  bounded for long documents.
* Pause/Resume uses `waveOutPause`/`waveOutRestart`. Stop calls `sv_abort()`
  (the counterpart of the original `SVABORT`) and `waveOutReset`.
* Phoneme Input uses `sv_narrate()`, the counterpart of `SVNARRATE`.
* The ANSI (`...A`) API is used explicitly, so the program builds the same
  with or without `UNICODE`.
