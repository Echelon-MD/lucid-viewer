#!/bin/bash
# Builds and runs the Studio fuzzer on Linux (clang 14+): ./run.sh [seconds]
set -e
cd "$(dirname "$0")"
S=../../src/LucidViewer/Studio
clang -O1 -g -fsanitize=fuzzer-no-link,address,undefined -fno-sanitize-recover=all -c $S/quirc/*.c
clang++ -std=c++17 -O1 -g -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all -D_CRT_SECURE_NO_WARNINGS \
  fuzz_image.cpp $S/StudioCore.cpp $S/StudioRegions.cpp $S/StudioAdjust.cpp $S/StudioWarp.cpp decode.o identify.o quirc.o version_db.o -o fuzz_image -lpthread
clang++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all \
  regress_qr.cpp $S/StudioQr.cpp $S/StudioCore.cpp decode.o identify.o quirc.o version_db.o -o regress_qr -lpthread
./regress_qr
mkdir -p corpus
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=print_stacktrace=1 ./fuzz_image corpus seeds -max_total_time=${1:-600} -max_len=70000 -timeout=20 -rss_limit_mb=2048 -print_final_stats=1
