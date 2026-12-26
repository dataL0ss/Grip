; Grip Windows installer. Does not bundle ViGEmBus or HidHide.

#ifndef SourcePath
  #define SourcePath "..\..\staging"
#endif

#define MyAppName "Grip"
#define MyAppVersion "0.1.0"
#define MyAppExe "Grip.exe"

[Setup]
AppId={{7C3E9A14-6B2F-4E8A-9D51-0A6F2B8E4C17}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher=Omarchy
DefaultDirName={localappdata}\Grip
DisableProgramGroupPage=yes
OutputDir=..\..\dist
OutputBaseFilename=Grip-Setup-x64
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
PrivilegesRequired=lowest
WizardStyle=modern

[Files]
Source: "{#SourcePath}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Grip"; Filename: "{app}\{#MyAppExe}"

[Run]
Filename: "{app}\{#MyAppExe}"; Description: "Launch Grip"; Flags: nowait postinstall skipifsilent

[Code]
function InitializeSetup(): Boolean;
var
  ResultCode: Integer;
begin
  Result := True;
  if Exec('cmd.exe', '/c sc query CorsairService | find "RUNNING" >nul', '', SW_HIDE, ewWaitUntilTerminated, ResultCode) and (ResultCode = 0) then
    MsgBox('Corsair iCUE (CorsairService) is running. Quit iCUE before using Grip so the two do not fight over the controller.', mbInformation, MB_OK);
  if not RegKeyExists(HKLM, 'SYSTEM\CurrentControlSet\Services\ViGEmBus') then
    MsgBox('ViGEmBus is not installed. Grip needs the official Nefarius driver for the virtual Xbox 360 pad.' + #13#10 + 'https://github.com/nefarius/ViGEmBus/releases', mbInformation, MB_OK);
  if not RegKeyExists(HKLM, 'SYSTEM\CurrentControlSet\Services\HidHide') then
    MsgBox('HidHide is not installed. Games may see both the raw SCUF pad and the virtual Xbox pad. The official Nefarius build is at' + #13#10 + 'https://github.com/nefarius/HidHide/releases', mbInformation, MB_OK);
end;
