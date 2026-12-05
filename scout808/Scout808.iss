; 808 Scout Windows installer (Inno Setup 6)

#define AppName    "808 Scout"
#define AppVersion "3.0.0"
#define Publisher  "Producer Suite"

[Setup]
AppId={{9C4D2E61-5B7A-4E3F-A8D1-2F6B0C9E7A43}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#Publisher}
DefaultDirName={commoncf64}\VST3\Producer Suite
DirExistsWarning=no
DisableProgramGroupPage=yes
UninstallFilesDir={commonpf64}\ProducerSuite\808 Scout
UninstallDisplayName={#AppName} {#AppVersion} (VST3)
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputDir=Output
OutputBaseFilename=808-Scout-{#AppVersion}-Windows-Setup
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
InfoAfterFile=AfterInstall.txt

[Messages]
SelectDirLabel3=Setup will install the 808 Scout VST3 plugin into the folder below, inside the standard VST3 folder that FL Studio scans automatically.

[Files]
Source: "..\build\Scout808_artefacts\Release\VST3\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[UninstallDelete]
Type: filesandordirs; Name: "{app}\808 Scout.vst3"
