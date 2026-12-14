@echo off
rem Builds sapi4test.exe with Visual C++ 6 (set VC6 if it is not in c:\vc6).
setlocal
cd /d "%~dp0"
if "%VC6%"=="" set VC6=c:\vc6
call "%VC6%\vc98\bin\vcvars32.bat" >nul
cl /nologo /O2 /W3 /MT /I.. sapi4test.cpp ^
   ole32.lib user32.lib uuid.lib || exit /b 1
del sapi4test.obj 2>nul
