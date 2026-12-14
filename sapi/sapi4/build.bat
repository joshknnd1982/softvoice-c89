@echo off
rem Builds svtts4.dll, the SAPI 4 engine, with Visual C++ 6.
rem   build.bat          build
rem   build.bat clean    remove the build output
rem Set VC6 if Visual C++ 6 is not in c:\vc6.
rem Set SVDEFS to build for another original release, e.g.
rem   set SVDEFS=-DSV_OCT95     (or -DSV_DEC94, -DSV_JUL95; see src\svtts.h)
setlocal
cd /d "%~dp0"
if "%VC6%"=="" set VC6=c:\vc6
if /i "%1"=="clean" goto clean

call "%VC6%\vc98\bin\vcvars32.bat" >nul || goto fail
if not exist obj mkdir obj

set CFLAGS=/nologo /c /O2 /W3 /MT /DWIN32 /DNDEBUG %SVDEFS% /Foobj\

rem The synthesizer (C89).  VC6 reserves "far", which sv_parse.c uses as a name.
cl %CFLAGS% /Dfar=sv_far_ ..\..\src\sv_api.c ..\..\src\sv_parse.c ..\..\src\sv_embed.c ^
   ..\..\src\sv_syl.c ..\..\src\sv_into.c ..\..\src\sv_dur.c ..\..\src\sv_voice.c ..\..\src\sv_math.c ^
   ..\..\src\sv_targets.c ..\..\src\sv_frames.c ..\..\src\sv_pitch.c ..\..\src\sv_synth.c ^
   ..\..\src\sv_tables.c ..\..\src\sv_tran.c ..\..\src\sv_trtab.c || goto fail

rem The SAPI engine (C++).
cl %CFLAGS% /I. guids.cpp dllmain.cpp voices.cpp mode.cpp synth.cpp dialog.cpp ^
   ..\common\svdlg.cpp || goto fail

rc /foobj\svtts4.res svtts4.rc || goto fail

link /nologo /DLL /DEF:svtts4.def /OUT:svtts4.dll /IMPLIB:obj\svtts4.lib ^
   obj\*.obj obj\svtts4.res ^
   kernel32.lib user32.lib advapi32.lib ole32.lib uuid.lib winmm.lib comctl32.lib || goto fail

echo Built svtts4.dll.  Register it with:  regsvr32 svtts4.dll
exit /b 0

:clean
if exist obj rmdir /s /q obj
if exist svtts4.dll del svtts4.dll
if exist svtts4.exp del svtts4.exp
exit /b 0

:fail
echo Build failed.
exit /b 1
