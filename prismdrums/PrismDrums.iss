; Prism Drums Windows installer (Inno Setup 6)

#define AppName    "Prism Drums"
#define AppVersion "1.0.0"
#define Publisher  "Producer Suite"

[Setup]
AppId={{06345BE4-0379-4CAB-9FB1-1D21476E6A7D}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#Publisher}
DefaultDirName={commoncf64}\VST3\Producer Suite
DirExistsWarning=no
DisableProgramGroupPage=yes
UninstallFilesDir={commonpf64}\ProducerSuite\PrismDrums
UninstallDisplayName={#AppName} {#AppVersion} (VST3)
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputDir=Output
OutputBaseFilename=PrismDrums-{#AppVersion}-Windows-Setup
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
InfoAfterFile=AfterInstall.txt

[Messages]
SelectDirLabel3=Setup will install the Prism Drums VST3 plugin into the folder below, inside the standard VST3 folder that FL Studio scans automatically.

[Files]
Source: "..\build\PrismDrums_artefacts\Release\VST3\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[UninstallDelete]
Type: filesandordirs; Name: "{app}\Prism Drums.vst3"
