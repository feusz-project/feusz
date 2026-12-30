; SPDX-License-Identifier: GPL-3.0-or-later
; The Windows installer (Inno Setup 6), made of an installed Feusz folder
; (cmake/FeuszPackaging.cmake, the same as in the zip):
;
;   ISCC /DSource=<that folder> /DVersion=0.3.0 /O<output folder> packaging\windows\feusz.iss
;
; It installs for the current user, without administrator rights: Office's
; registration (feusz_ole -regserverperuser) is the user's too.
; tools/packaging/installer_test.py checks it.

#ifndef Source
  #error Give the installed Feusz folder: /DSource=<folder>
#endif
#define Program Source + "\bin\feusz.exe"
#ifndef Version
  #define Version GetStringFileInfo(Program, PRODUCT_VERSION)
#endif
; (never change it: with it, a newer installer finds the installed Feusz)
#define Id "{7F03F2E8-5468-4349-9F82-C470E196DB5C}"

[Setup]
AppId={{#Id}
AppName=Feusz
AppVersion={#Version}
AppVerName=Feusz {#Version}
AppPublisher=The Feusz developers
AppPublisherURL=https://github.com/feusz-project/feusz
AppSupportURL=https://github.com/feusz-project/feusz/issues
AppUpdatesURL=https://github.com/feusz-project/feusz/releases
VersionInfoVersion={#GetVersionNumbersString(Program)}
PrivilegesRequired=lowest
DefaultDirName={autopf}\Feusz
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; (Windows 10 1809, the oldest that Qt supports)
MinVersion=10.0.17763
ChangesAssociations=yes
; Windows would end a running Feusz without asking about unsaved documents:
; the code below asks the user to close it instead
CloseApplications=no
RestartApplications=no
SetupIconFile=..\..\src\app\appicon\feusz.ico
UninstallDisplayIcon={app}\bin\feusz.exe
UninstallDisplayName=Feusz
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
OutputBaseFilename=feusz-{#Version}-windows-x64-setup

[Tasks]
Name: office; Description: "Edit Feusz plots in Word and PowerPoint (double-click a plot there)"
Name: desktop; Description: "{cm:CreateDesktopIcon}"; Flags: unchecked

[InstallDelete]
; What the version before had and this one may not: Python packages of two
; versions must not mix. Only where Feusz was installed by this installer.
Type: filesandordirs; Name: "{app}\bin\python"; Check: IsUpdate
Type: filesandordirs; Name: "{app}\plugins"; Check: IsUpdate
Type: filesandordirs; Name: "{app}\translations"; Check: IsUpdate
Type: files; Name: "{app}\bin\*.dll"; Check: IsUpdate

[Files]
Source: "{#Source}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{autoprograms}\Feusz"; Filename: "{app}\bin\feusz.exe"
Name: "{autodesktop}\Feusz"; Filename: "{app}\bin\feusz.exe"; Tasks: desktop

[Registry]
Root: HKA; Subkey: "Software\Classes\Feusz.Document"; ValueType: string; ValueData: "Feusz document"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Feusz.Document\DefaultIcon"; ValueType: string; ValueData: "{app}\bin\feusz.exe,0"
Root: HKA; Subkey: "Software\Classes\Feusz.Document\shell\open"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "Feusz"
Root: HKA; Subkey: "Software\Classes\Feusz.Document\shell\open\command"; ValueType: string; ValueData: """{app}\bin\feusz.exe"" ""%1"""
; Feusz' own documents open in Feusz
Root: HKA; Subkey: "Software\Classes\.fsz"; ValueType: string; ValueData: "Feusz.Document"; Flags: uninsdeletevalue uninsdeletekeyifempty
Root: HKA; Subkey: "Software\Classes\.fsz\OpenWithProgids"; ValueType: string; ValueName: "Feusz.Document"; Flags: uninsdeletevalue uninsdeletekeyifempty
Root: HKA; Subkey: "Software\Classes\.fszh5"; ValueType: string; ValueData: "Feusz.Document"; Flags: uninsdeletevalue uninsdeletekeyifempty
Root: HKA; Subkey: "Software\Classes\.fszh5\OpenWithProgids"; ValueType: string; ValueName: "Feusz.Document"; Flags: uninsdeletevalue uninsdeletekeyifempty
; Veusz' are only offered in "Open with": they stay Veusz'
; (the key before what is in it: uninstalling goes backwards)
Root: HKA; Subkey: "Software\Classes\.vsz"; Flags: uninsdeletekeyifempty
Root: HKA; Subkey: "Software\Classes\.vsz\OpenWithProgids"; ValueType: string; ValueName: "Feusz.Document"; Flags: uninsdeletevalue uninsdeletekeyifempty
Root: HKA; Subkey: "Software\Classes\.vszh5"; Flags: uninsdeletekeyifempty
Root: HKA; Subkey: "Software\Classes\.vszh5\OpenWithProgids"; ValueType: string; ValueName: "Feusz.Document"; Flags: uninsdeletevalue uninsdeletekeyifempty

[Run]
Filename: "{app}\bin\feusz.exe"; Description: "{cm:LaunchProgram,Feusz}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
; (compiled files that Python added)
Type: filesandordirs; Name: "{app}\bin\python"

[Code]
const
  UninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{#Id}_is1';
  ServerKey = 'Software\Classes\CLSID\{070e864c-12a9-4515-838f-455fc402f887}\LocalServer32';

{ Feusz was installed in this folder by this installer before }
function IsUpdate: Boolean;
var
  Folder: String;
begin
  Result := RegQueryStringValue(HKA, UninstallKey, 'Inno Setup: App Path', Folder) and
            (CompareText(RemoveBackslash(Folder), RemoveBackslash(ExpandConstant('{app}'))) = 0);
end;

{ A program that runs cannot be opened for writing }
function IsRunning(const Name: String): Boolean;
var
  Path: String;
  Stream: TFileStream;
begin
  Result := False;
  Path := ExpandConstant('{app}\bin\') + Name;
  if not FileExists(Path) then
    Exit;
  try
    Stream := TFileStream.Create(Path, fmOpenReadWrite or fmShareExclusive);
    Stream.Free;
  except
    Result := True;
  end;
end;

{ Asks until Feusz is closed; False if the user cancels, or without a user }
function FeuszIsClosed: Boolean;
var
  What: String;
begin
  Result := True;
  while Result do begin
    if IsRunning('feusz.exe') then
      What := 'Feusz is running. Save your documents and close it, then choose Retry.'
    else if IsRunning('feusz_ole.exe') then
      What := 'A Feusz plot is in use in Word, PowerPoint or another program. ' +
              'Close that program, then choose Retry.'
    else
      Exit;
    Result := SuppressibleMsgBox(What, mbError, MB_RETRYCANCEL, IDCANCEL) = IDRETRY;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  if not FeuszIsClosed then
    Result := 'Feusz is in use. Nothing was changed.';
end;

{ Office starts the server of this folder, not that of another copy }
function ServesOffice: Boolean;
var
  Command: String;
begin
  Result := RegQueryStringValue(HKCU, ServerKey, '', Command) and
            (Pos(Lowercase(ExpandConstant('{app}\bin\feusz_ole.exe')), Lowercase(Command)) > 0);
end;

procedure RunServer(const Option: String);
var
  Code: Integer;
begin
  if not Exec(ExpandConstant('{app}\bin\feusz_ole.exe'), Option, '', SW_HIDE,
              ewWaitUntilTerminated, Code) or (Code <> 0) then
    Log('feusz_ole ' + Option + ' failed');
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then begin
    if WizardIsTaskSelected('office') then
      RunServer('-regserverperuser')
    else if ServesOffice then
      RunServer('-unregserverperuser');
  end;
end;

function InitializeUninstall: Boolean;
begin
  Result := FeuszIsClosed;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if (CurUninstallStep = usUninstall) and ServesOffice then
    RunServer('-unregserverperuser');
end;
