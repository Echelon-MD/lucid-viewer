// Fuzzing of the Studio code that works on image content from outside (screenshots, opened files, pasted images):
// QR scan + payload decoding, link finding, smart region detection, masks, blur / pixelate / inpaint, scaling and
// the adjustments with values the sliders allow. Built with clang -fsanitize=fuzzer,address,undefined (see run.sh).
#include "../../src/LucidViewer/Studio/StudioCore.h"
#include "../../src/LucidViewer/Studio/StudioRegions.h"
#include "../../src/LucidViewer/Studio/StudioAdjust.h"
#include "../../src/LucidViewer/Studio/StudioWarp.h"
#include "../../src/LucidViewer/Studio/StudioQr.cpp" // the static payload decoder is tested directly
#include <cstdint>
#include <cstring>
#include <cmath>

using namespace Studio;

struct Reader {
	const uint8_t* p; size_t n, i = 0;
	uint8_t U8() { return i < n ? p[i++] : 0; }
	int Int(int lo, int hi) { int v = (U8() << 8) | U8(); return lo + v % (hi - lo + 1); }
	float F(float lo, float hi) { return lo + (hi - lo) * ((U8() << 8) | U8()) / 65535.0f; }
	float AnyFloat() { uint32_t u = (uint32_t)U8() << 24 | (uint32_t)U8() << 16 | (uint32_t)U8() << 8 | U8(); float f; memcpy(&f, &u, 4); return f; }
};

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
	if (size < 8) return 0;
	Reader r{ data, size };
	int mode = r.U8();
	int w = 1 + r.U8() % 160, h = 1 + r.U8() % 160;
	Image img(w, h, 0);
	// pixels: the rest of the input, repeated; mode bit 3 makes it two-tone (QR / table like structures)
	size_t base = r.i;
	for (size_t k = 0; k < img.Px.size(); k++) {
		size_t j = base + (k * 4) % std::max<size_t>(1, size - base);
		uint32_t c = 0;
		for (int b = 0; b < 4; b++) c = c << 8 | data[(j + b) % size];
		if (mode & 8) c = (c & 0x80) ? 0xFF000000 : 0xFFFFFFFF;
		img.Px[k] = c;
	}

	switch (mode % 9) {
	case 0: { // QR on the image, plus the payload decoder on raw bytes
		ScanQr(img);
		std::wstring t = DecodePayload(data, (int)std::min<size_t>(size, 8896));
		FindLinks(t);
		IsWebAddress(t);
		break;
	}
	case 1:
		FindRegions(img);
		break;
	case 2: { // masks with any coordinates, including NaN / infinity
		std::vector<std::pair<float, float>> pts;
		int n = r.Int(0, 12);
		for (int k = 0; k < n; k++) pts.push_back({ r.AnyFloat(), r.AnyFloat() });
		Mask m = PolygonMask(w, h, pts);
		Mask e = EllipseMask(w, h, RectI(r.Int(-500, 500), r.Int(-500, 500), r.Int(-500, 500), r.Int(-500, 500)));
		Mask q = RectMask(w, h, RectI(r.Int(-500, 500), r.Int(-500, 500), r.Int(-500, 500), r.Int(-500, 500)));
		Image a = img; BlurImageInMask(a, m, r.Int(0, 300));
		Image b = img; PixelateInMask(b, e, r.Int(0, 300));
		Image c = img; FillMask(c, q, 0x80FF0000);
		Image d = img; ClearMask(d, m);
		RectI bounds; ExtractMasked(img, e, &bounds);
		Dilate(q, r.Int(0, 64));
		break;
	}
	case 3: { // inpaint (fills a removed area from the surroundings)
		Mask m = EllipseMask(w, h, RectI(r.Int(-50, 200), r.Int(-50, 200), r.Int(0, 200), r.Int(0, 200)));
		Image a = img; Inpaint(a, m);
		break;
	}
	case 4: { // geometry
		Crop(img, RectI(r.Int(-500, 500), r.Int(-500, 500), r.Int(-500, 500), r.Int(-500, 500)));
		Scale(img, r.Int(0, 400), r.Int(0, 400));
		Rotate90(img, r.U8() & 1);
		Flip(img, r.U8() & 1);
		break;
	}
	case 5: case 6: { // adjustments with every value the panel allows
		AdjustParams p;
		p.Exposure = r.F(-4, 4); p.Brightness = r.F(-100, 100); p.Contrast = r.F(-100, 100);
		p.Highlights = r.F(-100, 100); p.Shadows = r.F(-100, 100); p.Whites = r.F(-100, 100); p.Blacks = r.F(-100, 100);
		p.Gamma = r.F(-100, 100);
		p.LevelInBlack = r.F(0, 254); p.LevelInWhite = r.F(p.LevelInBlack + 1, 255); p.LevelGamma = r.F(0.1f, 9.99f);
		p.LevelOutBlack = r.F(0, 255); p.LevelOutWhite = r.F(0, 255);
		int nc = r.Int(0, 6);
		for (int k = 0; k < nc; k++) p.Curve.push_back(CurvePoint{ r.F(0, 1), r.F(0, 1) });
		p.Temperature = r.F(-100, 100); p.Tint = r.F(-100, 100); p.Vibrance = r.F(-100, 100); p.Saturation = r.F(-100, 100);
		p.Hue = r.F(-180, 180);
		for (int k = 0; k < HSL_COUNT; k++) { p.HslHue[k] = r.F(-100, 100); p.HslSat[k] = r.F(-100, 100); p.HslLum[k] = r.F(-100, 100); }
		for (int k = 0; k < 3; k++) { p.BalShadows[k] = r.F(-100, 100); p.BalMidtones[k] = r.F(-100, 100); p.BalHighlights[k] = r.F(-100, 100); }
		p.Clarity = r.F(-100, 100); p.Dehaze = r.F(-100, 100); p.Sharpness = r.F(0, 100); p.SharpRadius = r.F(0.5f, 5);
		p.NoiseReduction = r.F(0, 100); p.Blur = r.F(0, 100); p.Vignette = r.F(-100, 100); p.Grain = r.F(0, 100);
		p.Effect = r.Int(0, 3); p.Posterize = r.U8() & 1 ? r.Int(2, 64) : 0; p.Threshold = r.U8() & 1 ? r.Int(1, 255) : 0;
		p.Opacity = r.F(0, 100);
		Mask m;
		if (mode & 16) m = EllipseMask(w, h, RectI(0, 0, w, h));
		ApplyAdjust(img, p, r.Int(0, 8000), (mode & 16) ? &m : nullptr);
		AdjustParams a; AutoAdjust(img, a); ApplyAdjust(img, a);
		break;
	}
	case 7: { // link finding on text from OCR / QR (UTF-16 from the bytes)
		std::wstring t;
		for (size_t k = r.i; k + 1 < size; k += 2) t.push_back((wchar_t)(data[k] | data[k + 1] << 8));
		FindLinks(t);
		IsWebAddress(t);
		Trim(t);
		break;
	}
	case 8: { // crop to polygons and quadrilaterals with any corners, transforms with any slider values
		std::vector<PointF2> pts;
		int n = r.Int(0, 14);
		for (int k = 0; k < n; k++) pts.push_back({ (r.U8() & 1) ? r.AnyFloat() : r.F(-50, 250), (r.U8() & 1) ? r.AnyFloat() : r.F(-50, 250) });
		PolygonCrop(img, pts, (r.U8() & 1) ? 0xFFFFFFFF : 0);
		PointF2 q[4];
		for (int k = 0; k < 4; k++) q[k] = { (r.U8() & 3) == 0 ? r.AnyFloat() : r.F(-100, 300), (r.U8() & 3) == 0 ? r.AnyFloat() : r.F(-100, 300) };
		PerspectiveCrop(img, q, r.Int(0, 300), r.Int(0, 300));
		WarpParams w;
		w.Vertical = r.F(-100, 100); w.Horizontal = r.F(-100, 100); w.Angle = r.F(-45, 45); w.ShearX = r.F(-100, 100);
		w.ShearY = r.F(-100, 100); w.BendX = r.F(-100, 100); w.BendY = r.F(-100, 100); w.Scale = r.F(50, 200);
		ApplyWarp(img, w);
		DefaultPolygon(w.Scale > 120 ? 0 : img.W, img.H, r.Int(-5, 80));
		break;
	}
	}
	return 0;
}
