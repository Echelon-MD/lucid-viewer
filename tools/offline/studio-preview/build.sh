#!/bin/bash
# Builds the portable Studio preview with MinGW-w64 (Linux / WSL): ./build.sh -> build/LucidViewer-Studio.exe
set -e
cd "$(dirname "$0")"
S=../../../src/LucidViewer/Studio
mkdir -p build
for f in $S/quirc/*.c; do x86_64-w64-mingw32-gcc -O2 -c $f -o build/$(basename $f .c).o; done
x86_64-w64-mingw32-windres preview.rc -O coff -o build/preview.res
x86_64-w64-mingw32-g++ -std=c++17 -O2 -municode -mwindows -I$S PreviewMain.cpp $S/StudioCore.cpp $S/StudioAdjust.cpp \
  $S/StudioRegions.cpp $S/StudioQr.cpp $S/StudioWin.cpp $S/StudioText.cpp $S/StudioUi.cpp $S/StudioEditor.cpp \
  $S/StudioMonitors.cpp $S/StudioWarp.cpp $S/StudioCollage.cpp build/*.o build/preview.res -o build/LucidViewer-Studio.exe \
  -static -s -Wl,--dynamicbase,--nxcompat,--high-entropy-va \
  -lgdiplus -lwindowscodecs -lole32 -loleaut32 -lshell32 -lcomdlg32 -lcomctl32 -luuid -lgdi32 -lshcore
ls -la build/LucidViewer-Studio.exe
