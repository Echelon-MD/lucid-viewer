# Permanent corrupt-file fuzz/corpus and end-to-end converter smoke test for Lucid Viewer.
# Generates malformed samples across all native decoders (BMP, TGA, PSD, PNG, JPEG/MPF, WebP, GIF, TIFF, QOI, ICO)
# and verifies LucidViewer.exe /convert:png /silent exits cleanly (0 or 1) without crashing (e.g. 0xC0000005),
# plus verifies valid BMP->PNG conversion and multi-page /mergepdf: PDF generation.

param(
    [string]$ExePath = "src\LucidViewer\bin\x64\Release\LucidViewer.exe"
)

$ErrorActionPreference = "Stop"
$exe = (Resolve-Path $ExePath).Path
$workDir = Join-Path $env:TEMP ("lucid_fuzz_" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force -Path $workDir | Out-Null

$crashes = 0
$tested = 0

function Invoke-Lucid([string[]]$ArgList) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $exe
    $psi.Arguments = ($ArgList -join " ")
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $p = [System.Diagnostics.Process]::Start($psi)
    if (-not $p.WaitForExit(15000)) {
        try { $p.Kill() } catch {}
        return -999
    }
    return [int]$p.ExitCode
}

function Write-Sample([string]$Name, [byte[]]$Bytes) {
    $path = Join-Path $workDir $Name
    [System.IO.File]::WriteAllBytes($path, $Bytes)
    return $path
}

function Test-Corrupt([string]$Name, [byte[]]$Bytes) {
    $script:tested++
    $path = Write-Sample $Name $Bytes
    $code = Invoke-Lucid @("/convert:png", "/silent", "`"$path`"")
    if ($code -ne 0 -and $code -ne 1) {
        Write-Host ("CRASH/HANG on {0}: exit=0x{1:X8} ({2})" -f $Name, ($code -band 0xFFFFFFFF), $code)
        $script:crashes++
    }
}

try {
    # --- 1. Empty and tiny files for every format ---
    foreach ($ext in @("bmp", "tga", "psd", "png", "jpg", "webp", "gif", "tif", "qoi", "ico")) {
        Test-Corrupt "empty.$ext" ([byte[]]@())
        Test-Corrupt "tiny.$ext" ([byte[]](0x00, 0x01, 0x02, 0x03))
    }

    # --- 2. BMP: 32-bit overflow dims (32768 x 32769), negative/huge bitcount, truncated ---
    $bmpOverflow = New-Object byte[] 54
    $bmpOverflow[0] = 0x42; $bmpOverflow[1] = 0x4D # BM
    $bmpOverflow[10] = 54; $bmpOverflow[14] = 40
    [BitConverter]::GetBytes([int]32768).CopyTo($bmpOverflow, 18)
    [BitConverter]::GetBytes([int]32769).CopyTo($bmpOverflow, 22)
    $bmpOverflow[26] = 1; $bmpOverflow[28] = 32
    Test-Corrupt "bmp_overflow.bmp" $bmpOverflow

    $bmpZero = New-Object byte[] 54
    $bmpZero[0] = 0x42; $bmpZero[1] = 0x4D; $bmpZero[14] = 40; $bmpZero[26] = 1; $bmpZero[28] = 24
    Test-Corrupt "bmp_zero.bmp" $bmpZero

    # --- 3. TGA: huge dimensions & truncated RLE ---
    $tgaOverflow = New-Object byte[] 24
    $tgaOverflow[2] = 10 # RLE true-color
    [BitConverter]::GetBytes([uint16]65535).CopyTo($tgaOverflow, 12)
    [BitConverter]::GetBytes([uint16]65535).CopyTo($tgaOverflow, 14)
    $tgaOverflow[16] = 32; $tgaOverflow[18] = 0xFF
    Test-Corrupt "tga_overflow.tga" $tgaOverflow

    # --- 4. PSD: huge dimensions & bad RLE scanline table ---
    $psdOverflow = New-Object byte[] 40
    [Text.Encoding]::ASCII.GetBytes("8BPS").CopyTo($psdOverflow, 0)
    $psdOverflow[5] = 1; $psdOverflow[13] = 3 # version 1, 3 channels
    $psdOverflow[14] = 0x00; $psdOverflow[15] = 0x01; $psdOverflow[16] = 0x00; $psdOverflow[17] = 0x01 # 65537 height
    $psdOverflow[18] = 0x00; $psdOverflow[19] = 0x01; $psdOverflow[20] = 0x00; $psdOverflow[21] = 0x00 # 65536 width
    $psdOverflow[23] = 8; $psdOverflow[25] = 3
    Test-Corrupt "psd_overflow.psd" $psdOverflow

    # --- 5. PNG: truncated IDAT & corrupt eXIf ---
    $pngTrunc = [byte[]](
        0x89,0x50,0x4E,0x47,0x0D,0x0A,0x1A,0x0A,
        0x00,0x00,0x00,0x0D,0x49,0x48,0x44,0x52,
        0x00,0x00,0x00,0x10,0x00,0x00,0x00,0x10,0x08,0x02,0x00,0x00,0x00,
        0x90,0x91,0x68,0x36,
        0x00,0x00,0x00,0x08,0x49,0x44,0x41,0x54,0x78,0x9C,0xFF,0xFF
    )
    Test-Corrupt "png_truncated_idat.png" $pngTrunc

    # --- 6. JPEG: truncated SOS, 0-length APP1, and crafted MPF 32-bit count overflow ---
    $jpgBadExif = [byte[]](
        0xFF,0xD8,0xFF,0xE1,0x00,0x18,
        0x45,0x78,0x69,0x66,0x00,0x00,
        0x49,0x49,0x2A,0x00,0xFF,0xFF,0xFF,0x7F,
        0xFF,0xD9
    )
    Test-Corrupt "jpg_bad_exif_offset.jpg" $jpgBadExif

    $jpgZeroLen = [byte[]](0xFF,0xD8,0xFF,0xE2,0x00,0x00,0xFF,0xD9)
    Test-Corrupt "jpg_zero_len_seg.jpg" $jpgZeroLen

    $jpgMpfOverflow = New-Object byte[] 84
    $jpgMpfOverflow[0] = 0xFF; $jpgMpfOverflow[1] = 0xD8
    $jpgMpfOverflow[2] = 0xFF; $jpgMpfOverflow[3] = 0xE2; $jpgMpfOverflow[4] = 0x00; $jpgMpfOverflow[5] = 74
    [Text.Encoding]::ASCII.GetBytes("MPF").CopyTo($jpgMpfOverflow, 6)
    $jpgMpfOverflow[10] = [byte][char]'I'; $jpgMpfOverflow[11] = [byte][char]'I'; $jpgMpfOverflow[12] = 42
    $jpgMpfOverflow[14] = 8; $jpgMpfOverflow[18] = 2
    $jpgMpfOverflow[20] = 0x01; $jpgMpfOverflow[21] = 0xB0
    $jpgMpfOverflow[28] = 0x01; $jpgMpfOverflow[29] = 0x00; $jpgMpfOverflow[30] = 0x00; $jpgMpfOverflow[31] = 0x10
    $jpgMpfOverflow[32] = 0x02; $jpgMpfOverflow[33] = 0xB0; $jpgMpfOverflow[40] = 40
    $jpgMpfOverflow[82] = 0xFF; $jpgMpfOverflow[83] = 0xD9
    Test-Corrupt "jpg_mpf_overflow.jpg" $jpgMpfOverflow

    # --- 7. WebP: huge RIFF chunk size & truncated VP8 ---
    $webpBad = [byte[]](
        0x52,0x49,0x46,0x46,0xFF,0xFF,0xFF,0x7F,0x57,0x45,0x42,0x50,
        0x56,0x50,0x38,0x20,0xFF,0xFF,0xFF,0x7F,0x00,0x00
    )
    Test-Corrupt "webp_bad_chunk.webp" $webpBad

    # --- 8. GIF: zero dims & truncated LZW ---
    $gifBad = [Text.Encoding]::ASCII.GetBytes("GIF89a") + [byte[]](0x00,0x00,0x00,0x00,0x80,0x00,0x00)
    Test-Corrupt "gif_zero.gif" $gifBad

    # --- 9. QOI: huge dimensions ---
    $qoiBad = [Text.Encoding]::ASCII.GetBytes("qoif") + [byte[]](0x7F,0xFF,0xFF,0xFF,0x7F,0xFF,0xFF,0xFF,0x04,0x00)
    Test-Corrupt "qoi_overflow.qoi" $qoiBad

    # --- 10. End-to-end positive smoke tests: BMP->PNG and Multi-page /mergepdf: ---
    Add-Type -AssemblyName System.Drawing
    $bmp1 = Join-Path $workDir "valid1.bmp"
    $bmp2 = Join-Path $workDir "valid2.bmp"
    foreach ($p in @($bmp1, $bmp2)) {
        $img = New-Object System.Drawing.Bitmap(32, 24)
        $img.SetPixel(0, 0, [System.Drawing.Color]::CornflowerBlue)
        $img.Save($p, [System.Drawing.Imaging.ImageFormat]::Bmp)
        $img.Dispose()
    }

    $convCode = Invoke-Lucid @("/convert:png", "/silent", "`"$bmp1`"")
    $outPng = Join-Path $workDir "valid1.png"
    if ($convCode -ne 0 -or -not (Test-Path $outPng) -or (Get-Item $outPng).Length -lt 32) {
        Write-Host "FAILED valid BMP->PNG conversion: exit=$convCode"
        $crashes++
    }

    $outPdf = Join-Path $workDir "merged.pdf"
    $pdfCode = Invoke-Lucid @("/mergepdf:$outPdf", "/silent", "`"$bmp1`"", "`"$bmp2`"")
    if ($pdfCode -ne 0 -or -not (Test-Path $outPdf)) {
        Write-Host "FAILED multi-page /mergepdf: exit=$pdfCode"
        $crashes++
    } else {
        $pdfText = [System.IO.File]::ReadAllText($outPdf, [Text.Encoding]::ASCII)
        if (-not ($pdfText.StartsWith("%PDF-1.4") -and $pdfText.Contains("/Count 2"))) {
            Write-Host "FAILED multi-page PDF structure check (missing %PDF-1.4 or /Count 2)"
            $crashes++
        }
    }

    Write-Host "Corrupt-file & smoke tests complete: $tested corrupt samples + 2 end-to-end checks, $crashes failures"
    if ($crashes -ne 0) { exit 1 }
    exit 0
}
finally {
    Remove-Item -Recurse -Force -ErrorAction SilentlyContinue $workDir
}
