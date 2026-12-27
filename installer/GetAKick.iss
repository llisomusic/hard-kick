; Instalador de GetAKick (antes HardKick) para Windows (Inno Setup 6).
; Se compila automaticamente con .github/workflows/build-windows.yml, o a mano:
;   iscc installer\GetAKick.iss   (despues de compilar con build_windows.bat)
#define AppName "GetAKick"
#define AppVersion "1.4"
#define BuildDir "..\build\HardKick_artefacts\Release"

[Setup]
AppId={{6B1F1D3A-3C0E-4E57-9F0B-48A1C7A2D9E1}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=GetAKick
DefaultDirName={autopf}\GetAKick
DefaultGroupName=GetAKick
DisableProgramGroupPage=yes
OutputDir=..\dist
OutputBaseFilename=GetAKick-Setup
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayName={#AppName}

[InstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\HardKick.vst3"
Type: files; Name: "{app}\HardKick.exe"
Type: files; Name: "{group}\HardKick.lnk"
Type: files; Name: "{autodesktop}\HardKick.lnk"

[Types]
Name: "full"; Description: "Instalacion completa (VST3 + Standalone)"
Name: "vst3only"; Description: "Solo plugin VST3"
Name: "custom"; Description: "Personalizada"; Flags: iscustom

[Components]
Name: "vst3"; Description: "Plugin VST3 (carpeta comun VST3)"; Types: full vst3only custom; Flags: fixed
Name: "standalone"; Description: "Aplicacion Standalone + acceso directo"; Types: full custom

[Files]
Source: "{#BuildDir}\VST3\GetAKick.vst3\*"; DestDir: "{commoncf64}\VST3\GetAKick.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#BuildDir}\Standalone\GetAKick.exe"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion

[Icons]
Name: "{group}\GetAKick"; Filename: "{app}\GetAKick.exe"; Components: standalone
Name: "{autodesktop}\GetAKick"; Filename: "{app}\GetAKick.exe"; Components: standalone; Tasks: desktopicon

[Tasks]
Name: "desktopicon"; Description: "Crear icono en el escritorio"; Components: standalone

[Run]
Filename: "{app}\GetAKick.exe"; Description: "Abrir GetAKick"; Flags: nowait postinstall skipifsilent; Components: standalone
