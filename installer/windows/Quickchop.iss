; Quickchop Windows installer (Inno Setup 6). It installs the Quickchop.vst3
; folder of a Release build into the VST3 folder, C:\Program Files\Common
; Files\VST3 by default, and the standalone application in Program Files\Blind
; Producers\Quickchop with a Start menu shortcut. .github/workflows/release.yml
; builds it; by hand, from the repository root:
;
;   ISCC.exe /DAppVersion=1.0.0 installer\windows\Quickchop.iss
;
; AppVersion is the version in CMakeLists.txt (project(Quickchop VERSION ...)).
; ArtefactsDir, OutputDir and OutputName have defaults for a build in build/.

#ifndef AppVersion
  #error Pass /DAppVersion=<version>, the version in CMakeLists.txt
#endif
#ifndef ArtefactsDir
  #define ArtefactsDir "..\..\build\Quickchop_artefacts\Release"
#endif
#ifndef OutputDir
  #define OutputDir "..\..\dist"
#endif
#ifndef OutputName
  #define OutputName "Quickchop-" + AppVersion + "-Windows"
#endif

#define AppFolder "{commonpf64}\Blind Producers\Quickchop"

[Setup]
; Fixed for the life of the product, so a newer installer upgrades the older
; one in place instead of adding a second entry in Apps & features.
AppId={{E98A6EEF-1EA2-402C-8E98-D598A8874C47}
AppName=Quickchop
AppVersion={#AppVersion}
AppVerName=Quickchop {#AppVersion}
AppPublisher=Blind Producers
AppPublisherURL=https://github.com/BlindProducers/quick-chop
AppSupportURL=https://github.com/BlindProducers/quick-chop/issues
AppUpdatesURL=https://github.com/BlindProducers/quick-chop/releases
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
; Common Files and Program Files need administrator rights.
PrivilegesRequired=admin
; The chosen folder is the VST3 folder itself; Quickchop.vst3 goes inside it.
DefaultDirName={commoncf64}\VST3
AppendDefaultDirName=no
DirExistsWarning=no
UsePreviousAppDir=yes
DisableProgramGroupPage=yes
; The uninstaller must not sit among the plugins.
UninstallFilesDir={#AppFolder}
UninstallDisplayName=Quickchop {#AppVersion}
UninstallDisplayIcon={#AppFolder}\Quickchop.exe
OutputDir={#OutputDir}
OutputBaseFilename={#OutputName}
Compression=lzma2/max
SolidCompression=yes
; Standard Windows controls throughout, so screen readers read every page.
WizardStyle=modern
ShowLanguageDialog=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[InstallDelete]
; A previous bundle may hold files this version no longer ships.
Type: filesandordirs; Name: "{app}\Quickchop.vst3"

[Files]
Source: "{#ArtefactsDir}\VST3\Quickchop.vst3\*"; DestDir: "{app}\Quickchop.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#ArtefactsDir}\Standalone\Quickchop.exe"; DestDir: "{#AppFolder}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Quickchop"; Filename: "{#AppFolder}\Quickchop.exe"

[UninstallDelete]
Type: filesandordirs; Name: "{app}\Quickchop.vst3"

[Messages]
; The folder page asks for the VST3 folder, not an application folder.
SelectDirDesc=Where should Quickchop.vst3 be installed?
SelectDirLabel3=Setup will install Quickchop.vst3 in the following folder.
