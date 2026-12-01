#Requires -Version 5.1
<#
.SYNOPSIS
Verifies the pinned third-party dependencies without touching the network.

.DESCRIPTION
Checks cached archives for byte size and SHA-256, then confirms the files the
build consumes are present. FFmpeg is verified for a target (defaults to the
current platform). Exits non-zero when anything is missing or mismatched.

.PARAMETER Target
Dependency target such as windows-x64. Defaults to the current platform.
#>
param(
  [string]$Target
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$failed = 0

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

function Read-Lock {
  param([string]$Name)
  $path = Join-Path $PSScriptRoot "$Name.lock.json"
  if (-not (Test-Path -LiteralPath $path)) {
    Write-Host "FAIL ${Name}: lock file missing"
    $script:failed++
    return $null
  }
  return Get-Content -LiteralPath $path -Raw | ConvertFrom-Json
}

function Test-CachedArchive {
  param($Entry, [string]$Name)
  $path = Join-Path $RepoRoot $Entry.cache_file
  if (-not (Test-Path -LiteralPath $path)) {
    Write-Host "FAIL ${Name}: archive not cached at $($Entry.cache_file)"
    $script:failed++
    return
  }

  $item = Get-Item -LiteralPath $path
  if ($item.Length -ne $Entry.size) {
    Write-Host "FAIL ${Name}: size $($item.Length) != $($Entry.size)"
    $script:failed++
    return
  }

  $actual = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
  if ($actual -ne $Entry.sha256.ToLowerInvariant()) {
    Write-Host "FAIL ${Name}: sha256 $actual != $($Entry.sha256)"
    $script:failed++
    return
  }

  Write-Host "PASS ${Name} archive: $actual"
}

$TargetName = if ($Target) { $Target } else { Get-DefaultTarget }

$ffmpeg = Read-Lock "ffmpeg"
if ($ffmpeg) {
  $property = $ffmpeg.targets.PSObject.Properties[$TargetName]
  if (-not $property) {
    Write-Host "FAIL ffmpeg: target '$TargetName' is not registered; see ISSUES.md ISSUE-002"
    $script:failed++
  } else {
    $ffmpegTarget = $property.Value
    Test-CachedArchive -Entry $ffmpegTarget -Name "ffmpeg ($TargetName)"
    $install = Join-Path $RepoRoot $ffmpegTarget.extract_to
    foreach ($relative in $ffmpegTarget.required_files) {
      if (-not (Test-Path -LiteralPath (Join-Path $install $relative))) {
        Write-Host "FAIL ffmpeg: missing $relative"
        $script:failed++
      }
    }
  }
}

$sqlite = Read-Lock "sqlite"
if ($sqlite) {
  Test-CachedArchive -Entry $sqlite -Name "sqlite"
  $sqliteDirectory = [System.IO.Path]::GetFileNameWithoutExtension($sqlite.asset)
  $source = Join-Path (Join-Path $RepoRoot $sqlite.extract_to) $sqliteDirectory
  foreach ($file in @("sqlite3.c", "sqlite3.h")) {
    if (-not (Test-Path -LiteralPath (Join-Path $source $file))) {
      Write-Host "FAIL sqlite: missing $file"
      $script:failed++
    }
  }
}

$nsis = Read-Lock "nsis"
if ($nsis) {
  Test-CachedArchive -Entry $nsis -Name "nsis"
  $install = Join-Path $RepoRoot $nsis.install_dir
  foreach ($relative in $nsis.required_files) {
    if (-not (Test-Path -LiteralPath (Join-Path $install $relative))) {
      Write-Host "FAIL nsis: missing $relative"
      $script:failed++
    }
  }
  $makensis = Join-Path $install "makensis.exe"
  if (Test-Path -LiteralPath $makensis) {
    $version = (& $makensis /VERSION | Out-String).Trim()
    if ($version -ne "v$($nsis.version)") {
      Write-Host "FAIL nsis: version $version != v$($nsis.version)"
      $script:failed++
    } else {
      Write-Host "PASS nsis version: $version"
    }
  }
}

if ($failed -gt 0) {
  Write-Host "$failed check(s) failed; run tools/deps/fetch-deps.ps1"
  exit 1
}

Write-Host "All pinned dependencies verified ($TargetName)"
