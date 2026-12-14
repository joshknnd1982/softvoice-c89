@echo off
rem Serves wasm\ on http://localhost:8080/ (or the port given) with the
rem Emscripten SDK's Node.js, and opens the demo page.
rem   serve.bat [port]
rem Set EMSDK if the Emscripten SDK is not in c:\emsdk, or NODE to a node.exe.
setlocal
if "%EMSDK%"=="" set EMSDK=c:\emsdk
set PORT=%1
if "%PORT%"=="" set PORT=8080
if "%NODE%"=="" for /d %%d in ("%EMSDK%\node\*") do if exist "%%d\node.exe" set NODE=%%d\node.exe
if "%NODE%"=="" (
  echo node.exe was not found in %EMSDK%\node; set NODE.
  exit /b 1
)
if not exist "%~dp0build\svtts.mjs" (
  echo Build the port first: %~dp0build.bat
  exit /b 1
)
start "" http://localhost:%PORT%/web/
"%NODE%" "%~dp0serve.mjs" %PORT%
