// Unit tests of the Studio core (no Windows needed): every check compares a result with the expected value.
// Built with AddressSanitizer and UBSan by run.sh; the test pages in data/ are converted to raw BGRA by run.sh.
#include "../../src/LucidViewer/Studio/StudioCore.h"
#include "../../src/LucidViewer/Studio/StudioAdjust.h"
#include "../../src/LucidViewer/Studio/StudioRegions.h"
#include "../../src/LucidViewer/Studio/StudioQr.h"
#include "../../src/LucidViewer/Studio/StudioWarp.h"
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

using namespace Studio;

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, what) do { if (cond) { g_pass++; } else { g_fail++; printf("  FAIL %s (%s:%d)\n", what, __FILE__, __LINE__); } } while (0)
#define SECTION(name) printf("%s\n", name)

static Image LoadRaw(const char* path, int w, int h) {
	Image im(w, h);
	FILE* f = fopen(path, "rb");
	if (!f) return Image();
	size_t n = fread(im.Px.data(), 4, im.Px.size(), f);
	fclose(f);
	return n == im.Px.size() ? im : Image();
}

static Image Gradient(int w, int h) {
	Image im(w, h);
	for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) im.At(x, y) = MakePx(x * 255 / std::max(1, w - 1), y * 255 / std::max(1, h - 1), 128);
	return im;
}

static double MeanLuma(const Image& im) {
	double s = 0;
	for (uint32_t c : im.Px) s += Luma(c);
	return s / im.Px.size();
}

static double StdLuma(const Image& im) {
	double m = MeanLuma(im), s = 0;
	for (uint32_t c : im.Px) s += (Luma(c) - m) * (Luma(c) - m);
	return std::sqrt(s / im.Px.size());
}

static int MaskCount(const Mask& m, int threshold = 128) {
	int n = 0;
	for (uint8_t v : m.M) n += v >= threshold;
	return n;
}

static double IoU(const RectI& a, const RectI& b) {
	RectI i = a.Intersect(b);
	double inter = (double)i.Area(), uni = (double)a.Area() + (double)b.Area() - inter;
	return uni > 0 ? inter / uni : 0;
}

static void TestGeometry() {
	SECTION("Geometry: crop, scale, rotate, flip");
	Image g = Gradient(64, 48);
	Image c = Crop(g, RectI(10, 5, 20, 30));
	CHECK(c.W == 20 && c.H == 30 && c.At(0, 0) == g.At(10, 5), "crop size and content");
	Image co = Crop(g, RectI(-10, -10, 1000, 1000));
	CHECK(co.W == 64 && co.H == 48, "crop is clamped to the image");
	Image s = Scale(Image(100, 80, 0xFF336699), 33, 21);
	bool same = true;
	for (uint32_t p : s.Px) same &= p == 0xFF336699;
	CHECK(s.W == 33 && s.H == 21 && same, "scaling keeps a flat color");
	Image r = g;
	for (int i = 0; i < 4; i++) r = Rotate90(r, true);
	CHECK(r.Px == g.Px, "four quarter turns give the original");
	CHECK(Rotate90(g, true).W == 48 && Rotate90(g, false).At(0, 0) == g.At(63, 0), "quarter turn size and corner");
	CHECK(Flip(Flip(g, true), true).Px == g.Px && Flip(Flip(g, false), false).Px == g.Px, "flipping twice gives the original");
}

static void TestMasks() {
	SECTION("Selections: rectangle, ellipse, polygon, dilate");
	Mask rm = RectMask(100, 100, RectI(10, 20, 30, 40));
	CHECK(MaskCount(rm) == 30 * 40 && rm.Bounds().X == 10 && rm.Bounds().H == 40, "rectangle mask area and bounds");
	Mask em = EllipseMask(200, 200, RectI(0, 0, 200, 100));
	double area = 3.14159265 * 100 * 50;
	CHECK(std::fabs(MaskCount(em) - area) / area < 0.02, "ellipse area within 2 %");
	Mask pm = PolygonMask(100, 100, { { 10, 20 }, { 40, 20 }, { 40, 60 }, { 10, 60 } });
	int diff = 0;
	for (size_t i = 0; i < pm.M.size(); i++) diff += (pm.M[i] >= 128) != (rm.M[i] >= 128);
	CHECK(diff == 0, "rectangular polygon equals the rectangle mask");
	Mask tri = PolygonMask(100, 100, { { 0, 0 }, { 100, 0 }, { 0, 100 } });
	CHECK(std::abs(MaskCount(tri) - 5000) < 150, "triangle covers half the image");
	CHECK(MaskCount(PolygonMask(50, 50, { { NAN, 1 }, { 2, 3 }, { 4, 5 } })) == 0, "NaN corner gives an empty selection");
	Mask d = rm;
	Dilate(d, 3);
	CHECK(MaskCount(d) == 36 * 46, "dilate by 3 grows each side by 3");
}

static void TestRetouch() {
	SECTION("Retouching: blur, pixelate, fill, erase, inpaint, extract");
	Image flat(80, 60, 0xFF808080);
	Mask m = RectMask(80, 60, RectI(20, 20, 30, 20));
	Image b = flat;
	BlurImageInMask(b, m, 6);
	CHECK(b.Px == flat.Px, "blur of a flat area changes nothing");
	// noise: a linear gradient would stay the same under a blur
	Image g(80, 60);
	for (size_t i = 0; i < g.Px.size(); i++) g.Px[i] = MakePx((int)(i * 37 % 251), (int)(i * 91 % 241), (int)(i * 13 % 239));
	Image gb = g;
	BlurImageInMask(gb, m, 6);
	bool outsideSame = true, insideChanged = false;
	for (int y = 0; y < 60; y++) for (int x = 0; x < 80; x++) {
		if (m.At(x, y) == 0) outsideSame &= gb.At(x, y) == g.At(x, y);
		else insideChanged |= gb.At(x, y) != g.At(x, y);
	}
	CHECK(outsideSame && insideChanged, "blur only inside the selection");
	Image noise(64, 64);
	for (size_t i = 0; i < noise.Px.size(); i++) noise.Px[i] = MakePx((int)(i * 37 % 251), (int)(i * 91 % 241), (int)(i * 13 % 239));
	Image px = noise;
	PixelateInMask(px, RectMask(64, 64, RectI(0, 0, 64, 64)), 16);
	CHECK(px.At(1, 1) == px.At(14, 14) && px.At(1, 1) != px.At(17, 1), "pixelate makes 16 px blocks");
	Image f = flat;
	FillMask(f, m, 0xFFFF0000);
	CHECK(f.At(30, 30) == 0xFFFF0000 && f.At(5, 5) == 0xFF808080, "fill inside the selection only");
	Image cl = flat;
	ClearMask(cl, m);
	CHECK(ChA(cl.At(30, 30)) == 0 && ChA(cl.At(5, 5)) == 255, "erase makes the selection transparent");
	Image gi = Gradient(120, 90), hole = gi;
	Mask hm = EllipseMask(120, 90, RectI(45, 30, 30, 30));
	FillMask(hole, hm, 0xFFFF00FF);
	Inpaint(hole, hm);
	double err = 0;
	int n = 0;
	for (int y = 0; y < 90; y++) for (int x = 0; x < 120; x++) if (hm.At(x, y) > 200) { err += std::fabs(Luma(hole.At(x, y)) - Luma(gi.At(x, y))); n++; }
	CHECK(n > 0 && err / n < 12, "inpaint fills a hole in a gradient close to the original (mean error < 12)");
	RectI bounds;
	Image ex = ExtractMasked(gi, hm, &bounds);
	CHECK(ex.W == bounds.W && ex.H == bounds.H && ChA(ex.At(0, 0)) < 255, "extract crops to the selection with transparent corners");
}

static void TestAdjust() {
	SECTION("Adjustments");
	Image g = Gradient(64, 64);
	AdjustParams id;
	CHECK(ApplyAdjust(g, id).Px == g.Px, "no adjustment gives the original");
	AdjustParams br; br.Brightness = 40;
	CHECK(MeanLuma(ApplyAdjust(g, br)) > MeanLuma(g) + 5, "brightness raises the mean");
	AdjustParams ex; ex.Exposure = -1;
	CHECK(MeanLuma(ApplyAdjust(g, ex)) < MeanLuma(g) - 5, "negative exposure darkens");
	AdjustParams ct; ct.Contrast = 60;
	CHECK(StdLuma(ApplyAdjust(g, ct)) > StdLuma(g), "contrast spreads the tones");
	AdjustParams gray; gray.Saturation = -100;
	Image gs = ApplyAdjust(g, gray);
	bool isGray = true;
	for (uint32_t c : gs.Px) isGray &= std::abs(ChR(c) - ChG(c)) <= 2 && std::abs(ChG(c) - ChB(c)) <= 2;
	CHECK(isGray, "saturation -100 gives gray");
	AdjustParams inv; inv.Effect = EFFECT_INVERT;
	Image iv = ApplyAdjust(g, inv);
	CHECK(std::abs(ChR(iv.At(10, 10)) - (255 - ChR(g.At(10, 10)))) <= 1, "invert");
	AdjustParams th; th.Threshold = 128;
	bool two = true;
	for (uint32_t c : ApplyAdjust(g, th).Px) two &= (ChR(c) == 0 || ChR(c) == 255) && ChR(c) == ChG(c);
	CHECK(two, "threshold gives black and white only");
	AdjustParams po; po.Posterize = 4;
	bool levels[256] = { false };
	int nLevels = 0;
	for (uint32_t c : ApplyAdjust(g, po).Px) if (!levels[ChR(c)]) { levels[ChR(c)] = true; nLevels++; }
	CHECK(nLevels <= 4, "posterize 4 gives at most 4 levels");
	AdjustParams op = br; op.Opacity = 0;
	CHECK(ApplyAdjust(g, op).Px == g.Px, "opacity 0 keeps the original");
	Mask half = RectMask(64, 64, RectI(0, 0, 32, 64));
	Image hm = ApplyAdjust(g, br, 0, &half);
	CHECK(hm.At(50, 30) == g.At(50, 30) && hm.At(10, 30) != g.At(10, 30), "adjustment only inside the selection");
	Image low(64, 64);
	for (int i = 0; i < 64 * 64; i++) { int v = 70 + (i % 64) * 110 / 63; low.Px[i] = MakePx(v, v, v); }
	AdjustParams au;
	AutoAdjust(low, au);
	CHECK(StdLuma(ApplyAdjust(low, au)) > StdLuma(low) * 1.3, "auto adjust stretches a dull image (70..180)");
	Image nearlyFlat(64, 64);
	for (int i = 0; i < 64 * 64; i++) { int v = 100 + (i % 64) / 4; nearlyFlat.Px[i] = MakePx(v, v, v); }
	AdjustParams af;
	AutoAdjust(nearlyFlat, af);
	CHECK(af.LevelInBlack == 0 && af.LevelInWhite == 255, "auto adjust leaves an almost flat image alone (no noise boost)");
	CHECK(std::fabs(EvalCurve({ { 0, 0 }, { 1, 1 } }, 0.3f) - 0.3f) < 0.01f, "straight curve");
}

static void TestRegions(const Image& page) {
	SECTION("Smart selection on a test page (text, two tables, photo, diagram)");
	if (page.Empty()) { CHECK(false, "test page data/page.png missing"); return; }
	std::vector<Region> regs = FindRegions(page);
	struct Expect { ERegionKind Kind; RectI Rect; const char* Name; };
	const Expect expected[] = {
		{ REGION_PHOTO, RectI(820, 68, 521, 323), "photo" },
		{ REGION_DIAGRAM, RectI(812, 512, 476, 247), "diagram" },
		{ REGION_TABLE, RectI(40, 260, 541, 183), "table with lines" },
		{ REGION_TABLE, RectI(40, 500, 512, 139), "table without vertical lines" },
		{ REGION_TEXT, RectI(32, 28, 580, 123), "title and paragraph" },
		{ REGION_TEXT, RectI(37, 757, 605, 99), "text at the bottom" },
	};
	for (const Expect& e : expected) {
		bool ok = false;
		for (const Region& r : regs) if (r.Kind == e.Kind && IoU(r.Rect, e.Rect) > 0.7) ok = true;
		char what[96];
		snprintf(what, sizeof(what), "finds the %s", e.Name);
		CHECK(ok, what);
	}
	CHECK(RegionAt(regs, 1000, 200) >= 0 && regs[RegionAt(regs, 1000, 200)].Kind == REGION_PHOTO, "click on the photo selects the photo");
}

static void TestQr(const Image& qrPage) {
	SECTION("QR codes and links");
	if (qrPage.Empty()) { CHECK(false, "test page data/page_qr.png missing"); return; }
	std::vector<QrCode> codes = ScanQr(qrPage);
	auto has = [&](const std::wstring& t) { for (const QrCode& q : codes) if (q.Text == t) return true; return false; };
	CHECK(codes.size() == 3, "three codes on the page");
	CHECK(has(L"https://example.com/ekg?ders=fizyoloji&\u015f=\u011f"), "code with Turkish letters (UTF-8)");
	CHECK(has(L"WIFI:T:WPA;S:Ev;P:sifre123;;"), "small Wi-Fi code");
	CHECK(has(L"ters QR kod"), "light code on dark background");
	Image rot = Rotate90(qrPage, true);
	CHECK(ScanQr(rot).size() == 3, "codes found after a quarter turn");
	CHECK(ScanQr(Image(300, 200, 0xFFFFFFFF)).empty(), "no code on an empty page");
	// a 4K screenshot with one small code: found without the slow enlarged pass
	Image big(3840, 2160, 0xFFFFFFFF);
	RectI src(1260, 870, 71, 71);
	for (int y = 0; y < src.H; y++) for (int x = 0; x < src.W; x++) big.At(3000 + x, 1800 + y) = qrPage.At(src.X + x, src.Y + y);
	std::vector<QrCode> bc = ScanQr(big);
	CHECK(bc.size() == 1 && bc[0].Rect.X >= 2995 && bc[0].Rect.X <= 3005, "small code in a 4K image, with its position");
	std::vector<std::wstring> links = FindLinks(L"Bak: https://a.com/x?y=1, www.ornek.com.tr ve mail@site.com; kod 3.14");
	CHECK(links.size() == 2, "two web addresses in the text");
	CHECK(IsWebAddress(L"https://example.com") && IsWebAddress(L"www.ornek.org") && !IsWebAddress(L"3.14") && !IsWebAddress(L"merhaba"), "web address detection");
}

static void TestWarp() {
	SECTION("Crop with corners, perspective, bend");
	Image chk(400, 300);
	for (int y = 0; y < 300; y++) for (int x = 0; x < 400; x++) chk.At(x, y) = ((x / 50 + y / 50) & 1) ? 0xFFFFFFFF : 0xFF000000;
	CHECK(ApplyWarp(chk, WarpParams()).Px == chk.Px, "no transform gives the original");
	PointF2 q[4] = { { 100, 50 }, { 300, 50 }, { 300, 250 }, { 100, 250 } };
	CHECK(PerspectiveCrop(chk, q).Px == Crop(chk, RectI(100, 50, 200, 200)).Px, "upright quad equals a plain crop");
	PointF2 sk[4] = { { 20, 30 }, { 380, 10 }, { 390, 290 }, { 10, 270 } };
	Image pk = PerspectiveCrop(chk, sk);
	CHECK(pk.W > 350 && pk.H > 250 && ChA(pk.At(pk.W / 2, pk.H / 2)) == 255, "skewed quad becomes a full rectangle");
	PointF2 bad[4] = { { 5, 5 }, { 5, 5 }, { 5, 5 }, { 5, 5 } };
	CHECK(PerspectiveCrop(chk, bad).Empty(), "quad without area is refused");
	for (int n = 3; n <= 12; n++) {
		std::vector<PointF2> pts = DefaultPolygon(400, 300, n);
		Image pc = PolygonCrop(chk, pts, 0);
		bool ok = (int)pts.size() == n && !pc.Empty() && ChA(pc.At(pc.W / 2, pc.H / 2)) == 255;
		if (n != 4) ok &= ChA(pc.At(0, 0)) == 0;
		char what[64];
		snprintf(what, sizeof(what), "crop with %d corners", n);
		CHECK(ok, what);
	}
	Image white = PolygonCrop(chk, DefaultPolygon(400, 300, 6), 0xFFFFFFFF);
	CHECK(white.At(0, 0) == 0xFFFFFFFF, "outside on white");
	WarpParams v; v.Vertical = 60;
	Image wv = ApplyWarp(chk, v);
	int topOpaque = 0, bottomOpaque = 0;
	for (int x = 0; x < 400; x++) { topOpaque += ChA(wv.At(x, 2)) > 0; bottomOpaque += ChA(wv.At(x, 297)) > 0; }
	CHECK(topOpaque > bottomOpaque, "vertical perspective makes the top wider");
	WarpParams bx; bx.BendX = 70;
	Image wb = ApplyWarp(chk, bx);
	CHECK(ChA(wb.At(200, 297)) == 0 && ChA(wb.At(3, 297)) > 0 && ChA(wb.At(200, 3)) > 0, "horizontal bend: the rows bow up, below the middle it becomes empty");
	WarpParams r; r.Angle = 90; r.Scale = 100;
	Image sq(200, 200);
	for (int y = 0; y < 200; y++) for (int x = 0; x < 200; x++) sq.At(x, y) = x < 100 ? 0xFFFF0000 : 0xFF0000FF;
	Image rs = ApplyWarp(sq, r);
	CHECK(ChR(rs.At(100, 20)) > 200 && ChB(rs.At(100, 180)) > 200, "90 degrees clockwise: the left (red) half goes to the top");
}

int main(int argc, char** argv) {
	setlocale(LC_ALL, "C.UTF-8");
	const char* dir = argc > 1 ? argv[1] : ".";
	std::string a = std::string(dir) + "/page.bgra", b = std::string(dir) + "/page_qr.bgra";
	Image page = LoadRaw(a.c_str(), 1400, 1000), qrPage = LoadRaw(b.c_str(), 1400, 1000);
	TestGeometry();
	TestMasks();
	TestRetouch();
	TestAdjust();
	TestRegions(page);
	TestQr(qrPage);
	TestWarp();
	printf("\n%d checks passed, %d failed\n", g_pass, g_fail);
	return g_fail == 0 ? 0 : 1;
}
