@echo off
rem Builds the engine DLL for 32- and 64-bit NVDA, then the .nvda-addon.
rem Needs both MinGW-w64 toolchains (default: MSYS2 locations), e.g.
rem   set MINGW32=C:\winlibs32\mingw32\bin
rem   set MINGW64=C:\winlibs64\mingw64\bin
rem Set SVDEFS to build for another original release, e.g.
rem   set SVDEFS=-DSV_OCT95     (or -DSV_DEC94, -DSV_JUL95; see src\svtts.h)
setlocal
cd /d "%~dp0"
if not defined MINGW32 set MINGW32=C:\msys64\mingw32\bin
if not defined MINGW64 set MINGW64=C:\msys64\mingw64\bin
set ADDON=addon
set DRV=%ADDON%\synthDrivers\softvoice
set SRC=dll\svttsdll.c ..\src\sv_api.c ..\src\sv_dur.c ..\src\sv_embed.c ..\src\sv_frames.c ..\src\sv_into.c ..\src\sv_math.c ..\src\sv_parse.c ..\src\sv_pitch.c ..\src\sv_syl.c ..\src\sv_synth.c ..\src\sv_tables.c ..\src\sv_targets.c ..\src\sv_tran.c ..\src\sv_trtab.c ..\src\sv_voice.c
set FLAGS=-std=c89 -O2 %SVDEFS% -Wall -shared -static -static-libgcc -s

if not exist "%MINGW32%\gcc.exe" (echo 32-bit gcc not found in %MINGW32% - set MINGW32. & goto :fail)
if not exist "%MINGW64%\gcc.exe" (echo 64-bit gcc not found in %MINGW64% - set MINGW64. & goto :fail)

if not exist "%DRV%\lib\x86" mkdir "%DRV%\lib\x86"
if not exist "%DRV%\lib\x64" mkdir "%DRV%\lib\x64"

echo Building 32-bit engine...
set "PATH=%MINGW32%;%PATH%"
"%MINGW32%\gcc.exe" %FLAGS% -o "%DRV%\lib\x86\svtts.dll" %SRC% || goto :fail

echo Building 64-bit engine...
set "PATH=%MINGW64%;%PATH%"
"%MINGW64%\gcc.exe" %FLAGS% -o "%DRV%\lib\x64\svtts.dll" %SRC% || goto :fail

echo Packaging...
for /f "tokens=2 delims== " %%v in ('findstr /b "version" "%ADDON%\manifest.ini"') do set VERSION=%%v
set OUT=softvoice-%VERSION%.nvda-addon
if exist "%OUT%" del "%OUT%"
if exist pkg.zip del pkg.zip
where tar >nul 2>nul || (echo tar.exe not found [Windows 10 1803 or later has it]. & goto :fail)
rem bsdtar writes a standard zip with forward-slash paths
tar -a -c -f pkg.zip -C "%ADDON%" manifest.ini synthDrivers doc || goto :fail
ren pkg.zip "%OUT%" || goto :fail
echo Built %OUT%
exit /b 0

:fail
echo Build failed.
exit /b 1
