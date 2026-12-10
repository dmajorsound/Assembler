; Assembler setup for Windows (Inno Setup 6). Installs Assembler for the current user (no administrator rights needed):
; %LOCALAPPDATA%\Programs\Assembler, with a Start menu entry. The version comes from the build:
;   ISCC /DAppVer=1.0 /DFileVer=1.0 installer\win\assembler.iss
; Assembler's own update runs this setup with /SILENT: it closes Assembler, replaces it and starts it again.
#ifndef AppVer
  #define AppVer "0.1.10"
#endif
#ifndef FileVer
  #define FileVer "0.1.10"
#endif

[Setup]
AppId={{41B7BCA6-3D00-4EB0-92D0-665B28A6E2AF}
AppName=Assembler
AppVersion={#AppVer}
AppVerName=Assembler {#AppVer}
AppPublisher=HTL Spengergasse
AppPublisherURL=https://www.spengergasse.at
DefaultDirName={autopf}\Assembler
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputBaseFilename=Assembler_{#FileVer}_win64
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
SetupIconFile=Assembler.ico
UninstallDisplayIcon={app}\Assembler.exe
UninstallDisplayName=Assembler
CloseApplications=force
WizardStyle=modern
WizardImageFile=wizard-100.bmp,wizard-200.bmp
WizardSmallImageFile=small-100.bmp,small-200.bmp
WizardImageStretch=no
DisableWelcomePage=no

[Files]
Source: "welcome-icon-100.bmp"; DestDir: "{tmp}"; Flags: dontcopy
Source: "welcome-icon-200.bmp"; DestDir: "{tmp}"; Flags: dontcopy
Source: "welcome-brand-100.bmp"; DestDir: "{tmp}"; Flags: dontcopy
Source: "welcome-brand-200.bmp"; DestDir: "{tmp}"; Flags: dontcopy
Source: "..\..\build\Assembler_artefacts\Release\Assembler.exe"; DestDir: "{app}"; Flags: ignoreversion

[Tasks]
Name: "desktopicon"; Description: "Put Assembler on the Desktop"

[Icons]
Name: "{autoprograms}\Assembler"; Filename: "{app}\Assembler.exe"
Name: "{autodesktop}\Assembler"; Filename: "{app}\Assembler.exe"; Tasks: desktopicon

; Assembler opens when the setup is done (also after a silent update: no skipifsilent)
[Run]
Filename: "{app}\Assembler.exe"; Description: "Open Assembler now"; Flags: nowait postinstall

[Messages]
WelcomeLabel1=Assembler%nAudiotools for HTL Spengergasse
WelcomeLabel2=Assembler installs and updates your audio toolkit for the course: plug-ins, apps and Bernd's REAPER setup.

[Code]
#include "branding.iss"

procedure InitializeWizard();
begin
  BrandWelcome('Assembler - Audiotools for HTL Spengergasse',
    'Assembler installs and updates your audio toolkit for the course: plug-ins and apps, always in their newest version, and Bernd''s REAPER shortcuts, menus and scripts - right where REAPER needs them.' + #13#10 + #13#10 +
    'Assembler needs an internet connection.');
end;
