#Requires -Version 5.1
<#
.SYNOPSIS
Verifies the pinned third-party dependencies without touching the network.

.DESCRIPTION
Checks every tools/deps/*.lock.json archive in .deps/cache for byte size and
SHA-256, then confirms the files the build consumes are present. Exits with a
non-zero code when anything is missing or mismatched.
#>
$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$failed = 0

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
  param($Lock)
  $path = Join-Path $RepoRoot $Lock.cache_file
  if (-not (Test-Path -LiteralPath $path)) {
    Write-Host "FAIL $($Lock.name): archive not cached at $($Lock.cache_file)"
    $script:failed++
    return
  }

  $item = Get-Item -LiteralPath $path
  if ($item.Length -ne $Lock.size) {
    Write-Host "FAIL $($Lock.name): size $($item.Length) != $($Lock.size)"
    $script:failed++
    return
  }

  $actual = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
  if ($actual -ne $Lock.sha256.ToLowerInvariant()) {
    Write-Host "FAIL $($Lock.name): sha256 $actual != $($Lock.sha256)"
    $script:failed++
    return
  }

  Write-Host "PASS $($Lock.name) archive: $actual"
}

function Test-RequiredFiles {
  param($Lock)
  $install = Join-Path $RepoRoot $Lock.extract_to
  foreach ($relative in $Lock.required_files) {
    $path = Join-Path $install $relative
    if (-not (Test-Path -LiteralPath $path)) {
      Write-Host "FAIL $($Lock.name): missing $relative"
      $script:failed++
    }
  }
}

$ffmpeg = Read-Lock "ffmpeg"
if ($ffmpeg) {
  Test-CachedArchive -Lock $ffmpeg
  Test-RequiredFiles -Lock $ffmpeg
}

$sqlite = Read-Lock "sqlite"
if ($sqlite) {
  Test-CachedArchive -Lock $sqlite
  $sqliteC = Join-Path (Join-Path $RepoRoot $sqlite.extract_to) "sqlite-amalgamation-3500400/sqlite3.c"
  $sqliteH = Join-Path (Join-Path $RepoRoot $sqlite.extract_to) "sqlite-amalgamation-3500400/sqlite3.h"
  foreach ($path in @($sqliteC, $sqliteH)) {
    if (-not (Test-Path -LiteralPath $path)) {
      Write-Host "FAIL sqlite: missing $path"
      $script:failed++
    }
  }
}

if ($failed -gt 0) {
  Write-Host "$failed check(s) failed; run tools/deps/fetch-deps.ps1"
  exit 1
}

Write-Host "All pinned dependencies verified"
