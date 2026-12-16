// Regression test: tiny QR finder patterns far apart made quirc read past quirc_version_db (index up to the
// thousands on large images). Must run clean under AddressSanitizer / UBSan.
#include "../../src/LucidViewer/Studio/StudioQr.h"
#include <cstdlib>
#include <cstdio>
using namespace Studio;
// three QR finder patterns, 1 px per module, far apart: the grid size estimate becomes about 4x the maximum
static void finder(Image& img, int x0, int y0) {
	for (int y = 0; y < 7; y++) for (int x = 0; x < 7; x++) {
		bool black = (x == 0 || x == 6 || y == 0 || y == 6) || (x >= 2 && x <= 4 && y >= 2 && y <= 4);
		img.Px[(size_t)(y0 + y) * img.W + x0 + x] = black ? 0xFF000000 : 0xFFFFFFFF;
	}
}
int main(int argc, char** argv) {
	for (int n : { 200, 400, 800, 2000, 4000 }) {
		Image img(n, n, 0xFFFFFFFF);
		finder(img, 4, 4); finder(img, n - 11, 4); finder(img, 4, n - 11);
		auto r = ScanQr(img);
		printf("far apart capstones, %d px: %zu codes\n", n, r.size());
	}
	(void)argc; (void)argv;
}
