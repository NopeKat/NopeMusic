#Requires -Version 5.1
<#
.SYNOPSIS
Generates silent 16-bit PCM WAV fixtures for the benchmark scripts.

.DESCRIPTION
Shared by scan-bench.ps1 (many tiny tracks) and perf-bench.ps1 (a large
library plus one long track). Files are written directly, so no ffmpeg or
build step is needed. Generated data belongs under build/ and is ignored.

.NOTES
The default parameter set keeps producing the exact bytes that scan-bench.ps1
used before this helper existed (8000 Hz, mono, 0.1 s, 1644 bytes per file),
so historical benchmark numbers stay comparable.
#>

function New-SilentWavLibrary {
    param(
        [Parameter(Mandatory = $true)][string]$Directory,
        [int]$Count = 10000,
        [int]$SampleRate = 8000,
        [double]$DurationSeconds = 0.1,
        [string]$Prefix = "track"
    )

    New-Item -ItemType Directory -Path $Directory -Force | Out-Null

    $blockAlign = 2                        # mono, 16-bit
    $frames = [int]($SampleRate * $DurationSeconds)
    $dataSize = $frames * $blockAlign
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

    return (Join-Path $Directory ("{0}*.wav" -f $Prefix))
}
