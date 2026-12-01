#Requires -Version 5.1
<#
.SYNOPSIS
Measures the Windows performance baseline defined in CRAFTS.md 8.6.

.DESCRIPTION
Covers the three metrics that had no program before: cold start to
interactive, idle memory and playback CPU. Scanning is already measured by
scan-bench.ps1.

What it does, per pass:
  1. backs up %APPDATA%\NopeMusic and %LOCALAPPDATA%\NopeMusic,
  2. seeds settings.json with a generated fixture folder,
  3. indexes that folder with nope_probe so the shell opens with a warm
     library (no first-run scan inside the measurement),
  4. warms the shell once, then measures the second launch,
  5. restores the previous app data and kills leftovers.

Measurement definitions:
  cold start   process start -> main window visible and the track list has at
               least one row (that is when the shell is interactive).
               Measured with a warm file cache and an already indexed 10k track
               library, so it excludes first-install antivirus paging.
  idle memory  private committed bytes after $IdleSeconds of no interaction.
               This is the number the task manager charges to the app; the
               total working set is reported as a reference because it also
               counts pages shared with the WinUI and .NET frameworks.
  playback CPU percent of ONE core, averaged over $PlaySeconds while a single
               long track plays; the shell is foreground and not paused.

Builds the core and the shell itself unless -SkipBuild is given. The run takes
about two minutes.

This script takes over the machine: it closes any running NopeMusic.App, moves
%APPDATA%\NopeMusic and %LOCALAPPDATA%\NopeMusic aside for the duration, keeps
the shell window in the foreground, plays a silent fixture and restores the
previous app data afterwards. Do not run it while you are using the app.

.PARAMETER App
Path to NopeMusic.App.exe. Defaults to the build output of -Configuration.

.PARAMETER Configuration
Debug or Release. Defaults to Release: the baseline exists to validate the
shipping build, and a Debug core decodes several times slower.

.PARAMETER SkipBuild
Reuses the existing core and shell outputs instead of rebuilding them.

.PARAMETER Tracks
Library size for the cold start and idle passes. Defaults to 10000.

.PARAMETER Albums
How many albums the fixtures spread over. Defaults to 200. Zero drops all
RIFF INFO tags, which also makes the album and artist views empty.

.PARAMETER Artists
How many artists the fixtures spread over. Defaults to 50.

.PARAMETER IdleSeconds
How long to wait before sampling idle memory. Defaults to 20.

.PARAMETER ColdRuns
How many launches to time; the median is compared with the target because a
single launch varies by a few hundred milliseconds. Defaults to 3.

.PARAMETER PlaySeconds
CPU sampling window during playback. Defaults to 30.

.PARAMETER LongTrackSeconds
Length of the playback fixture. Must exceed $PlaySeconds plus slack.

.PARAMETER NoWarmup
Skips the throwaway launches that warm the loader and the file cache.

.PARAMETER WarmupRuns
How many throwaway launches to run first. Defaults to 3: on a freshly built
exe the first launches are dominated by loader and antivirus work, and runs
inside one session mostly measure how warm the cache already is.

.PARAMETER Json
Writes the result to this file. Defaults to build/perf/perf-<configuration>.json.

.PARAMETER Keep
Keeps the generated fixtures under build/perf for inspection. The saved app
data is restored either way.
#>
param(
  [string]$App,
  [ValidateSet("Debug", "Release")][string]$Configuration = "Release",
  [int]$Tracks = 10000,
  [int]$Albums = 200,
  [int]$Artists = 50,
  [int]$IdleSeconds = 20,
  [ValidateRange(1, 5)][int]$ColdRuns = 3,
  [int]$PlaySeconds = 30,
  [int]$LongTrackSeconds = 180,
  [int]$Timeout = 120,
  [switch]$NoWarmup,
  [ValidateRange(1, 8)][int]$WarmupRuns = 3,
  [switch]$SkipBuild,
  [string]$Json,
  [switch]$Keep
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path

$configName = $Configuration.ToLower()
$presetName = "windows-x64-$configName"
$coreOut = Join-Path $RepoRoot "build\windows\x64-vs2026\src\core\$Configuration"
$probe = Join-Path $coreOut "nope_probe.exe"

if (-not $App) {
  $App = Join-Path $RepoRoot `
    "src\windows\NopeMusic.App\bin\$Configuration\net10.0-windows10.0.26100.0\NopeMusic.App.exe"
}

if (-not $SkipBuild) {
  Write-Host "== build ($Configuration) =="

  # Some shells hand MSBuild a process environment that carries several
  # spellings of PATH at once; MSBuild then fails with MSB6001 before it ever
  # starts CL.exe. Collapsing them to a single key is a no-op when the
  # environment is already clean.
  $pathValue = [Environment]::GetEnvironmentVariable("Path", "Process")
  foreach ($key in @("Path", "PATH", "path")) {
    [Environment]::SetEnvironmentVariable($key, $null, "Process")
  }
  if ($pathValue) {
    [Environment]::SetEnvironmentVariable("Path", $pathValue, "Process")
  }

  Push-Location $RepoRoot
  try {
    & cmake --build --preset $presetName | Out-Null
    if ($LASTEXITCODE -ne 0) {
      throw "failed to build the native core ($Configuration)"
    }
    & dotnet build "src\windows\NopeMusic.App\NopeMusic.App.csproj" `
      -c $Configuration --nologo | Out-Null
    if ($LASTEXITCODE -ne 0) {
      throw "failed to build the shell ($Configuration)"
    }
  }
  finally {
    Pop-Location
  }
}

if (-not (Test-Path -LiteralPath $probe)) {
  throw "nope_probe not found: $probe; build the core first"
}
if (-not (Test-Path -LiteralPath $App)) {
  throw "shell not built: $App"
}
$App = (Resolve-Path -LiteralPath $App).Path
if (-not $Json) {
  $Json = Join-Path $RepoRoot "build\perf\perf-$configName.json"
}
if ($LongTrackSeconds -le ($PlaySeconds + 30)) {
  throw "LongTrackSeconds must exceed PlaySeconds + 30"
}

$work = Join-Path $RepoRoot "build\perf"
$library = Join-Path $work "library"
$playback = Join-Path $work "playback"
$roaming = Join-Path $env:APPDATA "NopeMusic"
$local = Join-Path $env:LOCALAPPDATA "NopeMusic"

# ---------------------------------------------------------------- fixtures

. (Join-Path $RepoRoot "tools\bench\wav-fixtures.ps1")

$existing = @(Get-ChildItem -LiteralPath $library -Filter "track*.wav" `
    -File -ErrorAction SilentlyContinue)

# The fixture shape decides what the baseline can see: with no album or artist
# tags the aggregate queries cost nothing and the album view stays empty. The
# stamp keeps stale fixtures from silently measuring the wrong library.
$stamp = [ordered]@{
  tracks          = $Tracks
  albums          = $Albums
  artists         = $Artists
  sampleRate      = 8000
  durationSeconds = 0.1
}
$stampJson = $stamp | ConvertTo-Json -Compress
$stampPath = Join-Path $library "fixtures.json"
$stampCurrent = $false
if (Test-Path -LiteralPath $stampPath) {
  try {
    $stampCurrent = ((Get-Content -LiteralPath $stampPath -Raw).Trim() -eq $stampJson)
  }
  catch {
    $stampCurrent = $false
  }
}

if ($existing.Count -lt $Tracks -or -not $stampCurrent) {
  Write-Host ("Generating {0} tagged WAV fixtures ({1} albums, {2} artists) in {3}" -f `
      $Tracks, $Albums, $Artists, $library)
  if ($existing.Count -gt 0) {
    Remove-Item -LiteralPath $library -Recurse -Force -ErrorAction SilentlyContinue
  }
  New-SilentWavLibrary -Directory $library -Count $Tracks -Albums $Albums `
    -Artists $Artists | Out-Null
  Set-Content -LiteralPath $stampPath -Value $stampJson -Encoding utf8
}

$longTrack = Join-Path $playback "longtrack00000.wav"
if (-not (Test-Path -LiteralPath $longTrack)) {
  Write-Host "Generating a ${LongTrackSeconds}s playback fixture in $playback"
  New-SilentWavLibrary -Directory $playback -Count 1 -SampleRate 44100 `
    -DurationSeconds $LongTrackSeconds -Prefix "longtrack" | Out-Null
}

# ------------------------------------------------------------------ runner

Push-Location $RepoRoot
try {
  & dotnet build "tools\perf\PerfRunner.csproj" -c Debug --nologo | Out-Null
  if ($LASTEXITCODE -ne 0) {
    throw "failed to build the performance runner"
  }
}
finally {
  Pop-Location
}
$runner = Join-Path $RepoRoot "tools\perf\bin\Debug\net10.0-windows\PerfRunner.exe"
if (-not (Test-Path -LiteralPath $runner)) {
  throw "performance runner not found: $runner"
}

# ------------------------------------------------------------- app data i/o

$backup = Join-Path ([System.IO.Path]::GetTempPath()) `
  ("nope-perf-" + [Guid]::NewGuid().ToString("N"))
$hadRoaming = Test-Path -LiteralPath $roaming
$hadLocal = Test-Path -LiteralPath $local

function Stop-Shell {
  Get-Process "NopeMusic.App" -ErrorAction SilentlyContinue |
    Stop-Process -Force -ErrorAction SilentlyContinue
  Start-Sleep -Milliseconds 500
}

function Reset-AppData {
  Stop-Shell
  foreach ($path in @($roaming, $local)) {
    if (Test-Path -LiteralPath $path) {
      Remove-Item -LiteralPath $path -Recurse -Force -ErrorAction SilentlyContinue
    }
  }
  New-Item -ItemType Directory -Path $roaming -Force | Out-Null
  New-Item -ItemType Directory -Path $local -Force | Out-Null
}

function Set-ScanRoot {
  param([string]$Root)
  $settings = [ordered]@{
    version      = 1
    Language     = "zh"
    Theme        = "system"
    Volume       = 60
    Muted        = $false
    RepeatMode   = 0
    LastScanRoot = $Root
    Window       = [ordered]@{
      X = 120; Y = 100; Width = 1100; Height = 760; Valid = $true
    }
  }
  $settings | ConvertTo-Json -Depth 5 |
    Set-Content -LiteralPath (Join-Path $roaming "settings.json") -Encoding utf8
}

# Index the fixture folder with the core probe so the shell never has to scan
# inside the measurement window.
function Initialize-Library {
  param([string]$Root)
  $database = Join-Path $local "library.db"
  $output = & $probe --scan $database $Root
  if ($LASTEXITCODE -ne 0) {
    throw "nope_probe --scan failed for $Root with exit code $LASTEXITCODE"
  }
  $tracks = 0
  foreach ($line in $output) {
    if ($line -match '^tracks:\s*(\d+)$') {
      $tracks = [int]$Matches[1]
    }
  }
  if ($tracks -le 0) {
    throw "library index is empty for $Root"
  }
  return $tracks
}

function Invoke-Runner {
  param([string]$Mode, [int]$Seconds)
  $raw = & $runner $Mode $App $Seconds $Timeout
  $exit = $LASTEXITCODE
  $text = ($raw | Where-Object { $_ -match '^\s*\{' } | Select-Object -Last 1)
  if (-not $text) {
    throw "the runner produced no JSON for mode $Mode (exit $exit)"
  }
  $result = $text | ConvertFrom-Json
  if ($exit -ne 0 -or -not $result.ok) {
    throw "runner failed for mode ${Mode}: $($result.error)"
  }
  return $result
}

function Get-Median {
  param([object]$Values)
  $sorted = @($Values | Sort-Object)
  if ($sorted.Count -eq 0) {
    return $null
  }
  return $sorted[[int][math]::Floor($sorted.Count / 2)]
}

# ------------------------------------------------------------------- passes

$tracksIndexed = 0
$cold = $null
$play = $null
$failures = New-Object System.Collections.Generic.List[string]

try {
  # The profile swap happens inside the try so that a half finished move still
  # reaches the restore in the finally block instead of stranding the profile.
  Stop-Shell
  New-Item -ItemType Directory -Path $backup -Force | Out-Null
  if ($hadRoaming) {
    Move-Item -LiteralPath $roaming -Destination (Join-Path $backup "roaming")
  }
  if ($hadLocal) {
    Move-Item -LiteralPath $local -Destination (Join-Path $backup "local")
  }

  Write-Host ""
  Write-Host "== cold start and idle =="
  Reset-AppData
  Set-ScanRoot $library
  $tracksIndexed = Initialize-Library $library
  Write-Host "indexed $tracksIndexed tracks"
  if (-not $NoWarmup) {
    for ($warm = 1; $warm -le $WarmupRuns; $warm++) {
      Invoke-Runner "cold" 1 | Out-Null
    }
    Write-Host "warm-up launches done ($WarmupRuns)"
  }
  $coldStarts = New-Object System.Collections.Generic.List[double]
  $inAppTracks = New-Object System.Collections.Generic.List[double]
  $inAppViews = New-Object System.Collections.Generic.List[double]
  $tracksPhase = New-Object System.Collections.Generic.List[double]
  $viewsPhase = New-Object System.Collections.Generic.List[double]
  for ($run = 1; $run -le $ColdRuns; $run++) {
    $idle = if ($run -eq $ColdRuns) { $IdleSeconds } else { 0 }
    $result = Invoke-Runner "cold" $idle
    $coldStarts.Add([double]$result.coldStartMs) | Out-Null
    if ($null -ne $result.inAppTracksMs) {
      $inAppTracks.Add([double]$result.inAppTracksMs) | Out-Null
    }
    if ($null -ne $result.inAppViewsMs) {
      $inAppViews.Add([double]$result.inAppViewsMs) | Out-Null
    }
    if ($null -ne $result.tracksPhaseMs) {
      $tracksPhase.Add([double]$result.tracksPhaseMs) | Out-Null
    }
    if ($null -ne $result.viewsPhaseMs) {
      $viewsPhase.Add([double]$result.viewsPhaseMs) | Out-Null
    }
    Write-Host ("  run {0}: cold start {1:N0} ms, tracks ready {2:N0} ms" -f `
        $run, $result.coldStartMs, $result.inAppTracksMs)
    if ($run -eq $ColdRuns) {
      $cold = $result
    }
  }
  $sorted = @($coldStarts | Sort-Object)
  $coldStartMs = $sorted[[int][math]::Floor($sorted.Count / 2)]
  $coldMinMs = $sorted[0]
  $coldMaxMs = $sorted[$sorted.Count - 1]
  $inAppTracksMs = Get-Median $inAppTracks
  $inAppViewsMs = Get-Median $inAppViews
  $tracksPhaseMs = Get-Median $tracksPhase
  $viewsPhaseMs = Get-Median $viewsPhase
  Write-Host ("cold start median {0:N0} ms, min {1:N0} ms, max {2:N0} ms" -f `
      $coldStartMs, $coldMinMs, $coldMaxMs)
  Write-Host ("in app: tracks ready {0:N0} ms, views ready {1:N0} ms" -f `
      $inAppTracksMs, $inAppViewsMs)
  Write-Host ("in app: tracks phase {0:N0} ms, views phase {1:N0} ms" -f `
      $tracksPhaseMs, $viewsPhaseMs)
  Write-Host ("last run phases: window {0:N0} ms, list {1:N0} ms" -f `
      $cold.windowMs, $cold.listMs)
  Write-Host ("idle private {0:N1} MB, idle working set {1:N1} MB" -f `
      $cold.idlePrivateMb, $cold.idleWorkingSetMb)

  Write-Host ""
  Write-Host "== playback cpu =="
  Reset-AppData
  Set-ScanRoot $playback
  $playTracks = Initialize-Library $playback
  Write-Host "indexed $playTracks playback track(s)"
  $play = Invoke-Runner "play" $PlaySeconds
  Write-Host ("playback cpu {0:N2} % of one core, working set {1:N1} MB" -f `
      $play.playbackCpuPercent, $play.playbackWorkingSetMb)
}
finally {
  Stop-Shell
  foreach ($path in @($roaming, $local)) {
    if (Test-Path -LiteralPath $path) {
      Remove-Item -LiteralPath $path -Recurse -Force -ErrorAction SilentlyContinue
    }
  }
  # Only drop the backup once both halves are back in place; deleting it after
  # a failed restore would lose the real profile.
  $restored = $true
  if ($hadRoaming -and (Test-Path -LiteralPath (Join-Path $backup "roaming"))) {
    Move-Item -LiteralPath (Join-Path $backup "roaming") -Destination $roaming `
      -ErrorAction SilentlyContinue
    if (-not (Test-Path -LiteralPath $roaming)) { $restored = $false }
  }
  if ($hadLocal -and (Test-Path -LiteralPath (Join-Path $backup "local"))) {
    Move-Item -LiteralPath (Join-Path $backup "local") -Destination $local `
      -ErrorAction SilentlyContinue
    if (-not (Test-Path -LiteralPath $local)) { $restored = $false }
  }
  if ($restored) {
    Remove-Item -LiteralPath $backup -Recurse -Force -ErrorAction SilentlyContinue
  }
  else {
    Write-Warning "profile restore failed; backup kept at $backup"
  }
  if (-not $Keep) {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
  }
}

# --------------------------------------------------------------- reporting

$limits = [ordered]@{
  coldStartMs     = 1500
  idlePrivateMb   = 150
  playbackCpuPercent = 5
}

function Test-Limit {
  param([string]$Name, [double]$Value, [double]$Limit)
  if ($Value -gt $Limit) {
    $failures.Add($Name) | Out-Null
    return "FAIL"
  }
  return "PASS"
}

$rows = @(
  [pscustomobject]@{
    Metric = "cold start to interactive (median)"
    Value  = "{0:N0} ms" -f $coldStartMs
    Limit  = "<= {0:N0} ms" -f $limits.coldStartMs
    Result = Test-Limit "cold start" $coldStartMs $limits.coldStartMs
  },
  [pscustomobject]@{
    Metric = "idle memory (private)"
    Value  = "{0:N1} MB" -f $cold.idlePrivateMb
    Limit  = "<= {0:N0} MB" -f $limits.idlePrivateMb
    Result = Test-Limit "idle memory" $cold.idlePrivateMb $limits.idlePrivateMb
  },
  [pscustomobject]@{
    Metric = "playback cpu (one core)"
    Value  = "{0:N2} %" -f $play.playbackCpuPercent
    Limit  = "<= {0:N0} %" -f $limits.playbackCpuPercent
    Result = Test-Limit "playback cpu" $play.playbackCpuPercent `
      $limits.playbackCpuPercent
  }
)

$cpu = (Get-CimInstance Win32_Processor | Select-Object -First 1).Name
$memoryGb = [math]::Round(
  (Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory / 1GB, 1)
$osVersion = (Get-CimInstance Win32_OperatingSystem).Version

# The product version has one source: version.h. The assembly version stamped
# into the exe is the .NET default and would be misleading here.
$appVersion = "unknown"
$versionHeader = Join-Path $RepoRoot "src\core\include\version.h"
if (Test-Path -LiteralPath $versionHeader) {
  $match = Select-String -LiteralPath $versionHeader `
    -Pattern '#define\s+NOPEMUSIC_VERSION_STRING\s+"([^"]+)"' |
    Select-Object -First 1
  if ($match) {
    $appVersion = $match.Matches[0].Groups[1].Value
  }
}

Write-Host ""
Write-Host "== environment =="
Write-Host ("cpu      : {0}" -f $cpu.Trim())
Write-Host ("cores    : {0} logical" -f [Environment]::ProcessorCount)
Write-Host ("memory   : {0} GB" -f $memoryGb)
Write-Host ("os       : {0}" -f $osVersion)
Write-Host ("build    : {0}" -f $Configuration)
Write-Host ("app      : {0}" -f $appVersion)
Write-Host ("library  : {0} tracks over {1} albums / {2} artists" -f `
    $tracksIndexed, $Albums, $Artists)
Write-Host ""
Write-Host "== baseline (CRAFTS 8.6) =="
$rows | Format-Table -AutoSize -Wrap | Out-String -Width 100 | Write-Host

Write-Host ("extras   : cold start runs [{0}] ms, " -f `
    (($coldStarts | ForEach-Object { "{0:N0}" -f $_ }) -join ", "))
Write-Host ("           last run phases window {0:N0} ms / list {1:N0} ms, " -f `
    $cold.windowMs, $cold.listMs)
Write-Host ("           idle working set (with shared pages) {0:N1} MB, " -f `
    $cold.idleWorkingSetMb)
Write-Host ("           idle cpu {0:N2} %, playback start {1:N0} ms (UIA proxy), " -f `
    $cold.idleCpuPercent, $play.playbackStartMs)
Write-Host ("           playback working set {0:N1} MB" -f `
    $play.playbackWorkingSetMb)

$record = [ordered]@{
  generatedAt = (Get-Date).ToString("o")
  environment = [ordered]@{
    cpu      = $cpu.Trim()
    cores    = [Environment]::ProcessorCount
    memoryGb = $memoryGb
    os       = $osVersion
    build    = $Configuration
    app      = $appVersion
  }
  setup       = [ordered]@{
    configuration  = $Configuration
    tracks         = $tracksIndexed
    albums         = $Albums
    artists        = $Artists
    coldRuns       = $ColdRuns
    idleSeconds    = $IdleSeconds
    playSeconds    = $PlaySeconds
    longTrack      = $LongTrackSeconds
    warmUpLaunch   = (-not $NoWarmup)
  }
  metrics     = [ordered]@{
    coldStartMs        = [math]::Round($coldStartMs, 0)
    coldStartMinMs     = [math]::Round($coldMinMs, 0)
    coldStartMaxMs     = [math]::Round($coldMaxMs, 0)
    coldStartRuns      = @($coldStarts | ForEach-Object { [math]::Round($_, 0) })
    inAppTracksMs      = if ($null -ne $inAppTracksMs) { [math]::Round($inAppTracksMs, 0) } else { $null }
    inAppViewsMs       = if ($null -ne $inAppViewsMs) { [math]::Round($inAppViewsMs, 0) } else { $null }
    tracksPhaseMs      = if ($null -ne $tracksPhaseMs) { [math]::Round($tracksPhaseMs, 0) } else { $null }
    viewsPhaseMs       = if ($null -ne $viewsPhaseMs) { [math]::Round($viewsPhaseMs, 0) } else { $null }
    coldWindowMs       = [math]::Round($cold.windowMs, 0)
    coldListMs         = [math]::Round($cold.listMs, 0)
    idlePrivateMb      = [math]::Round($cold.idlePrivateMb, 1)
    idleWorkingSetMb   = [math]::Round($cold.idleWorkingSetMb, 1)
    idleCpuPercent     = [math]::Round($cold.idleCpuPercent, 2)
    playbackCpuPercent = [math]::Round($play.playbackCpuPercent, 2)
    playbackStartMs    = [math]::Round($play.playbackStartMs, 0)
    playbackPrivateMb  = [math]::Round($play.playbackPrivateMb, 1)
    playbackWorkingSetMb = [math]::Round($play.playbackWorkingSetMb, 1)
  }
  limits      = $limits
  passed      = ($failures.Count -eq 0)
}

New-Item -ItemType Directory -Path (Split-Path -Parent $Json) -Force | Out-Null
$record | ConvertTo-Json -Depth 5 |
  Set-Content -LiteralPath $Json -Encoding utf8
Write-Host ""
Write-Host "wrote $Json"

if ($failures.Count -gt 0) {
  Write-Host ("FAILED: " + ($failures -join ", "))
  exit 1
}
Write-Host "PASS"
exit 0
