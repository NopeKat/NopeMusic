#Requires -Version 5.1
<#
.SYNOPSIS
Builds the pinned Windows NSIS artifacts for one matrix cell.

.DESCRIPTION
Publishes the WinUI shell, then produces the installer and/or portable exe
with the NSIS version pinned in tools/deps/nsis.lock.json. PowerShell only,
no CI and no implicit configuration or channel assumptions.

.PARAMETER Architecture
x64 or arm64. arm64 requires an arm64 native core, which is not configured
yet, so the script fails early for that value.

.PARAMETER Configuration
Release or Debug.

.PARAMETER Channel
nightly, alpha, beta, stable or lts. Must match the channel code in
src/core/include/version.h, the single source of truth for versions.

.PARAMETER RuntimeMode
self-contained or framework-dependent.

.PARAMETER Form
setup, portable or both.

.PARAMETER SkipPublish
Reuse the payload from a previous publish in the same output directory.
#>
param(
  [ValidateSet("x64", "arm64")]
  [string]$Architecture = "x64",
  [ValidateSet("Debug", "Release")]
  [string]$Configuration = "Release",
  [ValidateSet("nightly", "alpha", "beta", "stable", "lts")]
  [string]$Channel = "nightly",
  [ValidateSet("self-contained", "framework-dependent")]
  [string]$RuntimeMode = "self-contained",
  [ValidateSet("setup", "portable", "both")]
  [string]$Form = "both",
  [switch]$SkipPublish,
  [string]$OutputRoot
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path

$ChannelCodes = @{
  nightly = 0
  alpha   = 1
  beta    = 2
  stable  = 3
  lts     = 4
}

function Get-VersionDefine {
  param([string[]]$Lines, [string]$Name)
  $match = [regex]::Match(
    ($Lines -join "`n"),
    "(?m)^#define\s+$Name\s+(\d+)\s*$")
  if (-not $match.Success) {
    throw "version.h: missing define $Name"
  }
  return [int]$match.Groups[1].Value
}

$versionHeader = Join-Path $RepoRoot "src\core\include\version.h"
$lines = Get-Content -LiteralPath $versionHeader
$major = Get-VersionDefine -Lines $lines -Name "NOPEMUSIC_VERSION_MAJOR"
$minor = Get-VersionDefine -Lines $lines -Name "NOPEMUSIC_VERSION_MINOR"
$patch = Get-VersionDefine -Lines $lines -Name "NOPEMUSIC_VERSION_PATCH"
$headerChannel = Get-VersionDefine -Lines $lines -Name "NOPEMUSIC_VERSION_CHANNEL"
$version = "$major.$minor.$patch.$headerChannel"

if ($ChannelCodes[$Channel] -ne $headerChannel) {
  throw "channel '$Channel' maps to $($ChannelCodes[$Channel]) but version.h has $headerChannel; update version.h first"
}

if ($Architecture -eq "arm64") {
  throw "arm64 native core is not configured in CMakePresets.json; x64 only for now"
}

$nsisLockPath = Join-Path $PSScriptRoot "..\deps\nsis.lock.json"
$nsisLock = Get-Content -LiteralPath $nsisLockPath -Raw | ConvertFrom-Json
$makensis = Join-Path (Join-Path $RepoRoot $nsisLock.install_dir) "makensis.exe"
if (-not (Test-Path -LiteralPath $makensis)) {
  throw "makensis not found at $makensis; run tools/deps/fetch-deps.ps1 first"
}
$actualNsisVersion = (& $makensis /VERSION | Out-String).Trim()
if ($actualNsisVersion -ne "v$($nsisLock.version)") {
  throw "NSIS version $actualNsisVersion != v$($nsisLock.version)"
}

$matrixName = "$Architecture-$Configuration-$Channel-$RuntimeMode"
if (-not $OutputRoot) {
  $OutputRoot = Join-Path $RepoRoot "build\packaging\$matrixName\out"
}
if (-not (Test-Path -LiteralPath $OutputRoot)) {
  New-Item -ItemType Directory -Path $OutputRoot -Force | Out-Null
}
$payload = Join-Path $RepoRoot "build\packaging\$matrixName\payload"

if (-not $SkipPublish) {
  if (Test-Path -LiteralPath $payload) {
    Remove-Item -LiteralPath $payload -Recurse -Force
  }
  $project = Join-Path $RepoRoot "src\windows\NopeMusic.App\NopeMusic.App.csproj"
  $rid = if ($Architecture -eq "x64") { "win-x64" } else { "win-arm64" }
  $selfContained = $RuntimeMode -eq "self-contained"

  Push-Location $RepoRoot
  try {
    $wasdkSelfContained = if ($selfContained) { "true" } else { "false" }
    & dotnet publish $project -c $Configuration -r $rid --self-contained $selfContained -p:WindowsPackageType=None -p:WindowsAppSDKSelfContained=$wasdkSelfContained -p:WindowsAppSdkUndockedRegFreeWinRTInitialize=true -o $payload
    if ($LASTEXITCODE -ne 0) {
      throw "dotnet publish failed with exit code $LASTEXITCODE"
    }
  } finally {
    Pop-Location
  }
}

if (-not (Test-Path -LiteralPath (Join-Path $payload "NopeMusic.App.exe"))) {
  throw "payload is missing NopeMusic.App.exe: $payload"
}

function New-NsiScript {
  param([string]$Kind, [string]$Path, [string]$OutFile)

  $extensions = @(".mp3", ".flac", ".wav", ".m4a", ".ogg", ".opus", ".aac")
  $associationLines = ($extensions | ForEach-Object {
    '  WriteRegStr HKCU "Software\Classes\{0}\OpenWithProgids" "NopeMusic.AudioFile" ""' -f $_
  }) -join "`n"
  $unassociationLines = ($extensions | ForEach-Object {
    '  DeleteRegValue HKCU "Software\Classes\{0}\OpenWithProgids" "NopeMusic.AudioFile"' -f $_
  }) -join "`n"

  $compression = "SetCompressor /SOLID lzma"
  $common = @"
Unicode true
$compression
Name "NopeMusic $version"
OutFile "$OutFile"
VIProductVersion "$version"
VIFileVersion "$version"
"@

  if ($Kind -eq "setup") {
    $body = @"
!include "MUI2.nsh"
InstallDir "`$LOCALAPPDATA\Programs\NopeMusic"
RequestExecutionLevel user

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Section "Install"
  SetOutPath "`$INSTDIR"
  File /r "$payload\*"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\NopeMusic" "DisplayName" "NopeMusic $version"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\NopeMusic" "UninstallString" '"`$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "Software\Classes\NopeMusic.AudioFile" "" "NopeMusic audio file"
  WriteRegStr HKCU "Software\Classes\NopeMusic.AudioFile\DefaultIcon" "" '"`$INSTDIR\NopeMusic.App.exe",0'
  WriteRegStr HKCU "Software\Classes\NopeMusic.AudioFile\shell\open\command" "" '"`$INSTDIR\NopeMusic.App.exe" "%1"'
  WriteRegStr HKCU "Software\Classes\Applications\NopeMusic.App.exe\shell\open\command" "" '"`$INSTDIR\NopeMusic.App.exe" "%1"'
$associationLines
  WriteUninstaller "`$INSTDIR\Uninstall.exe"
SectionEnd

Section "Uninstall"
  Delete "`$INSTDIR\Uninstall.exe"
  RMDir /r "`$INSTDIR"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\NopeMusic"
  DeleteRegKey HKCU "Software\Classes\NopeMusic.AudioFile"
  DeleteRegKey HKCU "Software\Classes\Applications\NopeMusic.App.exe"
$unassociationLines
SectionEnd
"@
  } else {
    $body = @"
SilentInstall silent
RequestExecutionLevel user
InstallDir "`$EXEDIR\NopeMusic"

Section
  SetOutPath "`$INSTDIR"
  File /r "$payload\*"
  System::Call 'kernel32::SetEnvironmentVariable(t,t)i("NOPEMUSIC_PORTABLE", "1")'
  ExecWait '"`$INSTDIR\NopeMusic.App.exe"'
SectionEnd
"@
  }

  Set-Content -LiteralPath $Path -Value ($common + "`n" + $body) -Encoding UTF8
}

$artifacts = @()
$forms = if ($Form -eq "both") { @("setup", "portable") } else { @($Form) }

foreach ($item in $forms) {
  $suffix = if ($item -eq "setup") { "setup.exe" } else { "portable.exe" }
  $fileName = "NopeMusic-$version-win-$Architecture-$suffix"
  $outFile = Join-Path $OutputRoot $fileName
  $nsiPath = Join-Path $OutputRoot "$item-$matrixName.nsi"

  New-NsiScript -Kind $item -Path $nsiPath -OutFile $outFile
  & $makensis "/V2" "/NOCD" $nsiPath
  if ($LASTEXITCODE -ne 0) {
    throw "makensis failed for $item with exit code $LASTEXITCODE"
  }

  $artifacts += [PSCustomObject]@{
    form   = $item
    path   = $outFile
    sha256 = (Get-FileHash -LiteralPath $outFile -Algorithm SHA256).Hash.ToLowerInvariant()
    size   = (Get-Item -LiteralPath $outFile).Length
  }
}

$sumsPath = Join-Path $OutputRoot "SHA256SUMS.txt"
$sumLines = $artifacts | ForEach-Object {
  "$($_.sha256)  $([System.IO.Path]::GetFileName($($_.path)))"
}
Set-Content -LiteralPath $sumsPath -Value $sumLines -Encoding ASCII

[PSCustomObject]@{
  architecture = $Architecture
  configuration = $Configuration
  channel = $Channel
  runtimeMode = $RuntimeMode
  version = $version
  nsisVersion = $actualNsisVersion
  artifacts = $artifacts
  sha256sums = $sumsPath
} | ConvertTo-Json -Depth 5
