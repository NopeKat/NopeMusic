#Requires -Version 5.1
<#
.SYNOPSIS
Downloads and verifies the pinned third-party dependencies declared in
tools/deps/*.lock.json. PowerShell only, matching the repository constraint.

.DESCRIPTION
Archives are pinned by URL, byte size and SHA-256. FFmpeg is registered per
target (OS + architecture); SQLite is platform independent. Cached archives
live under .deps/cache and are extracted into the layout the build expects.

.PARAMETER Target
Dependency target such as windows-x64. Defaults to the current platform.

.PARAMETER Force
Re-downloads archives even when the cache already holds a matching file.
#>
param(
  [string]$Target,
  [switch]$Force
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path

function Get-DefaultTarget {
  if ($env:OS -eq "Windows_NT") {
    return "windows-x64"
  }

  $architecture = [System.Runtime.InteropServices.RuntimeInformation]::OSArchitecture.ToString()
  $isMac = [System.Runtime.InteropServices.RuntimeInformation]::IsOSPlatform(
    [System.Runtime.InteropServices.OSPlatform]::OSX)
  if ($isMac) {
    if ($architecture -eq "Arm64") { return "darwin-arm64" }
    return "darwin-x64"
  }

  if ($architecture -eq "Arm64") { return "linux-arm64" }
  return "linux-x64"
}

function Get-LockFile {
  param([string]$Name)
  $path = Join-Path $PSScriptRoot "$Name.lock.json"
  if (-not (Test-Path -LiteralPath $path)) {
    throw "lock file not found: $path"
  }
  return Get-Content -LiteralPath $path -Raw | ConvertFrom-Json
}

function Get-TargetEntry {
  param($Lock, [string]$TargetName)
  $property = $Lock.targets.PSObject.Properties[$TargetName]
  if (-not $property) {
    throw "$($Lock.name): target '$TargetName' is not registered; see ISSUES.md ISSUE-002"
  }
  return $property.Value
}

function Test-Archive {
  param([string]$Path, [long]$Size, [string]$Sha256)
  if (-not (Test-Path -LiteralPath $Path)) {
    return $false
  }
  $item = Get-Item -LiteralPath $Path
  if ($item.Length -ne $Size) {
    return $false
  }
  $actual = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
  return $actual -eq $Sha256.ToLowerInvariant()
}

function Get-Archive {
  param($Entry, [string]$Name, [switch]$Force)
  $cachePath = Join-Path $RepoRoot $Entry.cache_file
  $cacheDir = Split-Path -Parent $cachePath
  if (-not (Test-Path -LiteralPath $cacheDir)) {
    New-Item -ItemType Directory -Path $cacheDir -Force | Out-Null
  }

  if ($Force -or -not (Test-Path -LiteralPath $cachePath)) {
    Write-Host "DOWNLOAD ${Name}: $($Entry.url)"
    $tempPath = "$cachePath.download"
    Invoke-WebRequest -Uri $Entry.url -OutFile $tempPath -UseBasicParsing
    if (-not (Test-Archive -Path $tempPath -Size $Entry.size -Sha256 $Entry.sha256)) {
      Remove-Item -LiteralPath $tempPath -Force
      throw "${Name}: downloaded archive failed size or SHA-256 verification"
    }
    Move-Item -LiteralPath $tempPath -Destination $cachePath -Force
  }

  if (-not (Test-Archive -Path $cachePath -Size $Entry.size -Sha256 $Entry.sha256)) {
    throw "${Name}: cached archive does not match the lock file"
  }
  return $cachePath
}

$TargetName = if ($Target) { $Target } else { Get-DefaultTarget }

$ffmpeg = Get-LockFile "ffmpeg"
$ffmpegTarget = Get-TargetEntry -Lock $ffmpeg -TargetName $TargetName
$ffmpegArchive = Get-Archive -Entry $ffmpegTarget -Name "ffmpeg" -Force:$Force
$ffmpegInstall = Join-Path $RepoRoot $ffmpegTarget.extract_to

$ffmpegReady = $true
foreach ($relative in $ffmpegTarget.required_files) {
  if (-not (Test-Path -LiteralPath (Join-Path $ffmpegInstall $relative))) {
    $ffmpegReady = $false
    break
  }
}

if ($ffmpegReady) {
  Write-Host "SKIP ffmpeg ($TargetName): already installed"
} else {
  $ffmpegStaged = Join-Path $RepoRoot ".deps/staging/ffmpeg"
  if (Test-Path -LiteralPath $ffmpegStaged) {
    Remove-Item -LiteralPath $ffmpegStaged -Recurse -Force
  }
  New-Item -ItemType Directory -Path $ffmpegStaged -Force | Out-Null
  Write-Host "EXTRACT ffmpeg -> $ffmpegStaged"
  Expand-Archive -LiteralPath $ffmpegArchive -DestinationPath $ffmpegStaged -Force

  $payload = Get-ChildItem -LiteralPath $ffmpegStaged -Directory |
    Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName "include") } |
    Select-Object -First 1
  if (-not $payload) {
    throw "ffmpeg: extracted archive does not contain an include directory"
  }

  if (Test-Path -LiteralPath $ffmpegInstall) {
    Remove-Item -LiteralPath $ffmpegInstall -Recurse -Force
  }
  New-Item -ItemType Directory -Path $ffmpegInstall -Force | Out-Null
  foreach ($entry in Get-ChildItem -LiteralPath $payload.FullName) {
    Copy-Item -LiteralPath $entry.FullName -Destination $ffmpegInstall -Recurse -Force
  }
  Remove-Item -LiteralPath $ffmpegStaged -Recurse -Force
}

$sqlite = Get-LockFile "sqlite"
$sqliteArchive = Get-Archive -Entry $sqlite -Name "sqlite" -Force:$Force
$sqliteExtract = Join-Path $RepoRoot $sqlite.extract_to
$sqliteDirectory = [System.IO.Path]::GetFileNameWithoutExtension($sqlite.asset)
$sqliteRequired = "$sqliteDirectory/sqlite3.c"

$sqliteReady = Test-Path -LiteralPath (Join-Path $sqliteExtract $sqliteRequired)
if ($sqliteReady) {
  Write-Host "SKIP sqlite: already extracted"
} else {
  Write-Host "EXTRACT sqlite -> $sqliteExtract"
  if (Test-Path -LiteralPath $sqliteExtract) {
    Remove-Item -LiteralPath $sqliteExtract -Recurse -Force
  }
  New-Item -ItemType Directory -Path $sqliteExtract -Force | Out-Null
  Expand-Archive -LiteralPath $sqliteArchive -DestinationPath $sqliteExtract -Force
  if (-not (Test-Path -LiteralPath (Join-Path $sqliteExtract $sqliteRequired))) {
    throw "sqlite: extraction did not produce $sqliteRequired"
  }
}

$nsis = Get-LockFile "nsis"
$nsisArchive = Get-Archive -Entry $nsis -Name "nsis" -Force:$Force
$nsisInstall = Join-Path $RepoRoot $nsis.install_dir
$nsisReady = $true
foreach ($relative in $nsis.required_files) {
  if (-not (Test-Path -LiteralPath (Join-Path $nsisInstall $relative))) {
    $nsisReady = $false
    break
  }
}

if ($nsisReady) {
  Write-Host "SKIP nsis: already installed"
} else {
  if (Test-Path -LiteralPath $nsisInstall) {
    Remove-Item -LiteralPath $nsisInstall -Recurse -Force
  }
  New-Item -ItemType Directory -Path (Split-Path -Parent $nsisInstall) -Force | Out-Null
  Write-Host "INSTALL nsis -> $nsisInstall"
  Start-Process -FilePath $nsisArchive -ArgumentList "/S /D=$nsisInstall" -Wait
  foreach ($relative in $nsis.required_files) {
    if (-not (Test-Path -LiteralPath (Join-Path $nsisInstall $relative))) {
      throw "nsis: installer did not produce $relative"
    }
  }
}

Write-Host "Dependencies are ready under .deps ($TargetName)"
