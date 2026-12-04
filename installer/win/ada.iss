; ADA setup for Windows (Inno Setup 6). Installs ADA for the current user (no administrator rights needed):
; %LOCALAPPDATA%\Programs\ADA, with a Start menu entry. The version comes from the build:
;   ISCC /DAppVer=1.0 /DFileVer=1.0 installer\win\ada.iss
; ADA's own update runs this setup with /SILENT: it closes ADA, replaces it and starts it again.
#ifndef AppVer
  #define AppVer "1.0"
#endif
#ifndef FileVer
  #define FileVer "1.0"
#endif

[Setup]
AppId={{41B7BCA6-3D00-4EB0-92D0-665B28A6E2AF}
AppName=ADA
AppVersion={#AppVer}
AppVerName=ADA {#AppVer}
AppPublisher=HTL Spengergasse
AppPublisherURL=https://www.spengergasse.at
DefaultDirName={autopf}\ADA
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputBaseFilename=ADA_{#FileVer}_win64
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
SetupIconFile=ADA.ico
UninstallDisplayIcon={app}\ADA.exe
UninstallDisplayName=ADA (Audiotools Deployment Assistant)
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
Source: "..\..\build\ADA_artefacts\Release\ADA.exe"; DestDir: "{app}"; Flags: ignoreversion

[Tasks]
Name: "desktopicon"; Description: "Put ADA on the Desktop"

[Icons]
Name: "{autoprograms}\ADA"; Filename: "{app}\ADA.exe"
Name: "{autodesktop}\ADA"; Filename: "{app}\ADA.exe"; Tasks: desktopicon

; ADA opens when the setup is done (also after a silent update: no skipifsilent)
[Run]
Filename: "{app}\ADA.exe"; Description: "Open ADA now"; Flags: nowait postinstall

[Messages]
WelcomeLabel1=ADA%nAudiotools Deployment Assistant
WelcomeLabel2=ADA installs and updates your audio toolkit for the course: plug-ins, apps and Bernd's REAPER setup.

[Code]
#include "branding.iss"

procedure InitializeWizard();
begin
  BrandWelcome('ADA - Audiotools Deployment Assistant',
    'ADA installs and updates your audio toolkit for the course: plug-ins and apps, always in their newest version, and Bernd''s REAPER shortcuts, menus and scripts - right where REAPER needs them.' + #13#10 + #13#10 +
    'ADA needs an internet connection.');
end;
