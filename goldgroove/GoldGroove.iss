; Gold Groove Windows installer (Inno Setup 6)

#define AppName    "Gold Groove"
#define AppVersion "1.0.0"
#define Publisher  "Producer Suite"

[Setup]
AppId={{46558775-C950-47E5-B12A-5422AB9FDDB1}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#Publisher}
DefaultDirName={commoncf64}\VST3\Producer Suite
DirExistsWarning=no
DisableProgramGroupPage=yes
UninstallFilesDir={commonpf64}\ProducerSuite\GoldGroove
UninstallDisplayName={#AppName} {#AppVersion} (VST3)
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputDir=Output
OutputBaseFilename=GoldGroove-{#AppVersion}-Windows-Setup
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
InfoAfterFile=AfterInstall.txt

[Messages]
SelectDirLabel3=Setup will install the Gold Groove VST3 plugin into the folder below, inside the standard VST3 folder that FL Studio scans automatically.

[Files]
Source: "..\build\GoldGroove_artefacts\Release\VST3\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[UninstallDelete]
Type: filesandordirs; Name: "{app}\Gold Groove.vst3"
