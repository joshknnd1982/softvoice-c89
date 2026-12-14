@echo off
rem Builds the SAPI 5 test program (and the engine DLL if it is missing).
rem   build.bat          sapi5test.exe, 32-bit, with Visual C++ 6
rem   build.bat x64      sapi5test64.exe, 64-bit, with the Platform SDK's AMD64 compiler
rem   build.bat ia64     sapi5testia64.exe, 64-bit Itanium, with the Platform SDK's IA64 compiler
rem   build.bat all      all three
rem Set VC6 if Visual C++ 6 is not in c:\vc6, and MSSDK if the Platform SDK
rem is not in "%VC6%\Microsoft Platform SDK".
setlocal
cd /d "%~dp0"
if "%VC6%"=="" set VC6=c:\vc6
if "%MSSDK%"=="" set MSSDK=%VC6%\Microsoft Platform SDK
if /i "%1"=="all" goto all
if /i "%1"=="x64" goto x64
if /i "%1"=="ia64" goto ia64
if /i "%1"=="x86" goto x86
if "%1"=="" goto x86
echo usage: build.bat [x86 ^| x64 ^| ia64 ^| all]
exit /b 2

:all
call "%~f0" x86 || exit /b 1
call "%~f0" x64 || exit /b 1
call "%~f0" ia64 || exit /b 1
exit /b 0

:x86
if not exist ..\svtts5.dll call ..\build.bat x86 || exit /b 1
call "%VC6%\vc98\bin\vcvars32.bat" >nul || exit /b 1
cl /nologo /O2 /W3 /MT /DWIN32 /DNDEBUG sapi5test.cpp /Fesapi5test.exe ole32.lib user32.lib || exit /b 1
if exist sapi5test.obj del sapi5test.obj
echo Built sapi5test.exe.
exit /b 0

:x64
if not exist ..\x64\svtts5.dll call ..\build.bat x64 || exit /b 1
if not exist "%MSSDK%\Bin\win64\x86\AMD64\cl.exe" (
  echo The AMD64 compiler was not found in %MSSDK%\Bin\win64\x86\AMD64 - set MSSDK.
  exit /b 1
)
set "PATH=%MSSDK%\Bin\win64\x86\AMD64;%MSSDK%\Bin;%MSSDK%\Bin\WinNT;%PATH%"
set "INCLUDE=%MSSDK%\Include;%MSSDK%\Include\crt;%MSSDK%\Include\crt\sys"
set "LIB=%MSSDK%\Lib\AMD64"
cl /nologo /O2 /W3 /MT /DWIN32 /DNDEBUG sapi5test.cpp /Fosapi5test64.obj /Fesapi5test64.exe ^
   ole32.lib user32.lib bufferoverflowu.lib /link /NODEFAULTLIB:sapi.lib || exit /b 1
if exist sapi5test64.obj del sapi5test64.obj
echo Built sapi5test64.exe.
exit /b 0

:ia64
if not exist ..\ia64\svtts5.dll call ..\build.bat ia64 || exit /b 1
if not exist "%MSSDK%\Bin\win64\cl.exe" (
  echo The IA64 compiler was not found in %MSSDK%\Bin\win64 - set MSSDK.
  exit /b 1
)
set "PATH=%MSSDK%\Bin\win64;%MSSDK%\Bin;%MSSDK%\Bin\WinNT;%PATH%"
set "INCLUDE=%MSSDK%\Include;%MSSDK%\Include\crt;%MSSDK%\Include\crt\sys"
set "LIB=%MSSDK%\Lib\IA64"
cl /nologo /O2 /W3 /MT /DWIN32 /DNDEBUG sapi5test.cpp /Fosapi5testia64.obj /Fesapi5testia64.exe ^
   ole32.lib user32.lib bufferoverflowu.lib /link /NODEFAULTLIB:sapi.lib || exit /b 1
if exist sapi5testia64.obj del sapi5testia64.obj
echo Built sapi5testia64.exe.
exit /b 0
