// Speed and memory of the Studio operations: bench <operation> <photo.bgra> <screenshot.bgra>
// The photo is 6000 x 4000 (24 MP), the screenshot 3840 x 2160 (4K). Prints milliseconds (best of 3) and the
// extra memory of the operation above the loaded images (peak resident set size).
#include "../../src/LucidViewer/Studio/StudioCore.h"
#include "../../src/LucidViewer/Studio/StudioAdjust.h"
#include "../../src/LucidViewer/Studio/StudioRegions.h"
#include "../../src/LucidViewer/Studio/StudioQr.h"
#include "../../src/LucidViewer/Studio/StudioWarp.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <algorithm>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")
#else
#include <sys/resource.h>
#endif
using namespace Studio;

static Image Load(const char* p, int w, int h) {
	Image im(w, h);
	FILE* f = fopen(p, "rb");
	if (!f || fread(im.Px.data(), 4, im.Px.size(), f) != im.Px.size()) { fprintf(stderr, "cannot read %s\n", p); exit(2); }
	fclose(f);
	return im;
}
#ifdef _WIN32
static long PeakMB() {
	PROCESS_MEMORY_COUNTERS pmc = { sizeof(pmc) };
	GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc));
	return (long)(pmc.PeakWorkingSetSize / (1024 * 1024));
}
#else
static long PeakMB() { struct rusage u; getrusage(RUSAGE_SELF, &u); return u.ru_maxrss / 1024; }
#endif

int main(int argc, char** argv) {
	if (argc < 4) return 2;
	std::string op = argv[1];
	Image photo = Load(argv[2], 6000, 4000), shot = Load(argv[3], 3840, 2160);
	Image preview = Scale(photo, 1600, 1067);
	long base = PeakMB();
	AdjustParams adj; adj.Exposure = 0.3f; adj.Contrast = 20; adj.Highlights = -30; adj.Shadows = 30; adj.Vibrance = 25;
	adj.Clarity = 20; adj.Sharpness = 30;
	AdjustParams quick; quick.Exposure = 0.3f; quick.Contrast = 20; quick.Vibrance = 25;
	WarpParams warp; warp.Vertical = 20; warp.BendX = 15; warp.Angle = 3;
	Mask quarter = EllipseMask(6000, 4000, RectI(1500, 1000, 3000, 2000));
	Mask hole = EllipseMask(6000, 4000, RectI(2800, 1800, 300, 200));
	PointF2 quad[4] = { { 300, 200 }, { 5700, 350 }, { 5600, 3800 }, { 400, 3700 } };
	std::function<void()> fn;
	if (op == "adjust-preview") fn = [&] { ApplyAdjust(preview, adj, 6000); };
	else if (op == "adjust-full") fn = [&] { ApplyAdjust(photo, adj); };
	else if (op == "adjust-full-light") fn = [&] { ApplyAdjust(photo, quick); };
	else if (op == "adjust-full-4k") fn = [&] { ApplyAdjust(shot, adj); };
	else if (op == "auto-adjust") fn = [&] { AdjustParams a; AutoAdjust(photo, a); };
	else if (op == "preview-scale") fn = [&] { Scale(photo, 1600, 1067); };
	else if (op == "rotate") fn = [&] { Rotate90(photo, true); };
	else if (op == "blur-selection") fn = [&] { Image c = photo; BlurImageInMask(c, quarter, 20); };
	else if (op == "pixelate-selection") fn = [&] { Image c = photo; PixelateInMask(c, quarter, 24); };
	else if (op == "erase-inpaint") fn = [&] { Image c = photo; Inpaint(c, hole); };
	else if (op == "smart-select-4k") fn = [&] { FindRegions(shot); };
	else if (op == "qr-scan-4k") fn = [&] { ScanQr(shot); };
	else if (op == "warp-preview") fn = [&] { ApplyWarp(preview, warp); };
	else if (op == "warp-full") fn = [&] { ApplyWarp(photo, warp); };
	else if (op == "perspective-crop") fn = [&] { PerspectiveCrop(photo, quad); };
	else if (op == "polygon-crop") fn = [&] { PolygonCrop(photo, DefaultPolygon(6000, 4000, 6), 0); };
	else { fprintf(stderr, "unknown operation\n"); return 2; }
	double best = 1e18;
	for (int i = 0; i < 3; i++) {
		auto t0 = std::chrono::steady_clock::now();
		fn();
		best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
	}
	printf("%-20s %8.0f ms %6ld MB\n", op.c_str(), best, PeakMB() - base);
	return 0;
}
