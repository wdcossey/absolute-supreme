; Absolute Supreme installer (Inno Setup 6). Built by deploy\package.ps1 -Installer from the staged
; player package (the same files as the zip, except the readme); never contains any of the game's own files.
;
;   ISCC.exe /DStageDir=<staged package folder> /DReadme=<installer readme> /DAppVersion=<version> /O<output folder> absolute-supreme.iss
;
; It installs into an existing game folder (the one with Supreme.exe) and only adds files there; the
; uninstaller removes exactly what it added (an existing Supreme.ini is kept).

#ifndef StageDir
  #error Pass /DStageDir=<staged package folder>
#endif
#ifndef Readme
  #error Pass /DReadme=<installer readme>
#endif
#ifndef AppVersion
  #define AppVersion "dev"
#endif

[Setup]
AppId={{6F0E5D3A-2C4B-4B8E-9A61-5B1D7C3E8F20}
AppName=Absolute Supreme
AppVersion={#AppVersion}
AppVerName=Absolute Supreme {#AppVersion}
AppPublisher=wdcossey
AppPublisherURL=https://github.com/wdcossey/absolute-supreme
; The game folder: found from the usual places in InitializeWizard, or chosen by the player.
DefaultDirName={autopf32}\Supreme Snowboarding
AppendDefaultDirName=no
DirExistsWarning=no
UsePreviousAppDir=yes
; Always show the folder page, also on an update or re-run (the default, auto, hides it once a previous
; install is found): the found folder is only a suggestion and the player can always change it.
DisableDirPage=no
DisableProgramGroupPage=yes
; The uninstaller's own files go in a folder of their own, so the game folder stays tidy.
UninstallFilesDir={app}\Absolute-Supreme-Uninstall
UninstallDisplayName=Absolute Supreme {#AppVersion} (Supreme Snowboarding fixes)
; Game folders under Program Files need it; the player can choose "only for me" otherwise.
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
OutputBaseFilename=absolute-supreme-{#AppVersion}-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x86compatible
InfoBeforeFile={#Readme}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Types]
Name: "full"; Description: "Everything (recommended)"
Name: "core"; Description: "Without the faster geometry code"
Name: "custom"; Description: "Choose"; Flags: iscustom

[Components]
Name: "core"; Description: "Absolute Supreme: start-up crash fix, Vulkan and Direct3D 9 renderers, widescreen, gamepad in the menus, no CD needed"; Types: full core custom; Flags: fixed
Name: "srvp"; Description: "Faster geometry code (srVP_Modern.dll): used automatically; helps most on a Mac or Linux"; Types: full

[Files]
Source: "{#StageDir}\dinput.dll"; DestDir: "{app}"; Components: core; Flags: ignoreversion
Source: "{#StageDir}\Supreme.asi"; DestDir: "{app}"; Components: core; Flags: ignoreversion
; The player's settings survive an update; a fresh install gets the defaults. A Check (not
; onlyifdoesntexist) so that a skipped file is never registered for uninstall either.
Source: "{#StageDir}\Supreme.ini"; DestDir: "{app}"; Components: core; Check: NotInGameFolder('Supreme.ini')
Source: "{#Readme}"; DestDir: "{app}"; DestName: "Absolute-Supreme-README.txt"; Components: core; Flags: ignoreversion
Source: "{#StageDir}\licenses\*"; DestDir: "{app}\licenses"; Components: core; Flags: ignoreversion recursesubdirs
Source: "{#StageDir}\srVP_Modern.dll"; DestDir: "{app}"; Components: srvp; Flags: ignoreversion
Source: "{#StageDir}\srDD_Vulkan.dll"; DestDir: "{app}"; Components: core; Flags: ignoreversion
Source: "{#StageDir}\srDD_D3D9.dll"; DestDir: "{app}"; Components: core; Flags: ignoreversion

[INI]
; An update from a version with dxwrapper: DirectX7 was the default then and needed it.
Filename: "{app}\Supreme.ini"; Section: "Display"; Key: "Renderer"; String: "Vulkan"; Check: HadDxWrapperAndDirectX7

[InstallDelete]
; An update that leaves a component out removes the copy an earlier install put there.
Type: files; Name: "{app}\srVP_Modern.dll"; Components: not srvp
; dxwrapper is no longer used. Its settings file stays, in case the player changed it.
Type: files; Name: "{app}\ddraw.dll"; Check: HadDxWrapper
Type: files; Name: "{app}\dxwrapper.dll"; Check: HadDxWrapper

[UninstallDelete]
; Logs and screenshots our files wrote. The game's own files (rd_config.txt included) stay.
Type: files; Name: "{app}\Supreme.log"
Type: files; Name: "{app}\Supreme-loader.log"
Type: files; Name: "{app}\dxwrapper-supreme.log"
Type: files; Name: "{app}\srDD_Vulkan.log"
Type: files; Name: "{app}\srDD_D3D9.log"
Type: files; Name: "{app}\srVP_Modern.log"

[Code]
function IsGameFolder(const Dir: String): Boolean;
begin
  Result := FileExists(AddBackslash(Dir) + 'Supreme.exe');
end;

function NotInGameFolder(const Name: String): Boolean;
begin
  Result := not FileExists(ExpandConstant('{app}\') + Name);
end;

// Noted before anything is installed or deleted: whether an earlier version with dxwrapper is there
// (dxwrapper.dll shows that ddraw.dll is dxwrapper's, not something of the player's).
var
  FoundDxWrapper, FoundDirectX7: Boolean;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then
  begin
    FoundDxWrapper := FileExists(ExpandConstant('{app}\dxwrapper.dll'));
    FoundDirectX7 := CompareText(Trim(GetIniString('Display', 'Renderer', '', ExpandConstant('{app}\Supreme.ini'))),
                                 'DirectX7') = 0;
  end;
end;

function HadDxWrapper(): Boolean;
begin
  Result := FoundDxWrapper;
end;

function HadDxWrapperAndDirectX7(): Boolean;
begin
  Result := FoundDxWrapper and FoundDirectX7;
end;

// The game's installer and the 1.035 update record the game folder as SUPREME_IDIR under
// HKCU\Housemarque\Installer (no Software\ in front), next to SUPREME_INSTALLED = 1 and
// SUPREME_VERSION = 11. Checked on a real install: nothing under HKLM, HKCR or Software\.
// The value is only used if it really holds Supreme.exe, and only as the suggested folder.
// (Elevated with another account's password, HKCU is that account's; the usual places and the
// folder page are the fallback.)
function GameFolderFromRegistry(var Dir: String): Boolean;
begin
  Result := RegQueryStringValue(HKCU, 'Housemarque\Installer', 'SUPREME_IDIR', Dir) and
            IsGameFolder(RemoveBackslashUnlessRoot(Dir));
  if Result then
    Dir := RemoveBackslashUnlessRoot(Dir);
end;

procedure InitializeWizard();
var
  Candidates: array of String;
  Dir: String;
  I: Integer;
begin
  // A previous Absolute Supreme install (Inno remembers its folder), then the game's own record.
  if IsGameFolder(WizardDirValue) then Exit;
  if GameFolderFromRegistry(Dir) then
  begin
    WizardForm.DirEdit.Text := Dir;
    Exit;
  end;
  // Otherwise, the usual places (the game's installer let players pick any folder).
  SetArrayLength(Candidates, 8);
  Candidates[0] := 'C:\Games\Supreme';
  Candidates[1] := 'C:\Games\Supreme Snowboarding';
  Candidates[2] := ExpandConstant('{autopf32}\Supreme Snowboarding');
  Candidates[3] := ExpandConstant('{autopf32}\Housemarque\Supreme Snowboarding');
  Candidates[4] := ExpandConstant('{autopf32}\Supreme');
  Candidates[5] := ExpandConstant('{autopf32}\Boarder Zone');
  Candidates[6] := 'C:\Supreme';
  Candidates[7] := 'C:\Games\Boarder Zone';
  for I := 0 to GetArrayLength(Candidates) - 1 do
    if IsGameFolder(Candidates[I]) then
    begin
      WizardForm.DirEdit.Text := Candidates[I];
      Exit;
    end;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (CurPageID = wpSelectDir) and not IsGameFolder(WizardDirValue) then
  begin
    MsgBox('This folder has no Supreme.exe in it.' #13#10#13#10 +
           'Choose the folder Supreme Snowboarding is installed in (the one with Supreme.exe). ' +
           'Install the game from your CD and the 1.035 update first.', mbError, MB_OK);
    Result := False;
  end;
end;
