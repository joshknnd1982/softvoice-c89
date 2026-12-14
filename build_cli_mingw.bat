@echo off
rem Builds svtts.exe (32-bit) and x64\svtts.exe (64-bit) with MinGW-w64.
rem   build_cli_mingw.bat [clean]
rem Needs both toolchains; set MINGW32 / MINGW64 if they are not in
rem C:\msys64\mingw32\bin / C:\msys64\mingw64\bin.
rem Set SVDEFS to replicate another original release, e.g.
rem   set SVDEFS=-DSV_DEC94     (or -DSV_JUL95, -DSV_OCT95; see src\svtts.h)
setlocal
cd /d "%~dp0"

if /i "%~1"=="clean" (
    if exist svtts.exe del svtts.exe
    if exist x64\svtts.exe del x64\svtts.exe
    if exist x64 rmdir x64 2>nul
    echo Cleaned.
    exit /b 0
)

if not defined MINGW32 set MINGW32=C:\msys64\mingw32\bin
if not defined MINGW64 set MINGW64=C:\msys64\mingw64\bin
set SRC=src\svtts_cli.c src\sv_api.c src\sv_parse.c src\sv_embed.c src\sv_syl.c src\sv_into.c src\sv_dur.c src\sv_voice.c src\sv_math.c src\sv_targets.c src\sv_frames.c src\sv_pitch.c src\sv_synth.c src\sv_tables.c src\sv_tran.c src\sv_trtab.c
rem Same flags as the Makefile.  -static so the exe runs without MinGW's DLLs.
set FLAGS=-std=c89 -pedantic -Wall -Wextra -O2 %SVDEFS% -static

if not exist "%MINGW32%\gcc.exe" (echo 32-bit gcc not found in %MINGW32% - set MINGW32. & goto :fail)
if not exist "%MINGW64%\gcc.exe" (echo 64-bit gcc not found in %MINGW64% - set MINGW64. & goto :fail)

if not exist x64 mkdir x64

echo Building 32-bit svtts.exe...
set "PATH=%MINGW32%;%PATH%"
"%MINGW32%\gcc.exe" %FLAGS% -o svtts.exe %SRC% || goto :fail

echo Building 64-bit x64\svtts.exe...
set "PATH=%MINGW64%;%PATH%"
"%MINGW64%\gcc.exe" %FLAGS% -o x64\svtts.exe %SRC% || goto :fail

echo Built svtts.exe and x64\svtts.exe
exit /b 0

:fail
echo Build failed.
exit /b 1
