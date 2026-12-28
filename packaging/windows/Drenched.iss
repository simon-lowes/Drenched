; The Windows installer for the friends beta, built in CI by Inno Setup 6 from the
; merged Windows download (see .github/workflows/build.yml, windows-installer).
;
;   iscc /DAppVersion=0.1.0 /DBuild=<CI run number> /DSource=<folder of the merged download> /O<output folder> Drenched.iss
;
; Build tells beta drops of one version apart (file name, Apps list, upgrade); without it
; the installer has the plain version.
;
; The source folder holds the merged VST3 bundle (32 and 64-bit inside), CLAP\64-bit and
; CLAP\32-bit, Drenched.exe and "Drenched (32-bit).exe". On 64-bit Windows both sets go in,
; so 64-bit hosts and 32-bit hosts (or a bridge) each find a plug-in; on 32-bit Windows only
; the 32-bit set does.

#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#ifdef Build
  #define FullVersion AppVersion + "." + Build
  #define FileVersion AppVersion + "-build-" + Build
  #define VerName AppVersion + " beta (build " + Build + ")"
#else
  #define FullVersion AppVersion
  #define FileVersion AppVersion
  #define VerName AppVersion + " beta"
#endif
#ifndef Source
  #define Source "dist"
#endif
#define WebView2Download "https://go.microsoft.com/fwlink/p/?LinkId=2124703"

[Setup]
AppId={{6B0F3C2E-5C1D-4F7A-9E2B-D7A1C3E5F801}
AppName=Drenched
AppVersion={#FullVersion}
VersionInfoVersion={#FullVersion}
AppVerName=Drenched {#VerName}
AppPublisher=Drenched
DefaultDirName={autopf}\Drenched
DefaultGroupName=Drenched
DisableProgramGroupPage=yes
OutputBaseFilename=Drenched-{#FileVersion}-Windows-Setup
; Every plug-in and app holds the same recordings and pictures, about 80 MB each: the compressor looks back
; far enough (128 MB, which Setup needs of memory as well) to find them in the one before, and stores them once.
Compression=lzma2/max
SolidCompression=yes
LZMADictionarySize=131072
LZMAUseSeparateProcess=yes
WizardStyle=modern
SetupIconFile=..\icon\window.ico
ArchitecturesAllowed=x86compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
UninstallDisplayName=Drenched {#VerName}
UninstallDisplayIcon={app}\Drenched.exe
; Several components' licences ask for their notices in documentation shipped with the
; binaries; the licence page shows them all (tools/third_party_licences.py builds the file).
LicenseFile=..\third-party-licences.txt
; Windows 10 or later: the guide supports nothing older, and current WebView2 needs it.
MinVersion=10.0

[Types]
Name: "full"; Description: "Everything"
Name: "custom"; Description: "Choose"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 plug-in (Cubase, Studio One, Ableton Live, Reaper and most others)"; Types: full custom
Name: "clap"; Description: "CLAP plug-in (Bitwig, Reaper and others)"; Types: full custom
Name: "app"; Description: "Standalone app"; Types: full custom

; A reinstall starts from clean folders: files an earlier build had but this one doesn't
; would otherwise stay inside the bundle, and a format left unticked this time would keep
; its old copy, which hosts would go on loading.
[InstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\Drenched.vst3"; Check: Is64BitInstallMode
Type: filesandordirs; Name: "{commoncf32}\VST3\Drenched.vst3"
Type: files; Name: "{commoncf64}\CLAP\Drenched.clap"; Check: Is64BitInstallMode
Type: files; Name: "{commoncf32}\CLAP\Drenched.clap"
Type: files; Name: "{app}\Drenched.exe"

[Files]
; VST3: the 64-bit folder gets the bundle with both builds (a 64-bit host picks its own);
; the 32-bit folder, which 64-bit hosts may scan too, gets only the 32-bit build, so no
; host lists Drenched twice. On 32-bit Windows only the 32-bit folder exists.
Source: "{#Source}\Drenched.vst3\*"; DestDir: "{commoncf64}\VST3\Drenched.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs; Check: Is64BitInstallMode
Source: "{#Source}\Drenched.vst3\*"; Excludes: "\Contents\x86_64-win"; DestDir: "{commoncf32}\VST3\Drenched.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs

; CLAP: each folder gets the build its hosts can load.
Source: "{#Source}\CLAP\64-bit\Drenched.clap"; DestDir: "{commoncf64}\CLAP"; Components: clap; Flags: ignoreversion; Check: Is64BitInstallMode
Source: "{#Source}\CLAP\32-bit\Drenched.clap"; DestDir: "{commoncf32}\CLAP"; Components: clap; Flags: ignoreversion

; The standalone app: 64-bit where Windows is, otherwise 32-bit.
Source: "{#Source}\Drenched.exe"; DestDir: "{app}"; Components: app; Flags: ignoreversion; Check: Is64BitInstallMode
Source: "{#Source}\Drenched (32-bit).exe"; DestDir: "{app}"; DestName: "Drenched.exe"; Components: app; Flags: ignoreversion; Check: not Is64BitInstallMode

Source: "..\third-party-licences.txt"; DestDir: "{app}"; DestName: "Third-party licences.txt"; Flags: ignoreversion
Source: "..\user-guide.html"; DestDir: "{app}"; DestName: "User guide.html"; Flags: ignoreversion

[Icons]
Name: "{group}\Drenched"; Filename: "{app}\Drenched.exe"; Components: app
Name: "{group}\Drenched user guide"; Filename: "{app}\User guide.html"
Name: "{group}\Third-party licences"; Filename: "{app}\Third-party licences.txt"
Name: "{group}\Uninstall Drenched"; Filename: "{uninstallexe}"

[Run]
Filename: "{app}\Drenched.exe"; Description: "Open Drenched now"; Flags: nowait postinstall skipifsilent; Components: app
Filename: "{app}\User guide.html"; Description: "Read the user guide"; Flags: shellexec nowait postinstall skipifsilent unchecked
; Drenched's window runs in Microsoft's WebView2 runtime. Most PCs have it; where it's
; missing, the last page offers Microsoft's download (ticked), rather than shipping it.
Filename: "{#WebView2Download}"; Description: "Get Microsoft's WebView2 runtime, which Drenched's window needs (it isn't on this PC)"; Flags: shellexec nowait postinstall skipifsilent; Check: not WebView2Installed

[Code]
// The runtime registers its version under EdgeUpdate, machine-wide (either registry view)
// or for this user; "0.0.0.0" or nothing means it isn't there.
function HasVersion (Root: Integer; const Key: String): Boolean;
var
  Version: String;
begin
  Result := RegQueryStringValue (Root, Key, 'pv', Version) and (Version <> '') and (Version <> '0.0.0.0');
end;

function WebView2Installed: Boolean;
var
  Key: String;
begin
  Key := 'SOFTWARE\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}';
  Result := HasVersion (HKLM32, Key) or HasVersion (HKCU, Key);

  if not Result and IsWin64 then
    Result := HasVersion (HKLM64, Key);
end;
