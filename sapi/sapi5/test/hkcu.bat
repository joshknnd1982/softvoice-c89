@echo off
rem Test-only per-user registration of the engine (no administrator rights):
rem   hkcu.bat add [x64] | del
rem add registers ..\svtts5.dll for 32-bit programs, with x64 also
rem ..\x64\svtts5.dll for 64-bit ones (the COM classes have a registry view
rem for each; the voice tokens are shared).  del removes both.
setlocal
set CLS={FF529B01-2F30-4F27-BD90-F2B8F28265AD}
set UICLS={322458CC-7E13-4A79-9C63-6D268FC9B8C2}
set TOK=HKCU\Software\Microsoft\Speech\Voices\Tokens
if /i "%1"=="del" goto del
call :cls 32 "%~dp0..\svtts5.dll" || exit /b 1
if /i "%2"=="x64" call :cls 64 "%~dp0..\x64\svtts5.dll" || exit /b 1
call :tok SVTTS_Male "Male" 0 Male Adult
call :tok SVTTS_OldWoman "Old Woman" 13 Female Senior
exit /b 0
:cls
reg add "HKCU\Software\Classes\CLSID\%CLS%\InprocServer32" /ve /d "%~2" /f /reg:%1 >nul || exit /b 1
reg add "HKCU\Software\Classes\CLSID\%CLS%\InprocServer32" /v ThreadingModel /d Both /f /reg:%1 >nul
reg add "HKCU\Software\Classes\CLSID\%UICLS%\InprocServer32" /ve /d "%~2" /f /reg:%1 >nul
reg add "HKCU\Software\Classes\CLSID\%UICLS%\InprocServer32" /v ThreadingModel /d Both /f /reg:%1 >nul
exit /b 0
:tok
reg add "%TOK%\%~1" /ve /d "%~2" /f >nul
reg add "%TOK%\%~1" /v CLSID /d "%CLS%" /f >nul
reg add "%TOK%\%~1" /v Personality /t REG_DWORD /d %3 /f >nul
reg add "%TOK%\%~1\Attributes" /v Name /d "%~2" /f >nul
reg add "%TOK%\%~1\Attributes" /v Gender /d %4 /f >nul
reg add "%TOK%\%~1\Attributes" /v Age /d %5 /f >nul
reg add "%TOK%\%~1\Attributes" /v Language /d 409 /f >nul
reg add "%TOK%\%~1\Attributes" /v Vendor /d SVTTS /f >nul
reg add "%TOK%\%~1\UI\EngineProperties" /v CLSID /d "%UICLS%" /f >nul
exit /b 0
:del
for %%v in (32 64) do (
  reg delete "HKCU\Software\Classes\CLSID\%CLS%" /f /reg:%%v >nul 2>&1
  reg delete "HKCU\Software\Classes\CLSID\%UICLS%" /f /reg:%%v >nul 2>&1
)
reg delete "%TOK%\SVTTS_Male" /f >nul 2>&1
reg delete "%TOK%\SVTTS_OldWoman" /f >nul 2>&1
exit /b 0
