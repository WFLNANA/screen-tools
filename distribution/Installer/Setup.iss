#ifndef BuildVersion
  #error BuildVersion is required
#endif
#ifndef ChinesePath
  #define ChinesePath "compiler:Languages\ChineseSimplified.isl"
#endif

[Setup]
AppId={{59BB9D9C-DE35-4A70-8654-6CF15B924368}
AppName=简助手
AppVersion={#BuildVersion}
AppPublisher=简助手
DefaultDirName={localappdata}\简助手
DefaultGroupName=简助手
DisableProgramGroupPage=yes
DisableDirPage=no
UsePreviousGroup=no
ShowLanguageDialog=no
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
AppMutex=Local\DeskTools.ScreenDesk.5643
OutputDir={#OutputPath}
OutputBaseFilename=DeskTools-Setup-{#BuildVersion}-x64
SetupIconFile=..\..\package\app.ico
UninstallDisplayIcon={app}\简助手.exe
VersionInfoProductName=简助手
VersionInfoDescription=简助手安装程序
VersionInfoVersion={#BuildVersion}
Compression=lzma2
SolidCompression=yes
CloseApplications=no
RestartApplications=no
WizardStyle=modern dynamic
[Languages]
Name: "chinese"; MessagesFile: "{#ChinesePath}"

[Tasks]
Name: "desktopicon"; Description: "创建桌面快捷方式"; Flags: unchecked

[Files]
Source: "{#AppStage}\*"; DestDir: "{app}\versions\{#BuildVersion}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#LauncherPath}"; DestDir: "{app}"; DestName: "简助手.exe"; Flags: ignoreversion
Source: "{#HelperPath}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#InitialManifestPath}"; DestDir: "{app}\manifests"; DestName: "{#BuildVersion}.json"; Flags: ignoreversion
Source: "{#TrustPath}"; DestDir: "{app}"; DestName: "release-trust.json"; Flags: ignoreversion

[Icons]
Name: "{group}\简助手"; Filename: "{app}\简助手.exe"
Name: "{autodesktop}\简助手"; Filename: "{app}\简助手.exe"; Tasks: desktopicon

[UninstallDelete]
Type: filesandordirs; Name: "{app}\versions"
Type: files; Name: "{app}\install-state.json"
Type: files; Name: "{app}\update-ready.json"

[Run]
Filename: "{app}\简助手.exe"; Description: "打开简助手"; Flags: postinstall skipifsilent nowait

[Code]
const
  StartupKey = 'Software\Microsoft\Windows\CurrentVersion\Run';
  StartupName = 'DeskTools.ScreenDesk';

function DataDirectory: String;
begin
  if CompareText(ExpandConstant('{app}'), ExpandConstant('{localappdata}\DeskTools\App')) = 0 then
    Result := ExpandConstant('{localappdata}\DeskTools')
  else
    Result := ExpandConstant('{app}\Data');
end;

procedure RegisterInstalledVersion;
var
  ResultCode: Integer;
  Current: String;
begin
  if (not Exec(ExpandConstant('{app}\UpdateHelper.exe'), 'register {#BuildVersion}',
               ExpandConstant('{app}'), SW_HIDE, ewWaitUntilTerminated, ResultCode)) or (ResultCode <> 0) then
    RaiseException('无法登记安装版本。请关闭正在运行的简助手后重试。');
  if RegQueryStringValue(HKCU, StartupKey, StartupName, Current) then
    RegWriteStringValue(HKCU, StartupKey, StartupName, '"' + ExpandConstant('{app}\简助手.exe') + '" --startup');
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
       (Pos(Lowercase(ExpandConstant('{app}\简助手.exe')), Lowercase(Current)) > 0) then
      RegDeleteValue(HKCU, StartupKey, StartupName);
    DelTree(AddBackslash(DataDirectory) + 'Cache', True, True, True);
    if (not UninstallSilent) and
       (TaskDialogMsgBox('是否保留插件和简助手设置？',
         '截图及录像原文件独立存放。', mbConfirmation, MB_YESNO, ['保留', '删除插件和设置'], 0) = IDNO) then begin
      DelTree(AddBackslash(DataDirectory) + 'Plugins', True, True, True);
      RegDeleteKeyIncludingSubkeys(HKCU, 'Software\DeskTools\ScreenDesk');
    end;
  end;
end;
