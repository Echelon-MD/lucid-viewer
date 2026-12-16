// Security test: puts broken and malicious looking images on the clipboard and pastes them with the Studio
// paste code. Every case must be refused or pasted without a crash or a read outside the clipboard data.
#include "StudioWin.h"
#include <cstdio>
#include <cstring>
#include <vector>
using namespace Studio;

static bool Put(UINT format, const void* data, size_t size) {
	if (!OpenClipboard(NULL)) return false;
	EmptyClipboard();
	HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, size ? size : 1);
	if (size) { void* p = GlobalLock(h); memcpy(p, data, size); GlobalUnlock(h); }
	bool ok = SetClipboardData(format, h) != NULL;
	CloseClipboard();
	return ok;
}

static std::vector<uint8_t> Dib(int w, int h, int bits, int compression, int clrUsed, size_t pixelBytes, int headerSize = 40) {
	std::vector<uint8_t> d(40 + pixelBytes, 0x7F);
	BITMAPINFOHEADER bi = {};
	bi.biSize = headerSize; bi.biWidth = w; bi.biHeight = h; bi.biPlanes = 1; bi.biBitCount = (WORD)bits;
	bi.biCompression = compression; bi.biClrUsed = clrUsed;
	memcpy(d.data(), &bi, sizeof(bi));
	return d;
}

int main() {
	struct Case { const char* Name; UINT Format; std::vector<uint8_t> Data; bool ShouldPaste; };
	UINT png = RegisterClipboardFormatW(L"PNG");
	std::vector<Case> cases = {
		{ "valid 4x4 32 bit", CF_DIB, Dib(4, 4, 32, BI_RGB, 0, 64), true },
		{ "valid 3x2 24 bit (row padding)", CF_DIB, Dib(3, 2, 24, BI_RGB, 0, 24), true },
		{ "24 bit, rows not padded (16 of 24 bytes)", CF_DIB, Dib(3, 2, 24, BI_RGB, 0, 16), false },
		{ "only 10 bytes", CF_DIB, std::vector<uint8_t>(10, 0x41), false },
		{ "header size 0", CF_DIB, Dib(4, 4, 32, BI_RGB, 0, 64, 0), false },
		{ "header size 1 GB", CF_DIB, Dib(4, 4, 32, BI_RGB, 0, 64, 0x40000000), false },
		{ "claims 4000x4000, has 64 bytes", CF_DIB, Dib(4000, 4000, 32, BI_RGB, 0, 64), false },
		{ "width -5", CF_DIB, Dib(-5, 4, 32, BI_RGB, 0, 64), false },
		{ "height INT_MIN", CF_DIB, Dib(4, (int)0x80000000, 32, BI_RGB, 0, 64), false },
		{ "width 2 billion", CF_DIB, Dib(2000000000, 1, 32, BI_RGB, 0, 64), false },
		{ "65536 x 65536 (overflow of w*h*4)", CF_DIB, Dib(65536, 65536, 32, BI_RGB, 0, 64), false },
		{ "bit count 0", CF_DIB, Dib(4, 4, 0, BI_RGB, 0, 64), false },
		{ "bit count 7", CF_DIB, Dib(4, 4, 7, BI_RGB, 0, 64), false },
		{ "bit count 64", CF_DIB, Dib(4, 4, 64, BI_RGB, 0, 64), false },
		{ "8 bit with 1e9 palette colors", CF_DIB, Dib(4, 4, 8, BI_RGB, 1000000000, 64), false },
		{ "bitfields without masks", CF_DIB, Dib(4, 4, 32, BI_BITFIELDS, 0, 0), false },
		{ "RLE8 compressed", CF_DIB, Dib(4, 4, 8, BI_RLE8, 0, 64), false },
		{ "PNG: garbage", png, std::vector<uint8_t>(500, 0x55), false },
		{ "PNG: header only", png, { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 }, false },
		{ "empty PNG", png, {}, false },
	};
	int bad = 0;
	for (Case& c : cases) {
		if (!Put(c.Format, c.Data.data(), c.Data.size())) { printf("  (could not set clipboard) %s\n", c.Name); continue; }
		Image img;
		bool pasted = PasteImageFromClipboard(NULL, img);
		bool ok = pasted == c.ShouldPaste && (!pasted || (!img.Empty() && img.W < 70000 && img.H < 70000));
		if (!ok) bad++;
		printf("%s %-36s %s\n", ok ? "ok  " : "FAIL", c.Name, pasted ? "pasted" : "refused");
	}
	printf("\n%d cases, %d unexpected\n", (int)cases.size(), bad);
	return bad;
}
