@echo off
rem Builds notetalk.exe (32-bit) and x64\notetalk.exe (64-bit) with MinGW-w64.
rem Needs both toolchains with gcc and windres (default: MSYS2 locations), e.g.
rem   set MINGW32=C:\winlibs32\mingw32\bin
rem   set MINGW64=C:\winlibs64\mingw64\bin
rem Set SVDEFS to build for another original release, e.g.
rem   set SVDEFS=-DSV_OCT95     (or -DSV_DEC94, -DSV_JUL95; see src\svtts.h)
setlocal
cd /d "%~dp0"
if not defined MINGW32 set MINGW32=C:\msys64\mingw32\bin
if not defined MINGW64 set MINGW64=C:\msys64\mingw64\bin
set FLAGS=-O2 %SVDEFS% -Wall -mwindows
set LIBS=-lcomctl32 -lcomdlg32 -lwinmm -lshell32 -lgdi32 -luser32 -ladvapi32

if not exist "%MINGW32%\gcc.exe" (echo 32-bit gcc not found in %MINGW32% - set MINGW32. & goto :fail)
if not exist "%MINGW32%\windres.exe" (echo 32-bit windres not found in %MINGW32% - set MINGW32. & goto :fail)
if not exist "%MINGW64%\gcc.exe" (echo 64-bit gcc not found in %MINGW64% - set MINGW64. & goto :fail)
if not exist "%MINGW64%\windres.exe" (echo 64-bit windres not found in %MINGW64% - set MINGW64. & goto :fail)

if not exist x64 mkdir x64

echo Building 32-bit notetalk.exe...
set "PATH=%MINGW32%;%PATH%"
"%MINGW32%\windres.exe" notetalk.rc -O coff -o notetalk_res.o || goto :fail
"%MINGW32%\gcc.exe" %FLAGS% -o notetalk.exe notetalk.c ..\src\sv_*.c notetalk_res.o %LIBS% || goto :fail

echo Building 64-bit x64\notetalk.exe...
set "PATH=%MINGW64%;%PATH%"
"%MINGW64%\windres.exe" notetalk.rc -O coff -o notetalk_res.o || goto :fail
"%MINGW64%\gcc.exe" %FLAGS% -o x64\notetalk.exe notetalk.c ..\src\sv_*.c notetalk_res.o %LIBS% || goto :fail

del notetalk_res.o 2>nul
echo Built notetalk.exe and x64\notetalk.exe
exit /b 0

:fail
del notetalk_res.o 2>nul
echo Build failed.
exit /b 1
