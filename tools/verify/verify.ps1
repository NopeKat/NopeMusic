#Requires -Version 5.1
<#
.SYNOPSIS
One-click local verification: dependencies, build, tests, golden PCM, shell and
the UIA smoke test. Keeps the repository free of CI by design.

.PARAMETER IncludeBench
Also runs the 10k scan benchmark (slower).

.PARAMETER IncludePerf
Also runs the Windows performance baseline (cold start, idle memory,
playback cpu). Needs an interactive desktop like the UIA smoke test.

.PARAMETER IncludePackaging
Also builds the Windows NSIS installer and portable exe for the x64 / Release /
nightly / self-contained matrix cell. Kept manual and outside CI.

.PARAMETER SkipShellTests
Skips the UI-free shell assertions in tools/shell-tests, which run by default.

.PARAMETER SkipSmoke
Skips the UIA smoke test (use in non-interactive sessions).
#>
param(
  [switch]$IncludeBench,
  [switch]$IncludePerf,
  [switch]$IncludePackaging,
  [switch]$SkipShellTests,
  [switch]$SkipSmoke
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$failed = New-Object System.Collections.Generic.List[string]

function Invoke-Step {
  param([string]$Name, [scriptblock]$Action)
  Write-Host ""
  Write-Host "== $Name =="
  try {
    Push-Location $RepoRoot
    try {
      & $Action
      if ($LASTEXITCODE -ne 0 -and $null -ne $LASTEXITCODE) {
        throw "exit code $LASTEXITCODE"
      }
    }
    finally {
      Pop-Location
    }
    Write-Host "PASS $Name"
  }
  catch {
    Write-Host "FAIL ${Name}: $_"
    $script:failed.Add($Name)
  }
}

Invoke-Step "dependencies" {
  & pwsh -NoProfile -File (Join-Path $RepoRoot "tools\deps\verify-deps.ps1")
}

Invoke-Step "configure" {
  cmake --preset windows-x64-debug | Out-Null
}

Invoke-Step "build core" {
  cmake --build --preset windows-x64-debug | Out-Null
}

Invoke-Step "core tests" {
  ctest --preset windows-x64-debug --output-on-failure | Out-Null
}

Invoke-Step "golden PCM" {
  & pwsh -NoProfile -File (Join-Path $RepoRoot "tools\fixtures\check-pcm.ps1") | Out-Null
}

Invoke-Step "shell build" {
  & dotnet build (Join-Path $RepoRoot "src\windows\NopeMusic.App\NopeMusic.App.csproj") `
    -c Debug --nologo | Out-Null
}

if (-not $SkipShellTests) {
  Invoke-Step "shell tests" {
    & dotnet run --project (Join-Path $RepoRoot "tools\shell-tests\ShellTests.csproj") `
      -c Debug --nologo
  }
}

if ($IncludePackaging) {
  Invoke-Step "windows packaging" {
    & pwsh -NoProfile -File (Join-Path $RepoRoot "tools\packaging\pack-windows.ps1") `
      -Architecture x64 -Configuration Release -Channel nightly `
      -RuntimeMode self-contained -Form both | Out-Null
  }
}

if (-not $SkipSmoke) {
  Invoke-Step "uia smoke" {
    & pwsh -NoProfile -File (Join-Path $RepoRoot "tools\uia-smoke\run-smoke.ps1")
  }
}

if ($IncludeBench) {
  Invoke-Step "scan benchmark" {
    & pwsh -NoProfile -File (Join-Path $RepoRoot "tools\bench\scan-bench.ps1")
  }
}

if ($IncludePerf) {
  Invoke-Step "performance baseline" {
    & pwsh -NoProfile -File (Join-Path $RepoRoot "tools\perf\perf-bench.ps1")
  }
}

Write-Host ""
if ($failed.Count -gt 0) {
  Write-Host ("FAILED: " + ($failed -join ", "))
  exit 1
}
Write-Host "All verification steps passed"
