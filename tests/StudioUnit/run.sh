#!/bin/bash
# Unit tests of the Studio core on Linux or WSL: g++ (or clang++) and ImageMagick (to read the test pages).
set -e
cd "$(dirname "$0")"
S=../../src/LucidViewer/Studio
mkdir -p build
for f in page page_qr; do convert data/$f.png -depth 8 BGRA:build/$f.bgra; done
for f in $S/quirc/*.c; do gcc -O1 -g -fsanitize=address,undefined -c $f -o build/$(basename $f .c).o; done
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all unit_tests.cpp \
  $S/StudioCore.cpp $S/StudioAdjust.cpp $S/StudioRegions.cpp $S/StudioQr.cpp $S/StudioWarp.cpp build/*.o -o build/unit_tests -lpthread
./build/unit_tests build
