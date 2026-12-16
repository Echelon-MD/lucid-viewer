# Lucid Viewer: one time preparation on a Windows PC (run from the repository root in a "Developer PowerShell for VS")
#  1. WTL (header library) at a fixed commit
#  2. ALL image libraries built from source with vcpkg at a fixed commit (vcpkg checks the SHA-512 of every source
#     download), with Control Flow Guard / CET / ASLR (packaging\vcpkg-triplets). The repository has no prebuilt binaries.
#  3. Visual C++ runtime DLLs (signed by Microsoft) copied from the Visual Studio installation next to the libraries
#  4. the U2-Net model for background removal, checked with SHA-256 (goes into the setup)
# Needs: git, Visual Studio 2022/2026 with "Desktop development with C++" and the ATL component.
$ErrorActionPreference = "Stop"
$env:VCPKG_DISABLE_METRICS = "1"

$wtlCommit = "804aaad67b42138f08f61bc0df3d22ca4a4c5c71"
if (-not (Test-Path "deps\WTL-sf\Include\atlapp.h")) {
    if (Test-Path deps\WTL-sf) { Remove-Item deps\WTL-sf -Recurse -Force }
    git clone --filter=blob:none https://git.code.sf.net/p/wtl/git deps/WTL-sf
    git -C deps/WTL-sf checkout --quiet $wtlCommit
}
if ((git -C deps/WTL-sf rev-parse HEAD) -ne $wtlCommit) { throw "WTL is not at the expected commit" }
"WTL ok ($wtlCommit)"

$vcpkgCommit = "29718cfec805208b4e2d80ed91e681143b488dd7"
if (-not (Test-Path vcpkg)) { git clone --filter=blob:none https://github.com/microsoft/vcpkg.git vcpkg }
git -C vcpkg fetch --quiet origin
git -C vcpkg checkout --quiet $vcpkgCommit
if ((git -C vcpkg rev-parse HEAD) -ne $vcpkgCommit) { throw "vcpkg is not at the expected commit" }
if (-not (Test-Path vcpkg\vcpkg.exe)) { & .\vcpkg\bootstrap-vcpkg.bat -disableMetrics }
# libheif[core,libde265]: only the HEIC decoder, as in the original (the vcpkg default would add the x265 encoder)
$packages = @("libjpeg-turbo", "libpng[apng]", "zlib", "libwebp", "libjxl", "libheif[core,libde265]", "libavif[dav1d]", "lcms", "libraw")
& .\vcpkg\vcpkg.exe install @packages --overlay-ports=packaging/vcpkg-ports --overlay-triplets=packaging/vcpkg-triplets --triplet x64-windows-hardened --host-triplet x64-windows --clean-after-build
if ($LASTEXITCODE -ne 0) { throw "vcpkg failed" }
$v = "vcpkg\installed\x64-windows-hardened"
if (Test-Path deps\x64) { Remove-Item deps\x64 -Recurse -Force }
New-Item -ItemType Directory -Force deps\x64 | Out-Null
Copy-Item "$v\include" deps\x64\include -Recurse
Copy-Item "$v\lib" deps\x64\lib -Recurse
Copy-Item "$v\bin" deps\x64\bin -Recurse
# license texts of the libraries (vcpkg writes one per package) and of WTL, installed to {app}\licenses\libraries
New-Item -ItemType Directory -Force deps\x64\licenses | Out-Null
Get-ChildItem "$v\share" -Directory | Where-Object { $_.Name -notlike "vcpkg-*" } | ForEach-Object {
    $c = Join-Path $_.FullName "copyright"
    if (Test-Path $c) { Copy-Item $c "deps\x64\licenses\$($_.Name).txt" }
}
$wtlLicense = Get-ChildItem deps\WTL-sf -File -Recurse -Depth 1 | Where-Object { $_.Name -match "MS-PL|^License" } | Select-Object -First 1
if ($wtlLicense) { Copy-Item $wtlLicense.FullName deps\x64\licenses\WTL-MS-PL.txt }
else { Set-Content deps\x64\licenses\WTL-MS-PL.txt "WTL (Windows Template Library) is licensed under the Microsoft Public License (MS-PL): https://opensource.org/license/ms-pl-html" }
if ((Get-ChildItem deps\x64\licenses).Count -lt 10) { throw "license texts of the libraries are missing" }
"License texts: $((Get-ChildItem deps\x64\licenses).Count) files"
"Libraries built from source:"
Get-ChildItem deps\x64\bin\*.dll | ForEach-Object { "  $($_.Name)" }
# nothing the viewer does not need (encoders, JPEG 2000) goes next to the program
$unneeded = Get-ChildItem deps\x64\bin\*.dll | Where-Object { $_.Name -match 'x265|jasper|aom|svt|openh264|kvazaar|x264|vvenc|vvdec|uvg266|openjp|tiff|gif' }
if ($unneeded) { throw "unneeded libraries were built: $($unneeded.Name -join ', ')" }

# Visual C++ runtime next to the program (the libraries use it; a PC without the VC++ redistributable runs too)
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
$crt = Get-ChildItem "$vs\VC\Redist\MSVC\*\x64\Microsoft.VC14*.CRT" -Directory | Sort-Object FullName | Select-Object -Last 1
if (-not $crt) { throw "Visual C++ runtime not found in $vs\VC\Redist" }
foreach ($dll in Get-ChildItem "$($crt.FullName)\*.dll") {
    $sig = Get-AuthenticodeSignature $dll.FullName
    if ($sig.Status -ne "Valid" -or $sig.SignerCertificate.Subject -notmatch "O=Microsoft Corporation") { throw "$($dll.Name) is not signed by Microsoft" }
    Copy-Item $dll.FullName deps\x64\bin\
}
"Visual C++ runtime ok ($($crt.FullName))"

$modelSha = "8d10d2f3bb75ae3b6d527c77944fc5e7dcd94b29809d47a739a7a728a912b491"
New-Item -ItemType Directory -Force build\models | Out-Null
$model = "build\models\u2net.onnx"
if (-not (Test-Path $model) -or (Get-FileHash $model -Algorithm SHA256).Hash.ToLower() -ne $modelSha) {
    Invoke-WebRequest "https://github.com/danielgatis/rembg/releases/download/v0.0.0/u2net.onnx" -OutFile $model
    if ((Get-FileHash $model -Algorithm SHA256).Hash.ToLower() -ne $modelSha) { Remove-Item $model; throw "model SHA-256 does not match" }
}
"model ok"
