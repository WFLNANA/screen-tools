#ifndef BuildVersion
  #error BuildVersion is required
#endif

[Setup]
AppId={{59BB9D9C-DE35-4A70-8654-6CF15B924368}
AppName=屏幕工具
AppVersion={#BuildVersion}
AppPublisher=DeskTools
DefaultDirName={localappdata}\DeskTools\App
DefaultGroupName=屏幕工具
DisableProgramGroupPage=yes
DisableDirPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
AppMutex=Local\DeskTools.ScreenDesk.5643
OutputDir={#OutputPath}
OutputBaseFilename=DeskTools-Setup-{#BuildVersion}-x64
SetupIconFile=..\..\package\app.ico
UninstallDisplayIcon={app}\Launcher.exe
Compression=lzma2
SolidCompression=yes
CloseApplications=no
RestartApplications=no
WizardStyle=modern dynamic
#ifdef HasChinese
[Languages]
Name: "chinese"; MessagesFile: "{#ChinesePath}"
#endif

[Tasks]
Name: "desktopicon"; Description: "创建桌面快捷方式"; Flags: unchecked

[Files]
Source: "{#AppStage}\*"; DestDir: "{app}\versions\{#BuildVersion}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#LauncherPath}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#HelperPath}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#InitialManifestPath}"; DestDir: "{app}\manifests"; DestName: "{#BuildVersion}.json"; Flags: ignoreversion
Source: "{#TrustPath}"; DestDir: "{app}"; DestName: "release-trust.json"; Flags: ignoreversion

[Icons]
Name: "{group}\屏幕工具"; Filename: "{app}\Launcher.exe"
Name: "{autodesktop}\屏幕工具"; Filename: "{app}\Launcher.exe"; Tasks: desktopicon

[UninstallDelete]
Type: filesandordirs; Name: "{app}\versions"
Type: files; Name: "{app}\install-state.json"
Type: files; Name: "{app}\update-ready.json"
Type: filesandordirs; Name: "{app}\..\Cache"

[Run]
Filename: "{app}\Launcher.exe"; Description: "打开屏幕工具"; Flags: postinstall skipifsilent nowait

[Code]
const
  StartupKey = 'Software\Microsoft\Windows\CurrentVersion\Run';
  StartupName = 'DeskTools.ScreenDesk';

procedure RegisterInstalledVersion;
var
  ResultCode: Integer;
  Current: String;
begin
  if (not Exec(ExpandConstant('{app}\UpdateHelper.exe'), 'register {#BuildVersion}',
               ExpandConstant('{app}'), SW_HIDE, ewWaitUntilTerminated, ResultCode)) or (ResultCode <> 0) then
    RaiseException('无法登记安装版本。请关闭正在运行的屏幕工具后重试。');
  if RegQueryStringValue(HKCU, StartupKey, StartupName, Current) then
    RegWriteStringValue(HKCU, StartupKey, StartupName, '"' + ExpandConstant('{app}\Launcher.exe') + '" --startup');
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then RegisterInstalledVersion;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Current: String;
begin
  if CurUninstallStep = usUninstall then begin
    if RegQueryStringValue(HKCU, StartupKey, StartupName, Current) and
       (Pos(Lowercase(ExpandConstant('{app}\Launcher.exe')), Lowercase(Current)) > 0) then
      RegDeleteValue(HKCU, StartupKey, StartupName);
    if (not UninstallSilent) and
       (MsgBox('同时删除插件和屏幕工具设置？截图及录像原文件独立存放。', mbConfirmation, MB_YESNO) = IDYES) then begin
      DelTree(ExpandConstant('{app}\..\Plugins'), True, True, True);
      RegDeleteKeyIncludingSubkeys(HKCU, 'Software\DeskTools\ScreenDesk');
    end;
  end;
end;
