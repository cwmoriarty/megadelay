; MegaDelay MD-1 Windows x64 Inno Setup Installer
; Usage:
;   iscc /DAppVersion=2.0.1 /DStageDir=stage_win /DOutputDir=. scripts/windows-installer.iss

#ifndef AppVersion
  #define AppVersion "2.0.1"
#endif
#ifndef StageDir
  #define StageDir "stage_win"
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif

[Setup]
AppId={{8F6A2E34-61C4-4C83-B6D1-0B3C2B9E7A11}
AppName=MegaDelay MD-1
AppVersion={#AppVersion}
AppPublisher=CWMFX
AppPublisherURL=https://megadelay.com
AppSupportURL=https://github.com/cwmoriarty/megadelay/issues
DefaultDirName={autopf}\CWMFX\MegaDelay MD-1
DefaultGroupName=MegaDelay MD-1
DisableProgramGroupPage=yes
OutputDir={#OutputDir}
OutputBaseFilename=MegaDelay-{#AppVersion}-windows_x64-setup
Compression=lzma2/ultra64
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
WizardStyle=modern
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
CloseApplications=yes
CloseApplicationsFilter=*.exe,*.dll,*.vst3,*.clap
RestartApplications=no
LicenseFile=..\LICENSE
UninstallDisplayIcon={uninstallexe}

[Types]
#if DirExists(StageDir + "\\CLAP")
Name: "full"; Description: "Full installation (VST3, CLAP, Standalone)"
Name: "plugins"; Description: "Plugins only (VST3 and CLAP)"
#else
Name: "full"; Description: "Full installation (VST3, Standalone)"
Name: "plugins"; Description: "Plugins only (VST3)"
#endif
Name: "custom"; Description: "Custom installation"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 Plugin (64-bit)"; Types: full plugins custom
#if DirExists(StageDir + "\\CLAP")
Name: "clap"; Description: "CLAP Plugin (64-bit)"; Types: full plugins custom
#endif
Name: "standalone"; Description: "Standalone Application"; Types: full custom

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut for Standalone app"; GroupDescription: "Additional shortcuts:"; Components: standalone; Flags: unchecked

[InstallDelete]
; Clean up linker artifacts and loose helper binaries left in shared plugin folders by older builds
Type: files; Name: "{commoncf64}\VST3\MegaDelay MD-1.lib"
Type: files; Name: "{commoncf64}\VST3\MegaDelay MD-1.exp"
Type: files; Name: "{commoncf64}\CLAP\MegaDelay MD-1.lib"
Type: files; Name: "{commoncf64}\CLAP\MegaDelay MD-1.exp"
Type: files; Name: "{commoncf64}\CLAP\MegaDelayScanner.exe"

[Files]
Source: "{#StageDir}\VST3\MegaDelay MD-1.vst3\*"; DestDir: "{commoncf64}\VST3\MegaDelay MD-1.vst3"; Components: vst3; Flags: ignoreversion restartreplace recursesubdirs createallsubdirs
#if DirExists(StageDir + "\\CLAP")
Source: "{#StageDir}\CLAP\MegaDelay MD-1.clap"; DestDir: "{commoncf64}\CLAP"; Components: clap; Flags: ignoreversion restartreplace
#endif
; Shared out-of-process scanner helper (found automatically by VST3, CLAP, and Standalone)
#if FileExists(StageDir + "\\Helper\\MegaDelayScanner.exe")
Source: "{#StageDir}\Helper\MegaDelayScanner.exe"; DestDir: "{commoncf64}\CWMFX\MegaDelay"; Flags: ignoreversion restartreplace
#endif
Source: "{#StageDir}\Standalone\MegaDelay MD-1.exe"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion restartreplace
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\MegaDelay MD-1"; Filename: "{app}\MegaDelay MD-1.exe"; Components: standalone
Name: "{group}\Uninstall MegaDelay MD-1"; Filename: "{uninstallexe}"
Name: "{autodesktop}\MegaDelay MD-1"; Filename: "{app}\MegaDelay MD-1.exe"; Components: standalone; Tasks: desktopicon

[Run]
Filename: "{app}\MegaDelay MD-1.exe"; Description: "Launch MegaDelay MD-1 Standalone"; Components: standalone; Flags: nowait postinstall skipifsilent unchecked
