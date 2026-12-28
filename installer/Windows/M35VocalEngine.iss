; M35 Vocal Engine - Inno Setup 6
; Build the VST3 first, then run: iscc installer\Windows\M35VocalEngine.iss
#define MyAppName "M35 Vocal Engine"
#define MyAppVersion "1.0.3"
#define MyAppPublisher "M35"
#define MyAppId "{{7E4C0E35-3500-4C35-A35E-35C0FFEE0001}}"

[Setup]
AppId={#MyAppId}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
OutputDir=..\..\dist
OutputBaseFilename=M35-Vocal-Engine-Setup-Win64
Compression=lzma
SolidCompression=yes
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
PrivilegesRequired=admin
WizardStyle=modern

[Files]
; Adjust build-windows if your CMake binary directory has another name.
Source: "..\..\build-windows\M35VocalEngine_artefacts\Release\VST3\M35 Vocal Engine.vst3\*"; DestDir: "{app}\M35 Vocal Engine.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
; FL Studio scans the standard VST3 folder, not the application folder.
Source: "..\..\build-windows\M35VocalEngine_artefacts\Release\VST3\M35 Vocal Engine.vst3\*"; DestDir: "{commonpf}\VST3\M35 Vocal Engine.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\..\Presets\*"; DestDir: "{app}\Presets"; Flags: recursesubdirs createallsubdirs
Source: "..\..\Samples\*"; DestDir: "{app}\Samples"; Flags: recursesubdirs createallsubdirs
Source: "..\..\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\THIRD_PARTY.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\docs\*"; DestDir: "{app}\docs"; Flags: recursesubdirs createallsubdirs
