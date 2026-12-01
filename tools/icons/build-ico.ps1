# Rebuilds a multi-size .ico from its largest frame.
#
# ICO has no "one size" story on Windows: the shell, the taskbar and the tray
# each pick a different entry. This script keeps every size in one file so a
# 14 px request can sit next to the 16/24/32/48/256 entries Windows asks for.
#
# Small entries are written as 32 bpp DIBs (the format every shell version
# understands), large ones as PNG (the format Windows has expected since Vista).
#
# Usage:
#   pwsh -File tools/icons/build-ico.ps1 `
#       -Source src/windows/NopeMusic.App/Assets/NopeMusic.ico `
#       -Output src/windows/NopeMusic.App/Assets/NopeMusic.ico

param(
    [Parameter(Mandatory = $true)]
    [string]$Source,

    [Parameter(Mandatory = $true)]
    [string]$Output,

    [string]$Sizes = "14,16,20,24,32,48,64,128,256"
)

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing.Common | Out-Null

function Read-LargestFrame {
    param([string]$Path)

    $bytes = [System.IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -lt 6) {
        throw "not an ico file: $Path"
    }
    $count = [System.BitConverter]::ToUInt16($bytes, 4)
    $bestOffset = 0
    $bestLength = 0
    $bestSize = 0
    for ($i = 0; $i -lt $count; $i++) {
        $entry = 6 + 16 * $i
        $width = [int]$bytes[$entry]
        if ($width -eq 0) {
            $width = 256
        }
        if ($width -gt $bestSize) {
            $bestSize = $width
            $bestLength = [int][System.BitConverter]::ToUInt32($bytes, $entry + 8)
            $bestOffset = [int][System.BitConverter]::ToUInt32($bytes, $entry + 12)
        }
    }
    if ($bestLength -le 0) {
        throw "no frame found in $Path"
    }

    $frame = New-Object byte[] $bestLength
    [System.Array]::Copy($bytes, $bestOffset, $frame, 0, $bestLength)
    if ($frame[0] -eq 0x89 -and $frame[1] -eq 0x50) {
        $stream = [System.IO.MemoryStream]::new([byte[]]$frame)
        try {
            return [System.Drawing.Bitmap]::FromStream($stream)
        } finally {
            $stream.Dispose()
        }
    }

    # A DIB frame: let the Icon class decode it at its own size.
    $icon = [System.Drawing.Icon]::new($Path, $bestSize, $bestSize)
    try {
        return $icon.ToBitmap()
    } finally {
        $icon.Dispose()
    }
}

function New-ScaledBitmap {
    param(
        [System.Drawing.Bitmap]$Source,
        [int]$Size
    )

    $bitmap = [System.Drawing.Bitmap]::new($Size, $Size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    try {
        $graphics.Clear([System.Drawing.Color]::Transparent)
        $graphics.InterpolationMode =
            [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $graphics.PixelOffsetMode =
            [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
        $graphics.SmoothingMode =
            [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
        $rect = [System.Drawing.Rectangle]::new(0, 0, $Size, $Size)
        $graphics.DrawImage($Source, $rect)
    } finally {
        $graphics.Dispose()
    }
    return $bitmap
}

function Get-DibFrame {
    param([System.Drawing.Bitmap]$Bitmap)

    $width = $Bitmap.Width
    $height = $Bitmap.Height
    $rect = [System.Drawing.Rectangle]::new(0, 0, $width, $height)
    $locked = $Bitmap.LockBits(
        $rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly,
        [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $stride = $locked.Stride
    $pixels = New-Object byte[] ($stride * $height)
    try {
        [System.Runtime.InteropServices.Marshal]::Copy(
            $locked.Scan0, $pixels, 0, $pixels.Length)
    } finally {
        $Bitmap.UnlockBits($locked)
    }

    # BITMAPINFOHEADER + bottom-up BGRA rows + 1 bpp AND mask padded to 4 bytes.
    $maskStride = [int]([Math]::Floor(($width + 31) / 32) * 4)
    $imageSize = $width * $height * 4
    $frame = New-Object byte[] (40 + $imageSize + $maskStride * $height)
    [System.BitConverter]::GetBytes([int]40).CopyTo($frame, 0)
    [System.BitConverter]::GetBytes([int]$width).CopyTo($frame, 4)
    [System.BitConverter]::GetBytes([int]($height * 2)).CopyTo($frame, 8)
    [System.BitConverter]::GetBytes([int16]1).CopyTo($frame, 12)
    [System.BitConverter]::GetBytes([int16]32).CopyTo($frame, 14)
    [System.BitConverter]::GetBytes([int]$imageSize).CopyTo($frame, 20)

    $position = 40
    for ($y = $height - 1; $y -ge 0; $y--) {
        [System.Array]::Copy($pixels, $y * $stride, $frame, $position, $width * 4)
        $position += $width * 4
    }
    return $frame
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

$sourceBitmap = Read-LargestFrame -Path $Source
try {
    $entries = New-Object System.Collections.Generic.List[object]
    foreach ($sizeText in $Sizes.Split(",")) {
        $size = [int]$sizeText.Trim()
        if ($size -lt 1 -or $size -gt 256) {
            throw "size out of range: $size"
        }
        $scaled = New-ScaledBitmap -Source $sourceBitmap -Size $size
        try {
            $payload = if ($size -le 48) {
                Get-DibFrame -Bitmap $scaled
            } else {
                Get-PngFrame -Bitmap $scaled
            }
            $entries.Add([pscustomobject]@{ Size = $size; Data = $payload })
        } finally {
            $scaled.Dispose()
        }
    }
} finally {
    $sourceBitmap.Dispose()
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

Write-Output ("wrote {0} ({1} sizes)" -f $Output, $entries.Count)



