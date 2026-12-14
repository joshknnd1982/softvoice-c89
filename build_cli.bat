@echo off
rem Builds svtts.exe, the command line tool.
rem   build_cli.bat [x86]    32-bit, with Visual C++ 6             -> svtts.exe
rem   build_cli.bat x64      64-bit, with the AMD64 compiler of the
rem                          Windows Server 2003 SP1 Platform SDK -> x64\svtts.exe
rem   build_cli.bat ia64     64-bit Itanium, with the IA64 cross compiler of
rem                          the same Platform SDK                -> ia64\svtts.exe
rem   build_cli.bat all      all three
rem   build_cli.bat clean    remove the build output
rem Set VC6 if Visual C++ 6 is not in c:\vc6, and MSSDK if the Platform SDK
rem is not in "%VC6%\Microsoft Platform SDK".
rem Set SVDEFS to replicate another original release, e.g.
rem   set SVDEFS=-DSV_DEC94     (or -DSV_JUL95, -DSV_OCT95; see src\svtts.h)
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
echo usage: build_cli.bat [x86 ^| x64 ^| ia64 ^| all ^| clean]
exit /b 2

:all
call "%~f0" x86 || exit /b 1
call "%~f0" x64 || exit /b 1
call "%~f0" ia64 || exit /b 1
exit /b 0

:x86
call "%VC6%\vc98\bin\vcvars32.bat" >nul || goto fail
set OBJ=obj_cli
set OUT=svtts.exe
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
set OBJ=obj_clix64
set OUT=x64\svtts.exe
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
set OBJ=obj_cliia64
set OUT=ia64\svtts.exe
set LINKFLAGS=/MACHINE:IA64
set LIBS=bufferoverflowu.lib
goto build

:build
if not exist %OBJ% mkdir %OBJ%
set CFLAGS=/nologo /c /O2 /W3 /MT /DWIN32 /DNDEBUG /D_CRT_SECURE_NO_WARNINGS %SVDEFS% /Fo%OBJ%\

rem VC6 reserves "far", which the sources use as a name.
cl %CFLAGS% /Dfar=sv_far_ src\sv_*.c src\svtts_cli.c || goto fail

link /nologo /SUBSYSTEM:CONSOLE %LINKFLAGS% /OUT:%OUT% %OBJ%\*.obj kernel32.lib %LIBS% || goto fail

echo Built %OUT%
exit /b 0

:clean
if exist obj_cli rmdir /s /q obj_cli
if exist obj_clix64 rmdir /s /q obj_clix64
if exist obj_cliia64 rmdir /s /q obj_cliia64
if exist svtts.exe del svtts.exe
if exist x64\svtts.exe del x64\svtts.exe
if exist ia64\svtts.exe del ia64\svtts.exe
if exist x64 rmdir x64 2>nul
if exist ia64 rmdir ia64 2>nul
exit /b 0

:fail
echo Build failed.
exit /b 1
