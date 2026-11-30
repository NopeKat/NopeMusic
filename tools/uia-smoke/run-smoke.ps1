#Requires -Version 5.1
<#
.SYNOPSIS
Runs the UIA smoke test for the WinUI shell on an interactive desktop.

.DESCRIPTION
Backs up %APPDATA%/%LOCALAPPDATA% NopeMusic data, seeds a settings file with a
generated 30 s fixture folder, runs the shell, drives it through UIA (wait for
tracks, double click, pause, resume, close-to-tray) and restores the previous
app data afterwards. The shell must be built first.
#>
param(
  [string]$App,
  [switch]$KeepFixtures
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path

if (-not $App) {
  $App = Join-Path $RepoRoot "src\windows\NopeMusic.App\bin\Debug\net10.0-windows10.0.26100.0\NopeMusic.App.exe"
}
if (-not (Test-Path -LiteralPath $App)) {
  throw "shell not built: $App"
}

$fixtures = Join-Path $RepoRoot "build\uia-fixtures"
$track = Join-Path $fixtures "smoke_long.wav"
New-Item -ItemType Directory -Path $fixtures -Force | Out-Null
if (-not (Test-Path -LiteralPath $track)) {
  $ffmpeg = Join-Path $RepoRoot ".deps\install\windows-x64\bin\ffmpeg.exe"
  if (-not (Test-Path -LiteralPath $ffmpeg)) {
    throw "ffmpeg not found at $ffmpeg; run tools/deps/fetch-deps.ps1"
  }
  & $ffmpeg -hide_banner -loglevel error -f lavfi `
    -i "anullsrc=r=44100:cl=stereo" -t 30 -c:a pcm_s16le -y $track
  if ($LASTEXITCODE -ne 0) {
    throw "failed to generate the smoke fixture"
  }
}

$roaming = Join-Path $env:APPDATA "NopeMusic"
$local = Join-Path $env:LOCALAPPDATA "NopeMusic"
$backup = Join-Path ([System.IO.Path]::GetTempPath()) ("nope-uia-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $backup -Force | Out-Null
$hadRoaming = Test-Path -LiteralPath $roaming
$hadLocal = Test-Path -LiteralPath $local
if ($hadRoaming) { Move-Item -LiteralPath $roaming -Destination (Join-Path $backup "roaming") }
if ($hadLocal) { Move-Item -LiteralPath $local -Destination (Join-Path $backup "local") }

$exitCode = 1
try {
  New-Item -ItemType Directory -Path $roaming -Force | Out-Null
  $settings = [ordered]@{
    version      = 1
    Language     = "zh"
    Theme        = "system"
    Volume       = 60
    Muted        = $false
    RepeatMode   = 0
    LastScanRoot = $fixtures
    Window       = [ordered]@{ X = 120; Y = 100; Width = 1100; Height = 760; Valid = $true }
  }
  $settings | ConvertTo-Json -Depth 5 |
    Set-Content -LiteralPath (Join-Path $roaming "settings.json") -Encoding utf8

  Push-Location $RepoRoot
  try {
    & dotnet build "tools\uia-smoke\UiaSmoke.csproj" -c Debug --nologo
    if ($LASTEXITCODE -ne 0) {
      throw "failed to build the UIA smoke runner"
    }
  }
  finally {
    Pop-Location
  }

  $runner = Join-Path $RepoRoot "tools\uia-smoke\bin\Debug\net10.0-windows\UiaSmoke.exe"
  & $runner $App
  $exitCode = $LASTEXITCODE
}
finally {
  Get-Process "NopeMusic.App" -ErrorAction SilentlyContinue |
    Stop-Process -Force -ErrorAction SilentlyContinue
  if (Test-Path -LiteralPath $roaming) {
    Remove-Item -LiteralPath $roaming -Recurse -Force -ErrorAction SilentlyContinue
  }
  if (Test-Path -LiteralPath $local) {
    Remove-Item -LiteralPath $local -Recurse -Force -ErrorAction SilentlyContinue
  }
  if ($hadRoaming) {
    Move-Item -LiteralPath (Join-Path $backup "roaming") -Destination $roaming -ErrorAction SilentlyContinue
  }
  if ($hadLocal) {
    Move-Item -LiteralPath (Join-Path $backup "local") -Destination $local -ErrorAction SilentlyContinue
  }
  Remove-Item -LiteralPath $backup -Recurse -Force -ErrorAction SilentlyContinue
  if (-not $KeepFixtures) {
    Remove-Item -LiteralPath $fixtures -Recurse -Force -ErrorAction SilentlyContinue
  }
}

exit $exitCode
