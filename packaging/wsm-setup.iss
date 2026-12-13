; Build with ISCC /DMyAppVersion="<version>" [/DStageDir="..."] wsm-setup.iss
; No default: a default drifted from CMakeLists.txt after a version bump (L-16).
#ifndef MyAppVersion
  #error Pass /DMyAppVersion=<version in CMakeLists.txt>; packaging/build-release.ps1 -Iscc does
#endif
#ifndef AppIdValue
  #define AppIdValue "{{8E18E157-9E51-412E-89D5-F093BC18D596}"
#endif
#ifndef StageDir
  #define StageDir SourcePath + "..\dist\Hermit-" + MyAppVersion + "-win64"
#endif
#ifndef OutputName
  #define OutputName "Hermit-Setup-" + MyAppVersion
#endif

[Setup]
AppId={#AppIdValue}
AppName=Hermit
AppVersion={#MyAppVersion}
AppPublisher=xzZero
AppPublisherURL=https://github.com/xzZero/Hermit
AppSupportURL=https://github.com/xzZero/Hermit/issues
AppUpdatesURL=https://github.com/xzZero/Hermit/releases
DefaultDirName={localappdata}\Programs\Hermit
DefaultGroupName=Hermit
UsePreviousAppDir=yes
DisableProgramGroupPage=yes
DisableReadyPage=no
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#SourcePath}..\dist
OutputBaseFilename={#OutputName}
SetupIconFile={#SourcePath}..\assets\brand\hermit.ico
UninstallDisplayIcon={app}\bin\HermitManager.exe
Compression=lzma2/fast
SolidCompression=yes
WizardStyle=modern
; Do not let Restart Manager shut down a VM or restart an old daemon mid-upgrade.
CloseApplications=no
RestartApplications=no

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#SourcePath}user-path.ps1"; DestDir: "{app}\setup"; Flags: ignoreversion

[UninstallDelete]
; The Manager's WebView2 profile and the socket folders only (owner decision 2026-12-10). logs\ and runtime\config\ are
; user data and stay (L-06); packaging-tests.ps1 checks these are the only entries.
Type: filesandordirs; Name: "{app}\cache\webview2"
; The runtime's socket folders (recreated at every start; nothing of value).
Type: filesandordirs; Name: "{localappdata}\Hermit\s"

#ifndef UpgradeSmokeTest
[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional shortcuts:"; Flags: unchecked
[Icons]
Name: "{autoprograms}\Hermit"; Filename: "{app}\bin\HermitManager.exe"; WorkingDir: "{app}\bin"
Name: "{autodesktop}\Hermit"; Filename: "{app}\bin\HermitManager.exe"; WorkingDir: "{app}\bin"; Tasks: desktopicon
[Run]
Filename: "{app}\bin\HermitManager.exe"; Description: "Launch Hermit"; Flags: nowait postinstall skipifsilent unchecked; Check: not FromHermitUpdate
; Started by Hermit's updater (/HERMITUPDATE=1): Hermit was running, so open it again by default.
Filename: "{app}\bin\HermitManager.exe"; Description: "Launch Hermit"; Flags: nowait postinstall skipifsilent; Check: FromHermitUpdate
#endif

[Code]
var
  ConfirmedDirectory: String;
  RegisteredDirectory: String;

// Hermit's updater starts the installer with /HERMITUPDATE=1 (src/wsm-runtime/src/updater.cpp).
function FromHermitUpdate: Boolean;
begin
  Result := ExpandConstant('{param:HERMITUPDATE|0}') = '1';
end;

function NormalPath(Path: String): String;
begin
  Result := Lowercase(RemoveBackslashUnlessRoot(ExpandFileName(Path)));
end;

function ExistingInstallation: Boolean;
begin
  Result := FileExists(ExpandConstant('{app}\bin\hermitd.exe')) or
    FileExists(ExpandConstant('{app}\bin\HermitManager.exe')) or
    FileExists(ExpandConstant('{app}\bin\hermitd.exe')) or
    FileExists(ExpandConstant('{app}\bin\HermitManager.exe')) or
    ((RegisteredDirectory <> '') and
     (NormalPath(RegisteredDirectory) = NormalPath(ExpandConstant('{app}'))));
end;

procedure InitializeWizard;
var
  Key, Id: String;
begin
  Id := '{#AppIdValue}';
  StringChangeEx(Id, '{{', '{', True);
  Key := 'Software\Microsoft\Windows\CurrentVersion\Uninstall\' + Id + '_is1';
  if not RegQueryStringValue(HKCU, Key, 'Inno Setup: App Path', RegisteredDirectory) then
    RegQueryStringValue(HKLM, Key, 'Inno Setup: App Path', RegisteredDirectory);
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if CurPageID <> wpReady then exit;
  if (RegisteredDirectory <> '') and
     (NormalPath(RegisteredDirectory) <> NormalPath(ExpandConstant('{app}'))) then begin
    SuppressibleMsgBox('Hermit is already installed at ' + RegisteredDirectory + '.' + #13#10 +
      'Update that installation to keep using its macOS runtime and avoid running conflicting copies.',
      mbError, MB_OK, IDOK);
    Result := False;
    exit;
  end;
  if ExistingInstallation and (ConfirmedDirectory <> NormalPath(ExpandConstant('{app}'))) then begin
    if WizardSilent then
      Result := ExpandConstant('{param:UPGRADE|0}') = '1'
    else
      Result := MsgBox('An existing Hermit installation was found.' + #13#10#13#10 +
        'Update or repair it by replacing its program files?' + #13#10#13#10 +
        'Your macOS runtime, installed Mac apps, passwords and settings will be kept.' + #13#10 +
        'Hermit Manager and its background service will close during the update. Stop the macOS runtime in Hermit Settings first.',
        mbConfirmation, MB_YESNO or MB_DEFBUTTON1) = IDYES;
    if Result then ConfirmedDirectory := NormalPath(ExpandConstant('{app}'));
  end;
end;

function FileInUse(const FileName: String): Boolean;
var
  Stream: TFileStream;
begin
  Result := False;
  if not FileExists(FileName) then exit;
  try
    Stream := TFileStream.Create(FileName, fmOpenReadWrite or fmShareDenyNone);
    Stream.Free;
  except
    Result := True;
  end;
end;

function CloseInstalledPrograms: Boolean;
var
  Locator, Services, Processes, Process: Variant;
  I, Code: Integer;
  FileName, TargetBin: String;
begin
  Result := False;
  TargetBin := NormalPath(ExpandConstant('{app}\bin')) + '\';
  try
    Locator := CreateOleObject('WbemScripting.SWbemLocator');
    Services := Locator.ConnectServer('', 'root\CIMV2');
    Processes := Services.ExecQuery('SELECT ExecutablePath, ProcessId FROM Win32_Process WHERE ' +
      'Name="hermitd.exe" OR Name="HermitManager.exe" OR Name="hermitdbg.exe" OR Name="hermitlaunch.exe" OR Name="hmt.exe"');
    for I := 0 to Processes.Count - 1 do begin
      Process := Processes.ItemIndex(I);
      if not VarIsNull(Process.ExecutablePath) then begin
        FileName := NormalPath(Process.ExecutablePath);
        if (FileName = TargetBin + 'hermitd.exe') or
           (FileName = TargetBin + 'hermitmanager.exe') or
           (FileName = TargetBin + 'hermitdbg.exe') or
           (FileName = TargetBin + 'hermitlaunch.exe') or
           (FileName = TargetBin + 'hmt.exe') then begin
          Log('Closing this installation''s Hermit program: ' + FileName);
          Code := Process.Terminate(0);
          if Code <> 0 then exit;
        end;
      end;
    end;
    Result := True;
  except
    Log('Could not close Hermit programs automatically: ' + GetExceptionMessage);
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  I: Integer;
begin
  Result := '';
  if not ExistingInstallation then exit;
  if ConfirmedDirectory <> NormalPath(ExpandConstant('{app}')) then begin
    Result := 'The update was not confirmed. Existing files have not been replaced.';
    exit;
  end;
  if FileInUse(ExpandConstant('{app}\runtime\reims-ctl\qemu\current\bin\qemu-system-x86_64.exe')) or
     FileInUse(ExpandConstant('{app}\runtime\reims-ctl\qemu\current\bin\qemu-system-x86_64w.exe')) or
     FileInUse(ExpandConstant('{app}\runtime\reims-ctl\qemu\current\bin\qemu-img.exe')) or
     FileInUse(ExpandConstant('{app}\cache\cargo\bin\reims-ctl.exe')) or
     FileInUse(ExpandConstant('{app}\cache\cargo\bin\reims-util.exe')) then begin
    Result := 'The macOS runtime or its installation is still running. Save your Mac documents, stop macOS in Hermit Settings and close setup, then try again. Nothing has been replaced.';
    exit;
  end;
  if not CloseInstalledPrograms then begin
    Result := 'Close Hermit Manager and its background service, then try again. Nothing has been replaced.';
    exit;
  end;
  for I := 0 to 19 do begin
    if not FileInUse(ExpandConstant('{app}\bin\hermitd.exe')) and
       not FileInUse(ExpandConstant('{app}\bin\HermitManager.exe')) and
       not FileInUse(ExpandConstant('{app}\bin\hermitdbg.exe')) and
       not FileInUse(ExpandConstant('{app}\bin\hermitlaunch.exe')) and
       not FileInUse(ExpandConstant('{app}\bin\hmt.exe')) then exit;
    Sleep(100);
  end;
  Result := 'Hermit is still closing. Please try again in a moment. Nothing has been replaced.';
end;

// bin\ on the user PATH, so `hmt` (and the 0.3.x alias `hermit`) works from any new console. user-path.ps1 touches only
// this entry and broadcasts WM_SETTINGCHANGE (tested in packaging\tests\packaging-tests.ps1).
// A failure does not stop setup, but it is logged and shown (L-809).
procedure EditUserPath(const Action: String);
var
  Code: Integer;
  Ok: Boolean;
  Dir: String;
begin
  Dir := ExpandConstant('{app}\bin');
  Ok := Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
    '-NoProfile -NonInteractive -ExecutionPolicy Bypass -File "' + ExpandConstant('{app}\setup\user-path.ps1') +
    '" -Action ' + Action + ' -Dir "' + Dir + '"', '', SW_HIDE, ewWaitUntilTerminated, Code);
  if Ok and (Code = 0) then begin
    Log('User PATH ' + Action + ' done for ' + Dir);
    exit;
  end;
  if not Ok then Code := -1;
  Log('WARNING: user PATH ' + Action + ' failed (code ' + IntToStr(Code) + ') for ' + Dir);
  if Action = 'Add' then
    SuppressibleMsgBox('Hermit is installed, but its folder could not be added to your PATH (code ' + IntToStr(Code) + ').' + #13#10 +
      'To use the hmt command, add this folder to your user PATH yourself:' + #13#10 + Dir,
      mbInformation, MB_OK, IDOK)
  else
    SuppressibleMsgBox('Hermit could not remove its folder from your PATH (code ' + IntToStr(Code) + ').' + #13#10 +
      'You can remove this entry from your user PATH yourself:' + #13#10 + Dir,
      mbInformation, MB_OK, IDOK);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then EditUserPath('Add');
end;

// What hermitd itself registered for this install: the "Start with Windows" Run value and the
// .dmg/.pkg/.app file types (Settings options). Only values that name this install's bin folder
// are removed, and an extension still pointing at Hermit's ProgId goes back to its earlier owner.
procedure RemoveOwnRegistrations;
var
  Value, Bin, Previous: String;
  Ext: array[0..2] of String;
  Prog: array[0..2] of String;
  I: Integer;
begin
  Bin := Lowercase(ExpandConstant('{app}\bin\'));
  if RegQueryStringValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'Hermit', Value) and
     (Pos(Bin, Lowercase(Value)) > 0) then
    RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'Hermit');
  Ext[0] := '.dmg'; Prog[0] := 'Hermit.MacDiskImage';
  Ext[1] := '.pkg'; Prog[1] := 'Hermit.MacPackage';
  Ext[2] := '.app'; Prog[2] := 'Hermit.MacAppBundle';
  for I := 0 to 2 do begin
    if RegQueryStringValue(HKCU, 'Software\Classes\' + Prog[I] + '\shell\open\command', '', Value) and
       (Pos(Bin, Lowercase(Value)) > 0) then begin
      // hermitd saved the extension's earlier owner (e.g. another app's ProgId): give it back.
      if not RegQueryStringValue(HKCU, 'Software\Classes\' + Prog[I], 'HermitPrevious', Previous) then Previous := '';
      RegDeleteKeyIncludingSubkeys(HKCU, 'Software\Classes\' + Prog[I]);
      if RegQueryStringValue(HKCU, 'Software\Classes\' + Ext[I], '', Value) and (Value = Prog[I]) then begin
        if Previous <> '' then RegWriteStringValue(HKCU, 'Software\Classes\' + Ext[I], '', Previous)
        else RegDeleteValue(HKCU, 'Software\Classes\' + Ext[I], '');
      end;
    end;
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then begin
    EditUserPath('Remove');
    RemoveOwnRegistrations;
  end;
end;

function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo,
  MemoComponentsInfo, MemoGroupInfo, MemoTasksInfo: String): String;
begin
  Result := MemoDirInfo;
  if ExistingInstallation then
    Result := 'Update/repair existing Hermit program files.' + NewLine +
      'Keep the macOS runtime, Mac apps and settings.' + NewLine + NewLine + Result;
  Result := Result + NewLine + MemoGroupInfo + NewLine + MemoTasksInfo;
end;
