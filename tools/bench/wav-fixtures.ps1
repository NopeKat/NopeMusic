#Requires -Version 5.1
<#
.SYNOPSIS
Generates silent PCM WAV fixtures for the benchmark scripts.

.DESCRIPTION
Shared by scan-bench.ps1 (many tiny tracks, no metadata) and perf-bench.ps1
(a large library plus one long track, optionally tagged). Files are written
directly, so no ffmpeg or build step is needed. Generated data belongs under
build/ and is ignored.

When -Albums is set, every file carries a RIFF LIST/INFO chunk with INAM
(title), IART (artist) and IPRD (album), distributed round robin so the
library has a realistic number of albums and artists. Without it no metadata
is written and the bytes stay identical to the older implementation, which
keeps the scan-bench numbers comparable.

.NOTES
The default parameter set keeps producing the exact bytes that scan-bench.ps1
used before this helper existed (8000 Hz, mono, 0.1 s, 1644 bytes per file).
#>

function New-WavInfoSubChunk {
    param(
        [Parameter(Mandatory = $true)][string]$Id,
        [Parameter(Mandatory = $true)][string]$Value
    )

    # RIFF INFO strings are null terminated and padded to an even length.
    $bytes = [System.Text.Encoding]::ASCII.GetBytes($Value + [char]0)
    if ($bytes.Length % 2 -ne 0) {
        $padded = New-Object byte[] ($bytes.Length + 1)
        $bytes.CopyTo($padded, 0)
        $bytes = $padded
    }

    $chunk = New-Object byte[] (8 + $bytes.Length)
    [System.Text.Encoding]::ASCII.GetBytes($Id).CopyTo($chunk, 0)
    [BitConverter]::GetBytes([int]$bytes.Length).CopyTo($chunk, 4)
    $bytes.CopyTo($chunk, 8)
    return $chunk
}

function New-SilentWavLibrary {
    param(
        [Parameter(Mandatory = $true)][string]$Directory,
        [int]$Count = 10000,
        [int]$SampleRate = 8000,
        [double]$DurationSeconds = 0.1,
        [string]$Prefix = "track",
        [int]$Albums = 0,
        [int]$Artists = 0
    )

    New-Item -ItemType Directory -Path $Directory -Force | Out-Null

    $blockAlign = 2                        # mono, 16-bit
    $frames = [int]($SampleRate * $DurationSeconds)
    $dataSize = $frames * $blockAlign
    $silence = New-Object byte[] $dataSize

    if ($Albums -le 0) {
        # Fast path, also the historical byte layout: one shared header.
        $bytes = New-Object byte[] (44 + $dataSize)
        [System.Text.Encoding]::ASCII.GetBytes("RIFF").CopyTo($bytes, 0)
        [BitConverter]::GetBytes([int](36 + $dataSize)).CopyTo($bytes, 4)
        [System.Text.Encoding]::ASCII.GetBytes("WAVE").CopyTo($bytes, 8)
        [System.Text.Encoding]::ASCII.GetBytes("fmt ").CopyTo($bytes, 12)
        [BitConverter]::GetBytes([int]16).CopyTo($bytes, 16)
        [BitConverter]::GetBytes([int16]1).CopyTo($bytes, 20)
        [BitConverter]::GetBytes([int16]1).CopyTo($bytes, 22)
        [BitConverter]::GetBytes([int]$SampleRate).CopyTo($bytes, 24)
        [BitConverter]::GetBytes([int]($SampleRate * $blockAlign)).CopyTo($bytes, 28)
        [BitConverter]::GetBytes([int16]$blockAlign).CopyTo($bytes, 32)
        [BitConverter]::GetBytes([int16]16).CopyTo($bytes, 34)
        [System.Text.Encoding]::ASCII.GetBytes("data").CopyTo($bytes, 36)
        [BitConverter]::GetBytes([int]$dataSize).CopyTo($bytes, 40)

        for ($i = 0; $i -lt $Count; $i++) {
            $name = "{0}{1:D5}.wav" -f $Prefix, $i
            [System.IO.File]::WriteAllBytes((Join-Path $Directory $name), $bytes)
        }
    }
    else {
        if ($Artists -le 0) {
            $Artists = $Albums
        }

        for ($i = 0; $i -lt $Count; $i++) {
            $title = "{0}{1:D5}" -f $Prefix, $i
            $album = "Album {0:D3}" -f (($i % $Albums) + 1)
            $artist = "Artist {0:D3}" -f (($i % $Artists) + 1)

            $info = New-Object System.IO.MemoryStream
            $infoBytes = [System.Text.Encoding]::ASCII.GetBytes("INFO")
            $info.Write($infoBytes, 0, $infoBytes.Length)
            foreach ($pair in @(
                    @("INAM", $title),
                    @("IART", $artist),
                    @("IPRD", $album))) {
                $sub = New-WavInfoSubChunk -Id $pair[0] -Value $pair[1]
                $info.Write($sub, 0, $sub.Length)
            }
            $listBody = $info.ToArray()
            $info.Dispose()

            $riffSize = 4 + 24 + (8 + $listBody.Length) + (8 + $dataSize) - 8
            $name = "{0}{1:D5}.wav" -f $Prefix, $i
            $path = Join-Path $Directory $name

            $stream = [System.IO.File]::Create($path)
            $writer = New-Object System.IO.BinaryWriter($stream)
            try {
                $writer.Write([System.Text.Encoding]::ASCII.GetBytes("RIFF"))
                $writer.Write([int]$riffSize)
                $writer.Write([System.Text.Encoding]::ASCII.GetBytes("WAVE"))

                $writer.Write([System.Text.Encoding]::ASCII.GetBytes("fmt "))
                $writer.Write([int]16)
                $writer.Write([int16]1)
                $writer.Write([int16]1)
                $writer.Write([int]$SampleRate)
                $writer.Write([int]($SampleRate * $blockAlign))
                $writer.Write([int16]$blockAlign)
                $writer.Write([int16]16)

                $writer.Write([System.Text.Encoding]::ASCII.GetBytes("LIST"))
                $writer.Write([int]$listBody.Length)
                $writer.Write($listBody)

                $writer.Write([System.Text.Encoding]::ASCII.GetBytes("data"))
                $writer.Write([int]$dataSize)
                $writer.Write($silence)
            }
            finally {
                $writer.Dispose()
                $stream.Dispose()
            }
        }
    }

    return (Join-Path $Directory ("{0}*.wav" -f $Prefix))
}
