@echo off
rem Builds svtts5.dll, the SAPI 5 engine.
rem   build.bat          32-bit, with Visual C++ 6             -> svtts5.dll
rem   build.bat x64      64-bit, with the AMD64 compiler of the
rem                      Windows Server 2003 SP1 Platform SDK -> x64\svtts5.dll
rem   build.bat ia64     64-bit Itanium, with the IA64 cross compiler of
rem                      the same Platform SDK                -> ia64\svtts5.dll
rem   build.bat all      all three
rem   build.bat clean    remove the build output
rem Set VC6 if Visual C++ 6 is not in c:\vc6, and MSSDK if the Platform SDK
rem is not in "%VC6%\Microsoft Platform SDK".
rem Set SVDEFS to build for another original release, e.g.
rem   set SVDEFS=-DSV_OCT95     (or -DSV_DEC94, -DSV_JUL95; see src\svtts.h)
setlocal
cd /d "%~dp0"
if "%VC6%"=="" set VC6=c:\vc6
if "%MSSDK%"=="" set MSSDK=%VC6%\Microsoft Platform SDK
if /i "%1"=="clean" goto clean
if /i "%1"=="all" goto all
if /i "%1"=="x64" goto x64
if /i "%1"=="ia64" goto ia64
if /i "%1"=="x86" goto x86
if "%1"=="" goto x86
echo usage: build.bat [x86 ^| x64 ^| ia64 ^| all ^| clean]
exit /b 2

:all
call "%~f0" x86 || exit /b 1
call "%~f0" x64 || exit /b 1
call "%~f0" ia64 || exit /b 1
exit /b 0

:x86
call "%VC6%\vc98\bin\vcvars32.bat" >nul || goto fail
set OBJ=obj
set OUT=svtts5.dll
set LINKFLAGS=
set LIBS=
goto build

:x64
if not exist "%MSSDK%\Bin\win64\x86\AMD64\cl.exe" (
  echo The AMD64 compiler was not found in %MSSDK%\Bin\win64\x86\AMD64 - set MSSDK.
  goto fail
)
rem what the SDK's SetEnv.Cmd /X64 sets up
set "PATH=%MSSDK%\Bin\win64\x86\AMD64;%MSSDK%\Bin;%MSSDK%\Bin\WinNT;%PATH%"
set "INCLUDE=%MSSDK%\Include;%MSSDK%\Include\crt;%MSSDK%\Include\crt\sys"
set "LIB=%MSSDK%\Lib\AMD64"
if not exist x64 mkdir x64
set OBJ=objx64
set OUT=x64\svtts5.dll
set LINKFLAGS=/MACHINE:AMD64
rem the compiler's buffer security checks (/GS, on by default) need this
set LIBS=bufferoverflowu.lib
goto build

:ia64
if not exist "%MSSDK%\Bin\win64\cl.exe" (
  echo The IA64 compiler was not found in %MSSDK%\Bin\win64 - set MSSDK.
  goto fail
)
rem what the SDK's SetEnv.Cmd /SRV64 sets up
set "PATH=%MSSDK%\Bin\win64;%MSSDK%\Bin;%MSSDK%\Bin\WinNT;%PATH%"
set "INCLUDE=%MSSDK%\Include;%MSSDK%\Include\crt;%MSSDK%\Include\crt\sys"
set "LIB=%MSSDK%\Lib\IA64"
if not exist ia64 mkdir ia64
set OBJ=objia64
set OUT=ia64\svtts5.dll
set LINKFLAGS=/MACHINE:IA64
set LIBS=bufferoverflowu.lib
goto build

:build
if not exist %OBJ% mkdir %OBJ%
set CFLAGS=/nologo /c /O2 /W3 /MT /DWIN32 /DNDEBUG %SVDEFS% /Fo%OBJ%\

rem The synthesizer (C89).  VC6 reserves "far", which sv_parse.c uses as a name.
cl %CFLAGS% /Dfar=sv_far_ ..\..\src\sv_api.c ..\..\src\sv_parse.c ..\..\src\sv_embed.c ^
   ..\..\src\sv_syl.c ..\..\src\sv_into.c ..\..\src\sv_dur.c ..\..\src\sv_voice.c ..\..\src\sv_math.c ^
   ..\..\src\sv_targets.c ..\..\src\sv_frames.c ..\..\src\sv_pitch.c ..\..\src\sv_synth.c ^
   ..\..\src\sv_tables.c ..\..\src\sv_tran.c ..\..\src\sv_trtab.c || goto fail

rem The SAPI engine (C++).
cl %CFLAGS% /I. guids.cpp dllmain.cpp voices.cpp engine.cpp synth.cpp phones.cpp ^
   settings.cpp ..\common\svdlg.cpp || goto fail

rc /fo%OBJ%\svtts5.res svtts5.rc || goto fail

rem sapi.h asks for sapi.lib; the GUIDs it would give are in guids.cpp
link /nologo /DLL %LINKFLAGS% /NODEFAULTLIB:sapi.lib /DEF:svtts5.def /OUT:%OUT% /IMPLIB:%OBJ%\svtts5.lib ^
   %OBJ%\*.obj %OBJ%\svtts5.res ^
   kernel32.lib user32.lib advapi32.lib ole32.lib winmm.lib comctl32.lib %LIBS% || goto fail

echo Built %OUT%.  Register it with:  regsvr32 %OUT%
exit /b 0

:clean
if exist obj rmdir /s /q obj
if exist objx64 rmdir /s /q objx64
if exist x64 rmdir /s /q x64
if exist objia64 rmdir /s /q objia64
if exist ia64 rmdir /s /q ia64
if exist svtts5.dll del svtts5.dll
if exist svtts5.exp del svtts5.exp
exit /b 0

:fail
echo Build failed.
exit /b 1
