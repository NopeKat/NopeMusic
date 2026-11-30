#Requires -Version 5.1
<#
.SYNOPSIS
Downloads and verifies the pinned third-party dependencies declared in
tools/deps/*.lock.json. PowerShell only, matching the repository constraint.

.DESCRIPTION
Each lock file pins a single archive by URL, byte size and SHA-256. The archive
is cached under .deps/cache and extracted into the layout the build expects:
FFmpeg into .deps/install/windows-x64 (flattened) and SQLite into .deps/src.

.PARAMETER Force
Re-downloads archives even when the cache already holds a matching file.
#>
param(
  [switch]$Force
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path

function Get-LockFile {
  param([string]$Name)
  $path = Join-Path $PSScriptRoot "$Name.lock.json"
  if (-not (Test-Path -LiteralPath $path)) {
    throw "lock file not found: $path"
  }
  return Get-Content -LiteralPath $path -Raw | ConvertFrom-Json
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
  param($Lock, [switch]$Force)
  $cachePath = Join-Path $RepoRoot $Lock.cache_file
  $cacheDir = Split-Path -Parent $cachePath
  if (-not (Test-Path -LiteralPath $cacheDir)) {
    New-Item -ItemType Directory -Path $cacheDir -Force | Out-Null
  }

  if ($Force -or -not (Test-Path -LiteralPath $cachePath)) {
    Write-Host "DOWNLOAD $($Lock.name): $($Lock.url)"
    $tempPath = "$cachePath.download"
    Invoke-WebRequest -Uri $Lock.url -OutFile $tempPath -UseBasicParsing
    if (-not (Test-Archive -Path $tempPath -Size $Lock.size -Sha256 $Lock.sha256)) {
      Remove-Item -LiteralPath $tempPath -Force
      throw "$($Lock.name): downloaded archive failed size or SHA-256 verification"
    }
    Move-Item -LiteralPath $tempPath -Destination $cachePath -Force
  }

  if (-not (Test-Archive -Path $cachePath -Size $Lock.size -Sha256 $Lock.sha256)) {
    throw "$($Lock.name): cached archive does not match the lock file"
  }
  return $cachePath
}

function Expand-IfMissing {
  param([string]$Archive, [string]$Destination, [string[]]$RequiredFiles, [string]$Name)
  $missing = $false
  foreach ($relative in $RequiredFiles) {
    if (-not (Test-Path -LiteralPath (Join-Path $Destination $relative))) {
      $missing = $true
      break
    }
  }
  if (-not $missing) {
    Write-Host "SKIP ${Name}: already extracted"
    return
  }

  Write-Host "EXTRACT $Name -> $Destination"
  if (Test-Path -LiteralPath $Destination) {
    Remove-Item -LiteralPath $Destination -Recurse -Force
  }
  New-Item -ItemType Directory -Path $Destination -Force | Out-Null
  Expand-Archive -LiteralPath $Archive -DestinationPath $Destination -Force
}

$ffmpeg = Get-LockFile "ffmpeg"
$ffmpegArchive = Get-Archive -Lock $ffmpeg -Force:$Force
$ffmpegInstall = Join-Path $RepoRoot $ffmpeg.extract_to
$ffmpegStaged = Join-Path $RepoRoot ".deps/staging/ffmpeg"

$ffmpegReady = $true
foreach ($relative in $ffmpeg.required_files) {
  if (-not (Test-Path -LiteralPath (Join-Path $ffmpegInstall $relative))) {
    $ffmpegReady = $false
    break
  }
}

if ($ffmpegReady) {
  Write-Host "SKIP ffmpeg: already installed"
} else {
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
$sqliteArchive = Get-Archive -Lock $sqlite -Force:$Force
$sqliteExtract = Join-Path $RepoRoot $sqlite.extract_to
Expand-IfMissing -Archive $sqliteArchive -Destination $sqliteExtract `
  -RequiredFiles @("sqlite-amalgamation-3500400/sqlite3.c") -Name "sqlite"

Write-Host "Dependencies are ready under .deps"
