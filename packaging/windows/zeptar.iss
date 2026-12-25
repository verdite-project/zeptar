; The Windows installer. make-installer.ps1 runs this on the package from the zip: it installs that tree and builds
; nothing. The launcher asks for the disc on the first start (docs/LAUNCHER.md).
#define AppVersion GetEnv("ZEPTAR_VERSION")
#define Stage      GetEnv("ZEPTAR_STAGE")
#define OutDir     GetEnv("ZEPTAR_OUT")
#if AppVersion == "" || Stage == "" || OutDir == ""
  #error Run packaging\windows\make-installer.ps1 rather than iscc directly.
#endif

[Setup]
; How Windows tells an upgrade of Zeptar from another program. Never change it, and never give another port this one.
AppId={{64BEC95B-83BF-4D84-873F-14805508F132}
AppName=Zeptar
AppVersion={#AppVersion}
AppPublisher=Verdite Project
AppPublisherURL=https://github.com/verdite-project/zeptar
AppUpdatesURL=https://github.com/verdite-project/zeptar/releases
; Per user, in %LOCALAPPDATA%\Programs\Zeptar: no administrator, and the launcher can update the files itself.
; Settings and saves are in %APPDATA%\zeptar, which neither an upgrade nor the uninstaller touches.
PrivilegesRequired=lowest
DefaultDirName={autopf}\Zeptar
DefaultGroupName=Zeptar
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\zeptar.exe
OutputDir={#OutDir}
OutputBaseFilename=Zeptar-{#AppVersion}-win-x64-setup
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
WizardStyle=modern
#if FileExists(AddBackslash(Stage) + "licenses\Zeptar.txt")
LicenseFile={#Stage}\licenses\Zeptar.txt
#endif

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: desktopicon; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

; An upgrade drops what the last version shipped and a new one may not.
[InstallDelete]
Type: filesandordirs; Name: "{app}\licenses"

[Files]
Source: "{#Stage}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

; The mods site's install links (zeptar://install/<id>, docs/LAUNCHER.md), as the launcher writes them at each start
; (launcher/mod_links_windows.cpp); taken away with Zeptar.
[Registry]
Root: HKCU; Subkey: "Software\Classes\zeptar"; ValueType: string; ValueName: ""; ValueData: "URL:Zeptar mod install link"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\zeptar"; ValueType: string; ValueName: "URL Protocol"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\zeptar\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: """{app}\zeptar-launcher.exe"",0"
Root: HKCU; Subkey: "Software\Classes\zeptar\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\zeptar-launcher.exe"" ""%1"""

[Icons]
Name: "{group}\Zeptar"; Filename: "{app}\zeptar-launcher.exe"
Name: "{group}\Zeptar launcher (disc, data folder, updates)"; Filename: "{app}\zeptar-launcher.exe"; Parameters: "--launcher"
Name: "{autodesktop}\Zeptar"; Filename: "{app}\zeptar-launcher.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\zeptar-launcher.exe"; Description: "{cm:LaunchProgram,Zeptar}"; Flags: nowait postinstall skipifsilent
; The launcher updating itself runs this installer silently with /ZEPTARRELAUNCH, and the new launcher starts once it
; is done (launcher/installation_windows.cpp).
Filename: "{app}\zeptar-launcher.exe"; Flags: nowait; Check: RelaunchAsked

[Code]
function RelaunchAsked: Boolean;
var
  I: Integer;
begin
  Result := False;
  for I := 1 to ParamCount do
    if CompareText(ParamStr(I), '/ZEPTARRELAUNCH') = 0 then
      Result := True;
end;
