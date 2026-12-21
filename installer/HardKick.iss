; Instalador de HardKick para Windows (Inno Setup 6).
; Se compila automaticamente con .github/workflows/build-windows.yml, o a mano:
;   iscc installer\HardKick.iss   (despues de compilar con build_windows.bat)
#define AppName "HardKick"
#define AppVersion "1.4"
#define BuildDir "..\build\HardKick_artefacts\Release"

[Setup]
AppId={{6B1F1D3A-3C0E-4E57-9F0B-48A1C7A2D9E1}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=HardKick
DefaultDirName={autopf}\HardKick
DefaultGroupName=HardKick
DisableProgramGroupPage=yes
OutputDir=..\dist
OutputBaseFilename=HardKick-Setup
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayName={#AppName}

[Types]
Name: "full"; Description: "Instalacion completa (VST3 + Standalone)"
Name: "vst3only"; Description: "Solo plugin VST3"
Name: "custom"; Description: "Personalizada"; Flags: iscustom

[Components]
Name: "vst3"; Description: "Plugin VST3 (carpeta comun VST3)"; Types: full vst3only custom; Flags: fixed
Name: "standalone"; Description: "Aplicacion Standalone + acceso directo"; Types: full custom

[Files]
Source: "{#BuildDir}\VST3\HardKick.vst3\*"; DestDir: "{commoncf64}\VST3\HardKick.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#BuildDir}\Standalone\HardKick.exe"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion

[Icons]
Name: "{group}\HardKick"; Filename: "{app}\HardKick.exe"; Components: standalone
Name: "{autodesktop}\HardKick"; Filename: "{app}\HardKick.exe"; Components: standalone; Tasks: desktopicon

[Tasks]
Name: "desktopicon"; Description: "Crear icono en el escritorio"; Components: standalone

[Run]
Filename: "{app}\HardKick.exe"; Description: "Abrir HardKick"; Flags: nowait postinstall skipifsilent; Components: standalone
