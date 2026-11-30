#Requires -Version 5.1
<#
.SYNOPSIS
Verifies decoded PCM SHA-256 golden values across local fixtures.
This is the executable form of CRAFT.md section 8.4 (cross-platform parity):
run the same script on each platform and compare results.
#>

param(
  [string]$Probe = (Join-Path $PSScriptRoot "..\..\build\windows\x64-vs2026\src\core\Debug\nope_probe.exe"),
  [string]$FixturesDir = (Join-Path $PSScriptRoot "..\..\build\fixtures"),
  [string]$GoldenFile = (Join-Path $PSScriptRoot "pcm-golden.json"),
  [switch]$UpdateGolden
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $Probe)) {
  throw "nope_probe not found at $Probe"
}
if (-not (Test-Path -LiteralPath $GoldenFile)) {
  throw "golden file not found at $GoldenFile"
}

$golden = Get-Content -LiteralPath $GoldenFile -Raw | ConvertFrom-Json
$failed = 0
$results = @{}

foreach ($entry in $golden.fixtures) {
  $path = Join-Path $FixturesDir $entry.name
  if (-not (Test-Path -LiteralPath $path)) {
    Write-Host "SKIP $($entry.name): fixture not generated"
    continue
  }

  $lines = & $Probe --pcm $path 2>&1
  if ($LASTEXITCODE -ne 0) {
    Write-Host "FAIL $($entry.name): probe exited with $LASTEXITCODE"
    Write-Host ($lines -join "`n")
    $failed++
    continue
  }

  $digestLine = $lines | Where-Object { $_ -match '^sha256: ' } | Select-Object -First 1
  if (-not $digestLine) {
    Write-Host "FAIL $($entry.name): no sha256 in probe output"
    $failed++
    continue
  }

  $digest = ($digestLine -replace '^sha256: ', '').Trim()
  $results[$entry.name] = $digest

  if ($UpdateGolden) {
    $entry.sha256 = $digest
    Write-Host "UPDATE $($entry.name): $digest"
  } elseif ($digest -ne $entry.sha256) {
    Write-Host "FAIL $($entry.name): expected $($entry.sha256), got $digest"
    $failed++
  } else {
    Write-Host "PASS $($entry.name): $digest"
  }
}

if ($UpdateGolden) {
  $golden | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $GoldenFile -Encoding utf8
  Write-Host "Golden file updated: $GoldenFile"
  exit 0
}

if ($failed -gt 0) {
  Write-Host "$failed fixture(s) failed"
  exit 1
}

Write-Host "All fixtures matched golden values"
