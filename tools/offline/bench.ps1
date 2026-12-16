# Lucid Viewer: measure how fast a photo is on screen, with the benchmark of the project (tools\bench).
# Same method as the README: 2 MP JPEG, 24 MP JPEG, 24 MP PNG, median of 10 warm starts. Needs Python 3 and Pillow.
#   .\tools\offline\bench.ps1
#   .\tools\offline\bench.ps1 -Compare "C:\Program Files\Lucid Viewer\LucidViewer.exe"   also another program
# Results: bench\results.jsonl (one line per program and image). Nothing leaves the computer.
param([string]$Exe = "src\LucidViewer\bin\x64\Release\LucidViewer.exe", [string]$Compare = "", [int]$Runs = 10)
$ErrorActionPreference = "Stop"
$null = & python -c "import PIL" 2>&1
if ($LASTEXITCODE -ne 0) { throw "needs Python 3 with Pillow (pip install pillow)" }
New-Item -ItemType Directory -Force bench | Out-Null
if (-not (Test-Path bench\b24.jpg)) { & python tools\bench\startup_bench.py --make-image bench\b24.jpg }
if (-not (Test-Path bench\b24.png)) { & python tools\bench\startup_bench.py --make-image bench\b24.png }
if (-not (Test-Path bench\b2.jpg)) {
    & python -c "from PIL import Image; Image.open(r'bench\b24.jpg').resize((1732, 1155), Image.LANCZOS).save(r'bench\b2.jpg', quality=92)"
}
$programs = @(@{ Name = "Lucid Viewer"; Path = (Resolve-Path $Exe).Path })
if ($Compare) { $programs += @{ Name = [IO.Path]::GetFileNameWithoutExtension($Compare); Path = $Compare } }
foreach ($p in $programs) {
    foreach ($img in "b2.jpg", "b24.jpg", "b24.png") {
        & python tools\bench\startup_bench.py --name $p.Name --image (Resolve-Path "bench\$img").Path --runs $Runs --out bench\results.jsonl -- $p.Path "{image}"
    }
}
