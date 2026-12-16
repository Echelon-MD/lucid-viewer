#pragma once

// Lucid Viewer Studio: editor, collage and image analysis.
// This header has no Windows dependency, the algorithms (adjustments, region detection, inpainting) build anywhere.

#include <cstdint>
#include <vector>
#include <string>
#include <algorithm>
#include <cmath>
#include <functional>

namespace Studio {

	// 32 bit pixels in memory order B, G, R, A (0xAARRGGBB as uint32), straight (not premultiplied) alpha.
	// The same layout as GDI DIBs and Gdiplus PixelFormat32bppARGB.
	struct Image {
		int W = 0, H = 0;
		std::vector<uint32_t> Px;

		Image() {}
		Image(int w, int h, uint32_t fill = 0xFFFFFFFF) : W(w), H(h), Px((size_t)w * h, fill) {}
		bool Empty() const { return W <= 0 || H <= 0 || Px.empty(); }
		uint32_t& At(int x, int y) { return Px[(size_t)y * W + x]; }
		uint32_t At(int x, int y) const { return Px[(size_t)y * W + x]; }
	};

	struct RectI {
		int X = 0, Y = 0, W = 0, H = 0;
		RectI() {}
		RectI(int x, int y, int w, int h) : X(x), Y(y), W(w), H(h) {}
		int Right() const { return X + W; }
		int Bottom() const { return Y + H; }
		bool Empty() const { return W <= 0 || H <= 0; }
		bool Contains(int x, int y) const { return x >= X && y >= Y && x < X + W && y < Y + H; }
		long long Area() const { return (long long)std::max(0, W) * std::max(0, H); }
		RectI Intersect(const RectI& o) const {
			int l = std::max(X, o.X), t = std::max(Y, o.Y), r = std::min(Right(), o.Right()), b = std::min(Bottom(), o.Bottom());
			return (r > l && b > t) ? RectI(l, t, r - l, b - t) : RectI();
		}
		RectI Union(const RectI& o) const {
			if (Empty()) return o;
			if (o.Empty()) return *this;
			int l = std::min(X, o.X), t = std::min(Y, o.Y), r = std::max(Right(), o.Right()), b = std::max(Bottom(), o.Bottom());
			return RectI(l, t, r - l, b - t);
		}
		RectI Inflate(int d) const { return RectI(X - d, Y - d, W + 2 * d, H + 2 * d); }
	};

	// 8 bit coverage mask with the size of an image (0: outside, 255: inside)
	struct Mask {
		int W = 0, H = 0;
		std::vector<uint8_t> M;
		Mask() {}
		Mask(int w, int h, uint8_t fill = 0) : W(w), H(h), M((size_t)w * h, fill) {}
		bool Empty() const { return M.empty(); }
		uint8_t& At(int x, int y) { return M[(size_t)y * W + x]; }
		uint8_t At(int x, int y) const { return M[(size_t)y * W + x]; }
		RectI Bounds() const;
	};

	inline uint8_t ChB(uint32_t c) { return (uint8_t)(c); }
	inline uint8_t ChG(uint32_t c) { return (uint8_t)(c >> 8); }
	inline uint8_t ChR(uint32_t c) { return (uint8_t)(c >> 16); }
	inline uint8_t ChA(uint32_t c) { return (uint8_t)(c >> 24); }
	inline uint32_t MakePx(int r, int g, int b, int a = 255) {
		auto c = [](int v) { return (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v); };
		return (c(a) << 24) | (c(r) << 16) | (c(g) << 8) | c(b);
	}
	inline float Luma(uint32_t c) { return 0.2126f * ChR(c) + 0.7152f * ChG(c) + 0.0722f * ChB(c); }

	// Runs fn(begin, end) over [0, n) split into chunks on all CPU cores
	void ParallelFor(int n, const std::function<void(int, int)>& fn);

	// Image helpers (StudioCore.cpp)
	Image Crop(const Image& img, const RectI& r);
	Image Scale(const Image& img, int w, int h);            // area average when shrinking, bilinear when enlarging
	Image Rotate90(const Image& img, bool bClockwise);
	Image Flip(const Image& img, bool bHorizontal);
	void BoxBlurChannels(std::vector<float>& data, int w, int h, int nChannels, int radius, int passes = 3);
	void BlurImageInMask(Image& img, const Mask& mask, int radius);      // Gaussian-like blur where the mask is set
	void PixelateInMask(Image& img, const Mask& mask, int block);
	void FillMask(Image& img, const Mask& mask, uint32_t color);         // blends color by coverage
	void ClearMask(Image& img, const Mask& mask);                        // makes the masked pixels transparent
	// Fills the masked pixels from their surroundings (diffusion inpainting, multi scale), for removing text or objects
	void Inpaint(Image& img, const Mask& mask);
	// Copy of the bounding box of the mask, pixels outside the mask transparent
	Image ExtractMasked(const Image& img, const Mask& mask, RectI* pBounds = nullptr);
	void Dilate(Mask& mask, int radius);

	// Masks from shapes (image coordinates)
	Mask RectMask(int w, int h, const RectI& r);
	Mask EllipseMask(int w, int h, const RectI& r);
	Mask PolygonMask(int w, int h, const std::vector<std::pair<float, float>>& points); // anti aliased, even-odd

	// Small UTF-8 / wide helpers
	std::wstring Trim(const std::wstring& s);
}
