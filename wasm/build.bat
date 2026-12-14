@echo off
rem Builds the WebAssembly port with Emscripten:  build.bat [clean]
rem   build\svtts_cli.js  svtts command line tool for Node.js, same arguments
rem                       as svtts.exe (compare.sh checks it against native)
rem   build\svtts.mjs     library behind web\svtts-core.js
rem EMSDK: SDK path (default c:\emsdk).  SVDEFS: e.g. -DSV_OCT95 (see src\svtts.h).
setlocal
cd /d "%~dp0"
if "%EMSDK%"=="" set EMSDK=c:\emsdk
if /i "%1"=="clean" goto clean

if not exist "%EMSDK%\emsdk_env.bat" (
  echo The Emscripten SDK was not found in %EMSDK%.
  goto fail
)
rem emsdk_env picks its mode from the shell; force cmd even under Git Bash
set EMSDK_CMD=1
set EMSDK_BASH=
set MSYSTEM=
call "%EMSDK%\emsdk_env.bat" >nul 2>&1
where emcc >nul 2>&1 || (
  echo emsdk_env.bat did not put emcc on the PATH.
  goto fail
)
if not exist build mkdir build

set SRC=..\src\sv_api.c ..\src\sv_parse.c ..\src\sv_embed.c ..\src\sv_syl.c ^
 ..\src\sv_into.c ..\src\sv_dur.c ..\src\sv_voice.c ..\src\sv_math.c ^
 ..\src\sv_targets.c ..\src\sv_frames.c ..\src\sv_pitch.c ..\src\sv_synth.c ^
 ..\src\sv_tables.c ..\src\sv_tran.c ..\src\sv_trtab.c

rem NODERAWFS: real file system
call emcc -std=c89 -pedantic -Wall -Wextra -O2 %SVDEFS% %SRC% ..\src\svtts_cli.c ^
  -sENVIRONMENT=node -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1 -sEXIT_RUNTIME=1 ^
  -o build\svtts_cli.js || goto fail

rem ES module for browser, worker or Node.js
call emcc -std=c89 -pedantic -Wall -Wextra -O2 %SVDEFS% %SRC% svwasm.c --js-library svwasm_lib.js ^
  -sMODULARIZE=1 -sEXPORT_ES6=1 -sENVIRONMENT=web,worker,node -sALLOW_MEMORY_GROWTH=1 ^
  "-sEXPORTED_FUNCTIONS=_malloc,_free,_sv_open,_sv_close,_sv_set_personality,_sv_set_param,_sv_get_param,_sv_set_trim,_sv_personality_name,_sv_error_text,_svw_speak,_svw_speak_words,_svw_translate" ^
  "-sEXPORTED_RUNTIME_METHODS=HEAPU8,UTF8ToString" ^
  -o build\svtts.mjs || goto fail

echo Built build\svtts_cli.js and build\svtts.mjs.
exit /b 0

:clean
if exist build rmdir /s /q build
exit /b 0

:fail
echo Build failed.
exit /b 1
