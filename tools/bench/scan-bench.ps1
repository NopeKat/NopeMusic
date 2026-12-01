#Requires -Version 5.1
<#
.SYNOPSIS
Measures media library scan performance against CRAFTS.md 8.6.

.DESCRIPTION
Generates many tiny silent WAV files (default 10000), runs nope_probe --scan
twice and checks the first scan against 60 s and the incremental rescan against
5 s. Generated data and the database live under build/bench and are ignored.

.PARAMETER Count
Number of tracks to generate.

.PARAMETER WorkDir
Directory for the generated library. Defaults to build/bench.

.PARAMETER Probe
Path to nope_probe.exe. Defaults to the windows-x64-debug build output.

.PARAMETER Keep
Keeps the benchmark database after the run.
#>
param(
  [int]$Count = 10000,
  [string]$WorkDir,
  [string]$Probe,
  [switch]$Keep
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
if (-not $WorkDir) {
  $WorkDir = Join-Path $RepoRoot "build\bench"
}
if (-not $Probe) {
  $Probe = Join-Path $RepoRoot "build\windows\x64-vs2026\src\core\Debug\nope_probe.exe"
}

if (-not (Test-Path -LiteralPath $Probe)) {
  throw "nope_probe not found at $Probe; build the core first"
}

$MusicDir = Join-Path $WorkDir "music"
$Database = Join-Path $WorkDir "bench.db"
New-Item -ItemType Directory -Path $MusicDir -Force | Out-Null

$existing = @(Get-ChildItem -LiteralPath $MusicDir -Filter "track*.wav" -File -ErrorAction SilentlyContinue)
if ($existing.Count -lt $Count) {
  Write-Host "Generating $Count silent WAV fixtures in $MusicDir"
  . (Join-Path $PSScriptRoot "wav-fixtures.ps1")
  New-SilentWavLibrary -Directory $MusicDir -Count $Count | Out-Null
}

foreach ($suffix in @("", "-wal", "-shm")) {
  $path = "$Database$suffix"
  if (Test-Path -LiteralPath $path) {
    Remove-Item -LiteralPath $path -Force
  }
}

function Invoke-Scan {
  param([string]$Label)
  $output = & $Probe --scan $Database $MusicDir
  if ($LASTEXITCODE -ne 0) {
    throw "$Label failed with exit code $LASTEXITCODE"
  }
  $elapsed = 0
  foreach ($line in $output) {
    Write-Host "  $line"
    if ($line -match '^elapsed_ms:\s*(\d+)$') {
      $elapsed = [int]$Matches[1]
    }
  }
  return $elapsed
}

Write-Host "First scan (cold):"
$first = Invoke-Scan "first scan"
Write-Host "Second scan (incremental):"
$second = Invoke-Scan "second scan"

if (-not $Keep) {
  foreach ($suffix in @("", "-wal", "-shm")) {
    $path = "$Database$suffix"
    if (Test-Path -LiteralPath $path) {
      Remove-Item -LiteralPath $path -Force
    }
  }
}

Write-Host "first=${first}ms (limit 60000), incremental=${second}ms (limit 5000)"
if ($first -gt 60000) {
  Write-Host "FAIL: first scan exceeded 60 s"
  exit 1
}
if ($second -gt 5000) {
  Write-Host "FAIL: incremental scan exceeded 5 s"
  exit 1
}
Write-Host "PASS"
