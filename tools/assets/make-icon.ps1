#Requires -Version 5.1
<#
.SYNOPSIS
Generates the application/tray icon without external image dependencies.

.DESCRIPTION
Draws a simple dark circle with a green music note into multiple sizes and
writes a PNG-free ICO (32-bit BGRA entries) to the shell Assets folder.
Run this script only when the icon should change.
#>
param(
  [string]$Output = (Join-Path $PSScriptRoot "..\..\src\windows\NopeMusic.App\Assets\NopeMusic.ico")
)

$ErrorActionPreference = "Stop"

function New-IconImage {
  param([int]$Size)

  $background = @(24, 24, 28)
  $accent = @(53, 208, 127)
  $pixels = New-Object byte[] ($Size * $Size * 4)

  $radius = [double]$Size * 0.46
  $center = ([double]$Size - 1.0) / 2.0

  for ($y = 0; $y -lt $Size; $y++) {
    for ($x = 0; $x -lt $Size; $x++) {
      $dx = [double]$x - $center
      $dy = [double]$y - $center
      $inside = ($dx * $dx + $dy * $dy) -le ($radius * $radius)

      $index = ($y * $Size + $x) * 4
      if (-not $inside) {
        $pixels[$index + 0] = 0
        $pixels[$index + 1] = 0
        $pixels[$index + 2] = 0
        $pixels[$index + 3] = 0
        continue
      }

      $pixels[$index + 0] = $background[2]
      $pixels[$index + 1] = $background[1]
      $pixels[$index + 2] = $background[0]
      $pixels[$index + 3] = 255
    }
  }

  $headRadius = [double]$Size * 0.11
  $headOne = @(([double]$Size * 0.36), ([double]$Size * 0.70))
  $headTwo = @(([double]$Size * 0.64), ([double]$Size * 0.66))
  foreach ($head in @($headOne, $headTwo)) {
    $cx = [double]$head[0]
    $cy = [double]$head[1]
    for ($y = [int]($cy - $headRadius); $y -le [int]($cy + $headRadius); $y++) {
      for ($x = [int]($cx - $headRadius); $x -le [int]($cx + $headRadius); $x++) {
        if ($x -lt 0 -or $y -lt 0 -or $x -ge $Size -or $y -ge $Size) { continue }
        $dx = [double]$x - $cx
        $dy = [double]$y - $cy
        if (($dx * $dx + $dy * $dy) -gt ($headRadius * $headRadius)) { continue }
        $index = ($y * $Size + $x) * 4
        $pixels[$index + 0] = $accent[2]
        $pixels[$index + 1] = $accent[1]
        $pixels[$index + 2] = $accent[0]
        $pixels[$index + 3] = 255
      }
    }
  }

  $stemWidth = [Math]::Max(1, [int]($Size * 0.05))
  $stemTop = [int]($Size * 0.22)
  $stemBottom = [int]($Size * 0.70)
  foreach ($x in @([int]($Size * 0.36), [int]($Size * 0.64))) {
    for ($y = $stemTop; $y -le $stemBottom; $y++) {
      for ($w = 0; $w -lt $stemWidth; $w++) {
        $px = $x + $w
        if ($px -lt 0 -or $px -ge $Size) { continue }
        $index = ($y * $Size + $px) * 4
        $pixels[$index + 0] = $accent[2]
        $pixels[$index + 1] = $accent[1]
        $pixels[$index + 2] = $accent[0]
        $pixels[$index + 3] = 255
      }
    }
  }

  $beamTop = [int]($Size * 0.22)
  $beamHeight = [Math]::Max(2, [int]($Size * 0.08))
  $beamLeft = [int]($Size * 0.36)
  $beamRight = [int]($Size * 0.64) + $stemWidth
  for ($y = $beamTop; $y -lt $beamTop + $beamHeight; $y++) {
    for ($x = $beamLeft; $x -lt $beamRight; $x++) {
      if ($x -lt 0 -or $y -lt 0 -or $x -ge $Size -or $y -ge $Size) { continue }
      $index = ($y * $Size + $x) * 4
      $pixels[$index + 0] = $accent[2]
      $pixels[$index + 1] = $accent[1]
      $pixels[$index + 2] = $accent[0]
      $pixels[$index + 3] = 255
    }
  }

  return $pixels
}

function New-IconEntry {
  param([int]$Size)

  $pixels = New-IconImage -Size $Size
  $maskStride = [int]([Math]::Ceiling($Size / 32.0) * 4)
  $imageSize = 40 + ($Size * $Size * 4) + ($maskStride * $Size)

  $stream = New-Object System.IO.MemoryStream
  $writer = New-Object System.IO.BinaryWriter($stream)

  $writer.Write([int]40)
  $writer.Write([int]$Size)
  $writer.Write([int]($Size * 2))
  $writer.Write([int16]1)
  $writer.Write([int16]32)
  $writer.Write([int]0)
  $writer.Write([int]($Size * $Size * 4))
  $writer.Write([int]0)
  $writer.Write([int]0)
  $writer.Write([int]0)
  $writer.Write([int]0)

  for ($y = $Size - 1; $y -ge 0; $y--) {
    $rowStart = $y * $Size * 4
    $writer.Write($pixels, $rowStart, $Size * 4)
  }
  $writer.Write((New-Object byte[] ($maskStride * $Size)))

  $writer.Flush()
  $bytes = $stream.ToArray()
  $writer.Dispose()
  $stream.Dispose()

  return @{ Size = $Size; Bytes = $bytes; TotalSize = $imageSize }
}

$sizes = @(16, 24, 32, 48, 64, 128, 256)
$entries = @()
foreach ($size in $sizes) {
  $entries += New-IconEntry -Size $size
}

$directory = Split-Path -Parent $Output
if (-not (Test-Path -LiteralPath $directory)) {
  New-Item -ItemType Directory -Path $directory -Force | Out-Null
}

$stream = New-Object System.IO.MemoryStream
$writer = New-Object System.IO.BinaryWriter($stream)
$writer.Write([int16]0)
$writer.Write([int16]1)
$writer.Write([int16]$entries.Count)

$offset = 6 + (16 * $entries.Count)
foreach ($entry in $entries) {
  $dimension = if ($entry.Size -ge 256) { 0 } else { $entry.Size }
  $writer.Write([byte]$dimension)
  $writer.Write([byte]$dimension)
  $writer.Write([byte]0)
  $writer.Write([byte]0)
  $writer.Write([int16]1)
  $writer.Write([int16]32)
  $writer.Write([int]$entry.Bytes.Length)
  $writer.Write([int]$offset)
  $offset += $entry.Bytes.Length
}
foreach ($entry in $entries) {
  $writer.Write($entry.Bytes, 0, $entry.Bytes.Length)
}
$writer.Flush()
[System.IO.File]::WriteAllBytes($Output, $stream.ToArray())
$writer.Dispose()
$stream.Dispose()

Write-Host "Icon written to $Output"
