; SampleLens installer: desktop app (Space-bar preview in File Explorer) + VST3
#define AppName "SampleLens"
#define AppVersion "1.0.0"
#define Root ".."
#define Built "..\..\build\SampleLens_artefacts\Release"

[Setup]
AppId={{6E2B7B1C-3B5E-4C8E-9A51-5A4D2E8F1C77}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=SampleLens
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
OutputDir=Output
OutputBaseFilename=SampleLens-{#AppVersion}-Windows-Setup
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayIcon={app}\SampleLens.exe
CloseApplications=yes
InfoAfterFile={#Root}\installer\AfterInstall.txt

[Tasks]
Name: "startup"; Description: "Start with Windows (needed for Space-bar preview in File Explorer)"; GroupDescription: "Options:"
Name: "contextmenu"; Description: "Add ""Preview with SampleLens"" to the right-click menu of audio files"; GroupDescription: "Options:"
Name: "vst3"; Description: "Install the VST3 plug-in (for FL Studio and other DAWs)"; GroupDescription: "Options:"
Name: "desktopicon"; Description: "Desktop shortcut"; GroupDescription: "Options:"; Flags: unchecked

[Files]
Source: "{#Built}\Standalone\SampleLens.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Built}\VST3\SampleLens.vst3\*"; DestDir: "{commoncf64}\VST3\SampleLens.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs; Tasks: vst3

[Icons]
Name: "{group}\SampleLens"; Filename: "{app}\SampleLens.exe"
Name: "{autodesktop}\SampleLens"; Filename: "{app}\SampleLens.exe"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "SampleLens"; ValueData: """{app}\SampleLens.exe"" --tray"; Flags: uninsdeletevalue; Tasks: startup
; right-click "Preview with SampleLens" on audio files
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.wav\shell\SampleLens"; ValueType: string; ValueName: ""; ValueData: "Preview with SampleLens"; Flags: uninsdeletekey; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.wav\shell\SampleLens"; ValueType: string; ValueName: "Icon"; ValueData: "{app}\SampleLens.exe"; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.wav\shell\SampleLens\command"; ValueType: string; ValueName: ""; ValueData: """{app}\SampleLens.exe"" ""%1"""; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.aif\shell\SampleLens"; ValueType: string; ValueName: ""; ValueData: "Preview with SampleLens"; Flags: uninsdeletekey; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.aif\shell\SampleLens"; ValueType: string; ValueName: "Icon"; ValueData: "{app}\SampleLens.exe"; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.aif\shell\SampleLens\command"; ValueType: string; ValueName: ""; ValueData: """{app}\SampleLens.exe"" ""%1"""; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.aiff\shell\SampleLens"; ValueType: string; ValueName: ""; ValueData: "Preview with SampleLens"; Flags: uninsdeletekey; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.aiff\shell\SampleLens"; ValueType: string; ValueName: "Icon"; ValueData: "{app}\SampleLens.exe"; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.aiff\shell\SampleLens\command"; ValueType: string; ValueName: ""; ValueData: """{app}\SampleLens.exe"" ""%1"""; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.flac\shell\SampleLens"; ValueType: string; ValueName: ""; ValueData: "Preview with SampleLens"; Flags: uninsdeletekey; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.flac\shell\SampleLens"; ValueType: string; ValueName: "Icon"; ValueData: "{app}\SampleLens.exe"; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.flac\shell\SampleLens\command"; ValueType: string; ValueName: ""; ValueData: """{app}\SampleLens.exe"" ""%1"""; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.ogg\shell\SampleLens"; ValueType: string; ValueName: ""; ValueData: "Preview with SampleLens"; Flags: uninsdeletekey; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.ogg\shell\SampleLens"; ValueType: string; ValueName: "Icon"; ValueData: "{app}\SampleLens.exe"; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.ogg\shell\SampleLens\command"; ValueType: string; ValueName: ""; ValueData: """{app}\SampleLens.exe"" ""%1"""; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.mp3\shell\SampleLens"; ValueType: string; ValueName: ""; ValueData: "Preview with SampleLens"; Flags: uninsdeletekey; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.mp3\shell\SampleLens"; ValueType: string; ValueName: "Icon"; ValueData: "{app}\SampleLens.exe"; Tasks: contextmenu
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.mp3\shell\SampleLens\command"; ValueType: string; ValueName: ""; ValueData: """{app}\SampleLens.exe"" ""%1"""; Tasks: contextmenu

[Run]
Filename: "{app}\SampleLens.exe"; Description: "Start SampleLens now"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{cmd}"; Parameters: "/C taskkill /IM SampleLens.exe /F"; Flags: runhidden; RunOnceId: "KillSampleLens"

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\SampleLens.vst3"
