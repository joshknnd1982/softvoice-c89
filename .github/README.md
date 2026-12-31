# SoftVoice text-to-speech in portable C89 (SVTTS)

A reimplementation of the SoftVoice speech engine (1993-95) in C89, with an NVDA add-on, SAPI 4 and SAPI 5 engines, a WebAssembly build and the NoteTalk workbench. Phonemes and audio are bit-exact with the original DLLs.

- Twenty voice personalities and every engine parameter
- Command-line tool
- NVDA add-on for 32-bit and 64-bit NVDA
- SAPI 4 and SAPI 5 engines with an installer
- WebAssembly build for web pages

## Download

Compiled packages are under [Releases](https://github.com/joshknnd1982/softvoice-c89/releases). To install the NVDA add-on, open the `.nvda-addon` file while NVDA is running.

## Build

```sh
make
make tests
```

The add-on is built on Windows with `nvda\build_addon.bat` and both MinGW-w64 toolchains.

## Documentation

- [Full technical README](https://github.com/joshknnd1982/softvoice-c89/blob/main/README.md)
- [NVDA add-on notes](https://github.com/joshknnd1982/softvoice-c89/blob/main/nvda/README.md)

## Rights

The rule dictionary and numeric tables are extracted from the original SoftVoice DLLs. Check the licensing of that data before redistributing. The code is under the [MIT License](https://github.com/joshknnd1982/softvoice-c89/blob/main/LICENSE), which does not cover this data; [NOTICE](https://github.com/joshknnd1982/softvoice-c89/blob/main/NOTICE) says more.
