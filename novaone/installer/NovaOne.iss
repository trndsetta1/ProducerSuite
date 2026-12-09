; NOVA ONE installer: synth (VST3 + stand-alone app) and the five FX pedal plug-ins
#define AppName "NOVA ONE"
#define AppVersion "1.0.0"
#define Root ".."
#define B "..\..\build"

[Setup]
AppId={{9B1F7C2E-55A1-4E7B-9D0F-3C8E6A2B4D19}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=NOVA Audio
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
OutputDir=Output
OutputBaseFilename=NOVA-ONE-{#AppVersion}-Windows-Setup
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayIcon={app}\NOVA ONE.exe
CloseApplications=yes
InfoAfterFile={#Root}\installer\AfterInstall.txt

[Types]
Name: "full"; Description: "Everything (recommended)"
Name: "custom"; Description: "Choose components"; Flags: iscustom

[Components]
Name: "synth"; Description: "NOVA ONE synth (VST3)"; Types: full custom; Flags: fixed
Name: "app"; Description: "NOVA ONE stand-alone app"; Types: full
Name: "fx"; Description: "FX pedals as separate plug-ins (SAT-77, FlutterFLX, DualWave, DUB-09, Afterglow)"; Types: full

[Tasks]
Name: "desktopicon"; Description: "Desktop shortcut for the stand-alone app"; GroupDescription: "Options:"; Components: app; Flags: unchecked

[Dirs]
Name: "{userdocs}\NOVA ONE\Presets"
Name: "{userdocs}\NOVA ONE\MIDI"
Name: "{userdocs}\NOVA ONE\Samples"

[Files]
Source: "{#B}\NovaOne_artefacts\Release\VST3\NOVA ONE.vst3\*"; DestDir: "{commoncf64}\VST3\NOVA ONE.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: synth
Source: "{#B}\NovaOne_artefacts\Release\Standalone\NOVA ONE.exe"; DestDir: "{app}"; Flags: ignoreversion; Components: app
Source: "{#B}\NovaFx_Sat_artefacts\Release\VST3\NOVA SAT-77.vst3\*"; DestDir: "{commoncf64}\VST3\NOVA ONE FX\NOVA SAT-77.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: fx
Source: "{#B}\NovaFx_Flutter_artefacts\Release\VST3\NOVA FlutterFLX.vst3\*"; DestDir: "{commoncf64}\VST3\NOVA ONE FX\NOVA FlutterFLX.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: fx
Source: "{#B}\NovaFx_DualWave_artefacts\Release\VST3\NOVA DualWave.vst3\*"; DestDir: "{commoncf64}\VST3\NOVA ONE FX\NOVA DualWave.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: fx
Source: "{#B}\NovaFx_Dub_artefacts\Release\VST3\NOVA DUB-09.vst3\*"; DestDir: "{commoncf64}\VST3\NOVA ONE FX\NOVA DUB-09.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: fx
Source: "{#B}\NovaFx_Afterglow_artefacts\Release\VST3\NOVA Afterglow.vst3\*"; DestDir: "{commoncf64}\VST3\NOVA ONE FX\NOVA Afterglow.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: fx

[Icons]
Name: "{group}\NOVA ONE"; Filename: "{app}\NOVA ONE.exe"; Components: app
Name: "{autodesktop}\NOVA ONE"; Filename: "{app}\NOVA ONE.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\NOVA ONE.exe"; Description: "Open NOVA ONE now"; Flags: nowait postinstall skipifsilent; Components: app

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\NOVA ONE.vst3"
Type: filesandordirs; Name: "{commoncf64}\VST3\NOVA ONE FX"
