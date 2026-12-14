@echo off
rem Builds both SAPI engines and the installer (sapi\installer\Output\svtts-sapi-*.exe).
rem Needs Visual C++ 6, the Windows Server 2003 SP1 Platform SDK for the 64-bit
rem x64 and IA64 engines (see ..\sapi5\build.bat) and iscc (Inno Setup 5.4.3) on the PATH.
setlocal
cd /d "%~dp0"
call ..\sapi4\build.bat || goto fail
call ..\sapi5\build.bat all || goto fail
iscc /Q svtts.iss || goto fail
echo Built the installer in %~dp0Output.
exit /b 0

:fail
echo Build failed.
exit /b 1
