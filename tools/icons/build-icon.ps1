# Builds Assets\NopeMusic.ico from the SVG master (Assets\icon-source.svg).
#
# The master is the single source of truth: every entry in the .ico is derived
# from it, so the sizes can never drift apart. Edit the SVG and rerun this
# script instead of touching the .ico by hand.
#
# Sizes below 2048 are produced by repeated halving (2048 -> 1024 -> ... )
# and one final high quality step, which keeps thin strokes from collapsing
# the way a single 2048 -> 14 jump would.
#
# Entries up to 48 px are written as 32 bpp DIBs, larger ones as PNG: the
# shell has understood DIB forever and expects PNG for the big frames.
#
# Usage:
#   pwsh -File tools/icons/build-icon.ps1
#   pwsh -File tools/icons/build-icon.ps1 -Sizes "16,32,48,256"

param(
    [string]$Source = "src/windows/NopeMusic.App/Assets/icon-source.svg",

    [string]$Output = "src/windows/NopeMusic.App/Assets/NopeMusic.ico",

    # The 14 sizes NopeView ships, descending, plus 128 which some shell views
    # ask for. The 14 come from the scale-factor table in "Construct your
    # Windows App's Icon" (learn.microsoft.com) deduplicated:
    # 16 20 24 30 32 36 40 48 60 64 72 80 96 256. Windows asks for these exact
    # sizes across 100%-400% scaling, so nothing is downscaled from a larger
    # frame.
    [string]$Sizes = "256,128,96,80,72,64,60,48,40,36,32,30,24,20,16"
)

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing.Common | Out-Null

$edge = @(
    "C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
    "C:\Program Files\Microsoft\Edge\Application\msedge.exe"
) | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $edge) {
    throw "Microsoft Edge not found; it is needed to rasterise the SVG master"
}

$Source = (Resolve-Path $Source).Path
$Output = [System.IO.Path]::GetFullPath((Join-Path (Get-Location) $Output))
$workDir = Join-Path ([System.IO.Path]::GetTempPath()) "nopemusic-icon-build"
New-Item -ItemType Directory -Force -Path $workDir | Out-Null
$masterPng = Join-Path $workDir "master.png"
$profileDir = Join-Path $workDir "profile"

if (Test-Path $masterPng) {
    Remove-Item $masterPng -Force
}

$arguments = @(
    "--headless=new",
    "--disable-gpu",
    "--hide-scrollbars",
    "--force-device-scale-factor=1",
    "--window-size=2048,2048",
    # Without this Chromium lays down an opaque white page behind the SVG and
    # the rounded corners come out filled instead of transparent.
    "--default-background-color=00000000",
    "--user-data-dir=$profileDir",
    "--screenshot=$masterPng",
    ("file:///" + $Source.Replace("\", "/"))
)
$argumentLine = ($arguments | ForEach-Object { '"{0}"' -f $_ }) -join " "
Start-Process -FilePath $edge -ArgumentList $argumentLine -Wait -NoNewWindow | Out-Null

for ($attempt = 0; $attempt -lt 25; $attempt++) {
    if (Test-Path $masterPng) {
        try {
            $probe = [System.Drawing.Image]::FromFile($masterPng)
            $probe.Dispose()
            break
        } catch {
            # Still being written.
        }
    }
    Start-Sleep -Milliseconds 200
}
if (-not (Test-Path $masterPng)) {
    throw "rasterising $Source failed"
}

function Resize-Once {
    param([System.Drawing.Bitmap]$Bitmap, [int]$Size)

    $result = [System.Drawing.Bitmap]::new(
        $Size, $Size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $graphics = [System.Drawing.Graphics]::FromImage($result)
    try {
        $graphics.Clear([System.Drawing.Color]::Transparent)
        $graphics.InterpolationMode =
            [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $graphics.PixelOffsetMode =
            [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
        $graphics.SmoothingMode =
            [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
        $graphics.CompositingQuality =
            [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
        $graphics.DrawImage(
            $Bitmap, [System.Drawing.Rectangle]::new(0, 0, $Size, $Size))
    } finally {
        $graphics.Dispose()
    }
    return $result
}

function New-ScaledBitmap {
    param([System.Drawing.Bitmap]$Bitmap, [int]$Size)

    $temporary = New-Object System.Collections.Generic.List[object]
    try {
        $working = $Bitmap
        while ($working.Width -ge $Size * 2) {
            $half = [int][Math]::Max($Size, [Math]::Ceiling($working.Width / 2))
            $step = Resize-Once -Bitmap $working -Size $half
            $temporary.Add($step)
            $working = $step
        }
        return Resize-Once -Bitmap $working -Size $Size
    } finally {
        foreach ($item in $temporary) {
            $item.Dispose()
        }
    }
}

function Get-PngFrame {
    param([System.Drawing.Bitmap]$Bitmap)

    $stream = New-Object System.IO.MemoryStream
    try {
        $Bitmap.Save($stream, [System.Drawing.Imaging.ImageFormat]::Png)
        return $stream.ToArray()
    } finally {
        $stream.Dispose()
    }
}

$masterStream = [System.IO.File]::OpenRead($masterPng)
try {
    $master = [System.Drawing.Bitmap]::FromStream($masterStream)
} finally {
    $masterStream.Dispose()
}

$entries = New-Object System.Collections.Generic.List[object]
try {
    foreach ($sizeText in $Sizes.Split(",")) {
        $size = [int]$sizeText.Trim()
        if ($size -lt 1 -or $size -gt 256) {
            throw "size out of range: $size"
        }
        $scaled = New-ScaledBitmap -Bitmap $master -Size $size
        try {
            # Every entry is a PNG, the same as NopeView's icon: Windows 10+
            # reads PNG frames at any size, and it keeps the file half the
            # size of storing the small frames as bitmaps.
            $payload = Get-PngFrame -Bitmap $scaled
            $entries.Add([pscustomobject]@{ Size = $size; Data = $payload })
        } finally {
            $scaled.Dispose()
        }
    }
} finally {
    $master.Dispose()
}

$buffer = New-Object System.IO.MemoryStream
$writer = [System.IO.BinaryWriter]::new([System.IO.Stream]$buffer)
try {
    $writer.Write([uint16]0)
    $writer.Write([uint16]1)
    $writer.Write([uint16]$entries.Count)

    $offset = 6 + 16 * $entries.Count
    foreach ($entry in $entries) {
        $dimension = if ($entry.Size -ge 256) { 0 } else { $entry.Size }
        $writer.Write([byte]$dimension)
        $writer.Write([byte]$dimension)
        $writer.Write([byte]0)
        $writer.Write([byte]0)
        $writer.Write([uint16]1)
        $writer.Write([uint16]32)
        $writer.Write([uint32]$entry.Data.Length)
        $writer.Write([uint32]$offset)
        $offset += $entry.Data.Length
    }
    foreach ($entry in $entries) {
        $writer.Write([byte[]]$entry.Data)
    }
    $writer.Flush()
    [System.IO.File]::WriteAllBytes($Output, $buffer.ToArray())
} finally {
    $writer.Dispose()
    $buffer.Dispose()
}

Write-Output ("wrote {0} ({1} sizes: {2})" -f $Output, $entries.Count,
    (($entries | ForEach-Object { $_.Size }) -join ", "))
