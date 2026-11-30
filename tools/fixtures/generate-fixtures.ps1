#Requires -Version 5.1
<#
.SYNOPSIS
Generates local audio fixtures for decoder verification. Generated files are
not committed; see CRAFT.md section 8.2.
#>

param(
  [string]$OutputDir = (Join-Path $PSScriptRoot "..\..\build\fixtures"),
  [string]$FFmpegBin = (Join-Path $PSScriptRoot "..\..\.deps\install\windows-x64\bin\ffmpeg.exe")
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $FFmpegBin)) {
  throw "ffmpeg.exe not found at $FFmpegBin"
}

if (-not (Test-Path -LiteralPath $OutputDir)) {
  New-Item -ItemType Directory -Path $OutputDir -Force | Out-Null
}

$specs = @(
  @{ Name = "sine_1s.wav"; Filter = "sine=frequency=440:duration=1"; Args = @("-ac", "2", "-ar", "44100") },
  @{ Name = "sine_1s_48k.wav"; Filter = "sine=frequency=440:duration=1"; Args = @("-ac", "2", "-ar", "48000") },
  @{ Name = "sine_1s.mp3"; Filter = "sine=frequency=440:duration=1"; Args = @("-ac", "2", "-ar", "44100", "-b:a", "128k") },
  @{ Name = "sine_1s.flac"; Filter = "sine=frequency=440:duration=1"; Args = @("-ac", "2", "-ar", "44100") },
  @{ Name = "sine_1s.m4a"; Filter = "sine=frequency=440:duration=1"; Args = @("-ac", "2", "-ar", "44100", "-b:a", "128k") },
  @{ Name = "sine_1s.ogg"; Filter = "sine=frequency=440:duration=1"; Args = @("-ac", "2", "-ar", "44100", "-b:a", "128k") }
)

foreach ($spec in $specs) {
  $target = Join-Path $OutputDir $spec.Name
  Write-Host "Generating $($spec.Name)"
  & $FFmpegBin -hide_banner -loglevel error -f lavfi -i $spec.Filter @($spec.Args) -y $target
  if ($LASTEXITCODE -ne 0) {
    throw "ffmpeg failed for $($spec.Name) with exit code $LASTEXITCODE"
  }
}

# A short flac carrying an embedded cover, used by media library cover tests.
$coverTarget = Join-Path $OutputDir "sine_cover.flac"
Write-Host "Generating sine_cover.flac"
& $FFmpegBin -hide_banner -loglevel error `
  -f lavfi -i "sine=frequency=440:duration=1" `
  -f lavfi -i "color=c=red:s=64x64" `
  -map 0:a -map 1:v -frames:v 1 `
  -c:a flac -c:v mjpeg -disposition:v attached_pic `
  -ac 2 -ar 44100 -y $coverTarget
if ($LASTEXITCODE -ne 0) {
  throw "ffmpeg failed for sine_cover.flac with exit code $LASTEXITCODE"
}

Write-Host "Fixtures written to $OutputDir"
