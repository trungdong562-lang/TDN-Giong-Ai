[Setup]
AppName=TDN Giong Ai
AppVersion=1.0.0
AppPublisher=TDN
DefaultDirName={autopf}\TDN Giong Ai
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=Output
OutputBaseFilename=TDN-Giong-Ai-Setup
Compression=lzma2
SolidCompression=yes

[Files]
Source: "..\build\GiongAI_artefacts\Release\VST3\TDN Giong Ai.vst3\*"; DestDir: "{commoncf64}\VST3\TDN Giong Ai.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
