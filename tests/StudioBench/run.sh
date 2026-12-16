#!/bin/bash
# Speed and memory of the Studio operations on Linux / WSL (g++, ImageMagick). Usage: run.sh <photo> <screenshot>
set -e
cd "$(dirname "$0")"
S=../../src/LucidViewer/Studio
mkdir -p build
convert "${1:?photo}" -resize 6000x4000! -depth 8 BGRA:build/photo.bgra
convert "${2:?screenshot}" -resize 3840x2160! -depth 8 BGRA:build/shot.bgra
for f in $S/quirc/*.c; do gcc -O2 -c $f -o build/$(basename $f .c).o; done
g++ -std=c++17 -O2 bench.cpp $S/StudioCore.cpp $S/StudioAdjust.cpp $S/StudioRegions.cpp $S/StudioQr.cpp $S/StudioWarp.cpp build/*.o -o build/bench -lpthread
for op in preview-scale adjust-preview adjust-full-light adjust-full adjust-full-4k auto-adjust rotate blur-selection \
  pixelate-selection erase-inpaint smart-select-4k qr-scan-4k warp-preview warp-full perspective-crop polygon-crop; do
  ./build/bench $op build/photo.bgra build/shot.bgra
done
