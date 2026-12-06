; Gold Master Windows installer (Inno Setup 6)

#define AppName    "Gold Master"
#define AppVersion "1.0.0"
#define Publisher  "Producer Suite"

[Setup]
AppId={{961B0577-4811-44C8-8EB8-22F9BC317300}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#Publisher}
DefaultDirName={commoncf64}\VST3\Producer Suite
DirExistsWarning=no
DisableProgramGroupPage=yes
UninstallFilesDir={commonpf64}\ProducerSuite\GoldMaster
UninstallDisplayName={#AppName} {#AppVersion} (VST3)
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputDir=Output
OutputBaseFilename=GoldMaster-{#AppVersion}-Windows-Setup
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
InfoAfterFile=AfterInstall.txt

[Messages]
SelectDirLabel3=Setup will install the Gold Master VST3 plugin into the folder below, inside the standard VST3 folder that FL Studio scans automatically.

[Files]
Source: "..\build\GoldMaster_artefacts\Release\VST3\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[UninstallDelete]
Type: filesandordirs; Name: "{app}\Gold Master.vst3"
