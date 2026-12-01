# Renders the icon concepts to PNG so they can be reviewed at real size and at
# 16 px. Needs Microsoft Edge for SVG rasterisation; without it the script
# stops before touching anything.
#
# Usage:
#   pwsh -File tools/icons/preview-concepts.ps1 `
#       -SourceDir src/windows/NopeMusic.App/Assets/icon-concepts `
#       -OutputDir ../.build/icons/concepts

param(
    [Parameter(Mandatory = $true)]
    [string]$SourceDir,

    [Parameter(Mandatory = $true)]
    [string]$OutputDir
)

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing.Common | Out-Null

$edge = @(
    "C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
    "C:\Program Files\Microsoft\Edge\Application\msedge.exe"
) | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $edge) {
    throw "Microsoft Edge not found; cannot rasterise SVG"
}

New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
# Edge resolves --screenshot against its own working directory, so both ends
# are pinned to absolute paths before the first render.
$SourceDir = (Resolve-Path $SourceDir).Path
$OutputDir = (Resolve-Path $OutputDir).Path
$svgs = Get-ChildItem (Join-Path $SourceDir "[0-9][0-9]-*.svg") | Sort-Object Name
if ($svgs.Count -eq 0) {
    throw "no svg files under $SourceDir"
}

# A fresh profile keeps the headless run out of an already running Edge: with
# the default profile the screenshot request is forwarded to that instance and
# no file is written.
$profileDir = Join-Path ([System.IO.Path]::GetTempPath()) "nopemusic-icon-preview"
New-Item -ItemType Directory -Force -Path $profileDir | Out-Null

$rendered = @()
foreach ($svg in $svgs) {
    $png = Join-Path $OutputDir ($svg.BaseName + ".png")
    if (Test-Path $png) {
        Remove-Item $png -Force
    }
    $arguments = @(
        "--headless=new",
        "--disable-gpu",
        "--hide-scrollbars",
        "--force-device-scale-factor=2",
        "--window-size=256,256",
        "--default-background-color=00000000",
        "--user-data-dir=$profileDir",
        "--screenshot=$png",
        ("file:///" + $svg.FullName.Replace("\", "/"))
    )
    # Edge is a GUI executable: calling it with & returns immediately, which
    # lets a second run race the first one for the profile. -Wait keeps the
    # renders strictly sequential.
    # Start-Process joins the list with spaces, so paths containing spaces have
    # to be quoted here or Edge sees several targets.
    $argumentLine = ($arguments | ForEach-Object { '"{0}"' -f $_ }) -join " "
    Start-Process -FilePath $edge -ArgumentList $argumentLine -Wait `
        -NoNewWindow | Out-Null

    # The screenshot is flushed after the process exits, so poll for a file
    # that exists and can be opened instead of trusting the exit code.
    $ready = $false
    for ($attempt = 0; $attempt -lt 25; $attempt++) {
        if (Test-Path $png) {
            try {
                $probe = [System.Drawing.Image]::FromFile($png)
                $probe.Dispose()
                $ready = $true
                break
            } catch {
                # Still being written; try again.
            }
        }
        Start-Sleep -Milliseconds 200
    }
    if (-not $ready) {
        throw "render failed: $($svg.Name)"
    }
    $rendered += Get-Item $png
}

function New-Board {
    param(
        [object[]]$Files,
        [int]$CellSize,
        [string]$Path
    )

    $columns = 5
    $rows = [int][Math]::Ceiling($Files.Count / $columns)
    $gap = 20
    $labelHeight = 28
    # The small board blows each 16 px render up 8x, so the layout has to
    # reserve that footprint or the tiles overlap and the labels cover them.
    $cell = if ($CellSize -ge 64) { $CellSize } else { $CellSize * 8 }
    $width = $columns * $cell + ($columns + 1) * $gap
    $height = $rows * ($cell + $labelHeight) + ($rows + 1) * $gap

    $canvas = [System.Drawing.Bitmap]::new(
        $width, $height, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $graphics = [System.Drawing.Graphics]::FromImage($canvas)
    $font = [System.Drawing.Font]::new("Segoe UI", 12)
    try {
        $graphics.Clear([System.Drawing.Color]::FromArgb(255, 24, 24, 26))
        for ($i = 0; $i -lt $Files.Count; $i++) {
            $row = [int][Math]::Floor($i / $columns)
            $column = $i % $columns
            $x = $gap + $column * ($cell + $gap)
            $y = $gap + $row * ($cell + $labelHeight + $gap)

            $source = $null
            for ($attempt = 0; $attempt -lt 20; $attempt++) {
                try {
                    $source = [System.Drawing.Image]::FromFile($Files[$i].FullName)
                    break
                } catch {
                    # The last render may still be holding the file.
                    Start-Sleep -Milliseconds 200
                }
            }
            if ($null -eq $source) {
                throw "cannot open $($Files[$i].Name)"
            }
            try {
                if ($CellSize -ge 64) {
                    $graphics.InterpolationMode =
                        [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
                    $graphics.DrawImage($source, $x, $y, $CellSize, $CellSize)
                } else {
                    # Shrink first, then blow the result back up so the board
                    # shows the pixels the shell would actually draw.
                    $tiny = [System.Drawing.Bitmap]::new(
                        $CellSize, $CellSize,
                        [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
                    $tinyGraphics = [System.Drawing.Graphics]::FromImage($tiny)
                    try {
                        $tinyGraphics.InterpolationMode =
                            [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
                        $tinyGraphics.DrawImage($source, 0, 0, $CellSize, $CellSize)
                    } finally {
                        $tinyGraphics.Dispose()
                    }
                    $graphics.InterpolationMode =
                        [System.Drawing.Drawing2D.InterpolationMode]::NearestNeighbor
                    $graphics.DrawImage($tiny, $x, $y, $cell, $cell)
                    $tiny.Dispose()
                }
            } finally {
                $source.Dispose()
            }
            $graphics.DrawString(
                ($i + 1).ToString("00"), $font,
                [System.Drawing.Brushes]::Gainsboro, $x, ($y + $cell + 4))
        }
    } finally {
        $graphics.Dispose()
        $font.Dispose()
    }
    $canvas.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png)
    $canvas.Dispose()
}

New-Board -Files $rendered -CellSize 200 `
    -Path (Join-Path $OutputDir "concepts-grid.png")
New-Board -Files $rendered -CellSize 16 `
    -Path (Join-Path $OutputDir "concepts-small.png")

Write-Output ("rendered {0} concepts to {1}" -f $svgs.Count, $OutputDir)
