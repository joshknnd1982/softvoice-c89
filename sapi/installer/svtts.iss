; Inno Setup script for the SVTTS SAPI 4 and SAPI 5 engines.
;
; For Inno Setup 5.4.3 (ANSI), the last release whose Setup runs on Windows
; 95/98/Me and NT 4.0.  build.bat builds the DLLs and runs iscc svtts.iss.
;
; The SAPI 4 engine and 32-bit SAPI 5 engine register in the 32-bit
; registry view.  On 64-bit Windows Setup runs in 64-bit mode and also
; installs x64\svtts5.dll (x64) or ia64\svtts5.dll (Itanium), registered in
; the 64-bit view.  {pf} is the native Program Files folder.

#define AppName      "SVTTS SoftVoice Speech Engines"
#define AppPublisher "SVTTS"
#define Sapi4Dll     "..\sapi4\svtts4.dll"
#define Sapi5Dll     "..\sapi5\svtts5.dll"
#define Sapi5Dll64   "..\sapi5\x64\svtts5.dll"
#define Sapi5DllIA64 "..\sapi5\ia64\svtts5.dll"

#if !FileExists(Sapi4Dll) || !FileExists(Sapi5Dll) || !FileExists(Sapi5Dll64) || !FileExists(Sapi5DllIA64)
  #error Build sapi\sapi4\svtts4.dll and sapi\sapi5\svtts5.dll, x64\svtts5.dll and ia64\svtts5.dll first (sapi\installer\build.bat).
#endif

#define AppVersion GetFileVersion(Sapi5Dll)

[Setup]
AppId={{6B0E5C1F-3A0D-4E8B-9C57-2F4D1A7E9B30}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
VersionInfoVersion={#AppVersion}
VersionInfoDescription={#AppName} Setup
DefaultDirName={pf}\SVTTS
; 64-bit mode for the 64-bit SAPI 5 engine (ignored on 32-bit Windows)
ArchitecturesInstallIn64BitMode=x64 ia64
DisableProgramGroupPage=yes
UsePreviousAppDir=yes
UsePreviousSetupType=yes
PrivilegesRequired=admin
; Windows 95 / NT 4.0 and later.
MinVersion=4.0,4.0
OutputDir=Output
OutputBaseFilename=svtts-sapi-{#AppVersion}
Compression=lzma
SolidCompression=yes
UninstallDisplayName={#AppName}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Types]
Name: "full";   Description: "SAPI 4 and SAPI 5 engines"
Name: "custom"; Description: "Custom"; Flags: iscustom

[Components]
Name: "sapi4"; Description: "SAPI 4 engine (Microsoft Agent, older speech programs)"; Types: full
Name: "sapi5"; Description: "SAPI 5 engine (most current speech programs; 32- and 64-bit)"; Types: full

[Files]
; regserver (un)registers the DLL in its bitness; restartreplace and
; uninsrestartdelete handle a DLL that a running program has loaded.
Source: "{#Sapi4Dll}";          DestDir: "{app}"; Components: sapi4; Flags: ignoreversion regserver 32bit restartreplace uninsrestartdelete
Source: "{#Sapi5Dll}";          DestDir: "{app}"; Components: sapi5; Flags: ignoreversion regserver 32bit restartreplace uninsrestartdelete
Source: "{#Sapi5Dll64}";        DestDir: "{app}\x64"; Components: sapi5; Check: IsX64Mode; Flags: ignoreversion regserver 64bit restartreplace uninsrestartdelete
Source: "{#Sapi5DllIA64}";      DestDir: "{app}\ia64"; Components: sapi5; Check: IsIA64Mode; Flags: ignoreversion regserver 64bit restartreplace uninsrestartdelete
Source: "..\sapi4\README.md";   DestDir: "{app}"; DestName: "sapi4.txt"; Components: sapi4; Flags: ignoreversion
Source: "..\sapi5\README.md";   DestDir: "{app}"; DestName: "sapi5.txt"; Components: sapi5; Flags: ignoreversion

[Code]
const
  { CLSID_TTSEnumerator (SAPI 4 runtime) and CLSID_SpVoice (SAPI 5 runtime) }
  SAPI4_CLSID = 'CLSID\{D67C0280-C743-11cd-80E5-00AA003E4B50}';
  SAPI5_CLSID = 'CLSID\{96749377-3391-11D2-9EE3-00C04F797396}';

{ SAPI 4 is 32-bit only: check it in HKCR32, since in 64-bit mode HKCR is
  the 64-bit view. }

{ Which 64-bit SAPI 5 engine to install, if any (Check functions). }
function IsX64Mode: Boolean;
begin
  Result := Is64BitInstallMode and (ProcessorArchitecture = paX64);
end;

function IsIA64Mode: Boolean;
begin
  Result := Is64BitInstallMode and (ProcessorArchitecture = paIA64);
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Missing: String;
begin
  Result := True;
  if CurPageID <> wpSelectComponents then
    Exit;
  if not IsComponentSelected('sapi4') and not IsComponentSelected('sapi5') then begin
    MsgBox('Select at least one engine to install.', mbError, MB_OK);
    Result := False;
    Exit;
  end;
  Missing := '';
  if IsComponentSelected('sapi4') and not RegKeyExists(HKCR32, SAPI4_CLSID) then
    Missing := Missing + #13#10 + '  - Microsoft SAPI 4 runtime (spchapi.exe)';
  if IsComponentSelected('sapi5') and not RegKeyExists(HKCR, SAPI5_CLSID) then
    Missing := Missing + #13#10 + '  - Microsoft SAPI 5.1 runtime (Windows XP and later include it)';
  if Missing <> '' then
    Result := MsgBox('These speech runtimes were not found on this computer:' + #13#10 + Missing + #13#10#13#10 +
      'The engines can still be installed, but programs will only be able to use ' +
      'them once the runtime is installed.' + #13#10#13#10 + 'Continue anyway?',
      mbConfirmation, MB_YESNO) = IDYES;
end;
