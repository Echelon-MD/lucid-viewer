# Lucid Viewer: build, check and make the setup (run from the repository root in a "Developer PowerShell for VS",
# after tools\offline\prepare.ps1)
#   .\tools\offline\build.ps1            build, tests, security checks, setup
#   .\tools\offline\build.ps1 -NoSetup   without the setup
#   .\tools\offline\build.ps1 -Pgo       profile guided optimization (needs Python 3 and Pillow: pip install pillow)
# Every check stops the script when it fails.
param([switch]$NoSetup, [switch]$Pgo)
$ErrorActionPreference = "Stop"
$out = "src\LucidViewer\bin\x64\Release"

if (-not $Pgo) {
    msbuild src\LucidViewer.sln /t:WICLoader /t:LucidViewer /p:Configuration=Release /p:Platform=x64 /m /v:m
    if ($LASTEXITCODE -ne 0) { throw "build failed" }
} else {
    # PGO: 1. build with counters, 2. do the typical work (open a 2 MP JPEG, a 24 MP JPEG and a 24 MP PNG, three times
    # each, with the benchmark of the project), 3. build again: the compiler lays out and inlines the code that ran most.
    # The program does the same as without PGO; only the machine code is arranged better.
    $null = & python -c "import PIL" 2>&1
    if ($LASTEXITCODE -ne 0) { throw "PGO needs Python 3 with Pillow (pip install pillow)" }
    msbuild src\LucidViewer.sln /t:WICLoader /t:LucidViewer /p:Configuration=Release /p:Platform=x64 /p:WholeProgramOptimization=PGInstrument /m /v:m
    if ($LASTEXITCODE -ne 0) { throw "instrumented build failed" }
    $vsp = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
    $pgort = Get-ChildItem "$vsp\VC\Tools\MSVC\*\bin\Hostx64\x64\pgort140.dll" | Sort-Object FullName | Select-Object -Last 1
    if (-not $pgort) { throw "pgort140.dll not found in Visual Studio" }
    Copy-Item $pgort.FullName $out -Force
    Remove-Item "$out\*.pgc" -ErrorAction SilentlyContinue
    $train = Join-Path $env:TEMP "lucidviewer-pgo"
    New-Item -ItemType Directory -Force $train | Out-Null
    & python tools\bench\startup_bench.py --make-image "$train\b24.jpg"
    & python tools\bench\startup_bench.py --make-image "$train\b24.png"
    & python -c "from PIL import Image; Image.open(r'$train\b24.jpg').resize((1732, 1155), Image.LANCZOS).save(r'$train\b2.jpg', quality=92)"
    foreach ($img in "b2.jpg", "b24.jpg", "b24.png") {
        & python tools\bench\startup_bench.py --name "pgo training" --image "$train\$img" --runs 3 --out "$train\training.jsonl" -- "$out\LucidViewer.exe" "{image}"
    }
    if (-not (Get-ChildItem "$out\LucidViewer*.pgc" -ErrorAction SilentlyContinue)) { throw "no profile data was written" }
    msbuild src\LucidViewer.sln /t:WICLoader /t:LucidViewer /p:Configuration=Release /p:Platform=x64 /p:WholeProgramOptimization=PGOptimize /m /v:m
    if ($LASTEXITCODE -ne 0) { throw "optimized build failed" }
    Remove-Item "$out\pgort140.dll", "$out\*.pgc" -ErrorAction SilentlyContinue
    Remove-Item $train -Recurse -Force
}
"Built: $out\LucidViewer.exe"

# ---- tests of the original project: unit tests and broken / malicious looking files (must not crash)
msbuild tests\UnitTests\UnitTests.vcxproj /p:Configuration=Release /p:Platform=x64 /v:m
if ($LASTEXITCODE -ne 0) { throw "unit tests do not build" }
& .\tests\UnitTests\bin\UnitTests.exe
if ($LASTEXITCODE -ne 0) { throw "unit tests failed" }
& .\tests\FuzzTests\run_corrupt_tests.ps1
if ($LASTEXITCODE -ne 0) { throw "corrupt file tests failed" }
"Tests ok"

$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
$dumpbin = (Get-ChildItem "$vs\VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe" | Select-Object -First 1).FullName
$files = Get-ChildItem "$out\*" -Include *.exe, *.dll

# ---- origin: every DLL is built here from source (deps\x64\bin from vcpkg, or WICLoader) or signed by Microsoft
$built = @{}
Get-ChildItem deps\x64\bin\*.dll | ForEach-Object { $built[$_.Name.ToLower()] = (Get-FileHash $_.FullName -Algorithm SHA256).Hash }
$bad = 0
foreach ($f in $files) {
    $n = $f.Name.ToLower()
    $h = (Get-FileHash $f.FullName -Algorithm SHA256).Hash
    $sig = Get-AuthenticodeSignature $f.FullName
    if ($n -eq "lucidviewer.exe" -or $n -eq "wicloader.dll") { $src = "built in this run" }
    elseif ($sig.Status -eq "Valid" -and $sig.SignerCertificate.Subject -match "O=Microsoft Corporation") { $src = "Microsoft (signed)" }
    elseif ($built.ContainsKey($n) -and $built[$n] -eq $h) { $src = "built from source (vcpkg)" }
    else { $src = "UNKNOWN"; $bad++ }
    "{0,-26} {1}" -f $f.Name, $src
}
if ($bad -gt 0) { throw "$bad file(s) of unknown origin" }

# ---- no network: no network library is imported (ws2_32 only for the byte order functions of LibRaw / dcraw)
$forbidden = 'urlmon|wininet|winhttp|wsock32|mswsock|dnsapi|iphlpapi|websocket|webio|netapi32|winnsi|rasapi32|wcmapi|bitsproxy|qmgr'
$byteOrder = @('htonl', 'htons', 'ntohl', 'ntohs', 'Ordinal 8', 'Ordinal 9', 'Ordinal 14', 'Ordinal 15')
foreach ($f in $files) {
    $dll = ""
    foreach ($line in (& $dumpbin /nologo /imports $f.FullName)) {
        $t = $line.Trim()
        if ($t -match '^[\w\-\.]+\.dll$') { $dll = $t.ToLower(); if ($dll -match $forbidden) { "$($f.Name) imports $dll"; $bad++ }; continue }
        if ($dll -eq "ws2_32.dll") {
            $fn = $null
            if ($t -match 'Ordinal\s+(\d+)$') { $fn = "Ordinal $($Matches[1])" }
            elseif ($t -match '^(?:[0-9A-Fa-f]+\s+)+([A-Za-z_]\w*)$' -and $Matches[1] -ne 'Characteristics') { $fn = $Matches[1] }
            if ($fn -and -not ($byteOrder -contains $fn)) { "$($f.Name) uses ws2_32 $fn"; $bad++ }
        }
    }
    $bytes = [IO.File]::ReadAllBytes($f.FullName)
    $text = [Text.Encoding]::ASCII.GetString($bytes) + [Text.Encoding]::Unicode.GetString($bytes)
    foreach ($api in 'URLDownloadToFile', 'URLOpenBlockingStream', 'InternetOpen', 'WinHttpOpen', 'Windows.Web.Http', 'Windows.Networking', 'BackgroundDownloader') {
        if ($text.Contains($api)) { "$($f.Name) contains $api"; $bad++ }
    }
}
if ($bad -gt 0) { throw "network code found" }
"No network code."

# ---- speed and memory: the large format libraries are delay loaded (loaded only when such a file is opened)
$exe = Join-Path $out "LucidViewer.exe"
$section = ""; $normal = @(); $delayed = @()
foreach ($line in (& $dumpbin /nologo /dependents $exe)) {
    $t = $line.Trim()
    if ($t -match 'delay load dependencies') { $section = "delay"; continue }
    if ($t -match 'following dependencies') { $section = "normal"; continue }
    if ($t -match '^[\w\-\.]+\.dll$') { if ($section -eq "delay") { $delayed += $t.ToLower() } elseif ($section -eq "normal") { $normal += $t.ToLower() } }
}
foreach ($lazy in 'turbojpeg.dll', 'libpng16.dll', 'libwebp.dll', 'libwebpdemux.dll', 'jxl.dll', 'jxl_threads.dll', 'heif.dll', 'avif.dll', 'lcms2.dll', 'raw_r.dll') {
    if ($normal -contains $lazy) { throw "$lazy is loaded at start (must be delay loaded)" }
    if ($delayed -contains $lazy -and -not (Test-Path (Join-Path $out $lazy))) { throw "$lazy is not in the program folder (check the vcpkg DLL name, Helpers.cpp IsDllAvailable)" }
}
"Loaded at start: $($normal -join ', ')"
"Loaded when needed: $($delayed -join ', ')"

# ---- exploit protections of the program and the libraries built here (Microsoft runtime DLLs are not checked)
foreach ($f in $files) {
    $sig = Get-AuthenticodeSignature $f.FullName
    if ($sig.Status -eq "Valid" -and $sig.SignerCertificate.Subject -match "O=Microsoft Corporation") { continue }
    $h = (& $dumpbin /nologo /headers /loadconfig $f.FullName) -join "`n"
    $missing = @()
    if ($h -notmatch 'Dynamic base') { $missing += 'ASLR' }
    if ($h -notmatch 'High Entropy Virtual Addresses') { $missing += 'high entropy ASLR' }
    if ($h -notmatch 'NX compatible') { $missing += 'DEP' }
    if ($h -notmatch 'Guard') { $missing += 'Control Flow Guard' }
    if ($missing.Count -gt 0) {
        # the program itself must have all of them, a library is reported
        if ($f.Extension -eq ".exe") { throw "$($f.Name) misses: $($missing -join ', ')" }
        "WARNING $($f.Name) misses: $($missing -join ', ')"
    }
}
"Exploit protections checked."

if (-not $NoSetup) {
    $iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
    if (-not (Test-Path $iscc)) { throw "Inno Setup 6 is not installed (winget install JRSoftware.InnoSetup)" }
    & $iscc installer\LucidViewer.iss
    if ($LASTEXITCODE -ne 0) { throw "setup failed" }
    Get-ChildItem installer\Output\*.exe | ForEach-Object { "Setup: $($_.FullName)  SHA-256 $((Get-FileHash $_.FullName -Algorithm SHA256).Hash.ToLower())" }
    "Scan it with Microsoft Defender before installing: right click > Scan with Microsoft Defender"
}
