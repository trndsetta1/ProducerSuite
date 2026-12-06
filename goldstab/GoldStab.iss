; Gold Stab Windows installer (Inno Setup 6)

#define AppName    "Gold Stab"
#define AppVersion "1.0.0"
#define Publisher  "Producer Suite"

[Setup]
AppId={{FD6C498B-A10E-4C83-9AD0-D06F2A940D06}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#Publisher}
DefaultDirName={commoncf64}\VST3\Producer Suite
DirExistsWarning=no
DisableProgramGroupPage=yes
UninstallFilesDir={commonpf64}\ProducerSuite\GoldStab
UninstallDisplayName={#AppName} {#AppVersion} (VST3)
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputDir=Output
OutputBaseFilename=GoldStab-{#AppVersion}-Windows-Setup
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
InfoAfterFile=AfterInstall.txt

[Messages]
SelectDirLabel3=Setup will install the Gold Stab VST3 plugin into the folder below, inside the standard VST3 folder that FL Studio scans automatically.

[Files]
Source: "..\build\GoldStab_artefacts\Release\VST3\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[UninstallDelete]
Type: filesandordirs; Name: "{app}\Gold Stab.vst3"
