// Lucid Viewer Studio: basic image operations, no Windows dependency
#include "StudioCore.h"
#include <thread>
#include <atomic>
#include <cstring>

namespace Studio {

	void ParallelFor(int n, const std::function<void(int, int)>& fn) {
		if (n <= 0) return;
		int nThreads = (int)std::thread::hardware_concurrency();
		if (nThreads < 1) nThreads = 1;
		if (nThreads > 32) nThreads = 32;
		if (n < 64 || nThreads == 1) { fn(0, n); return; }
		int nChunks = std::min(n, nThreads * 4);
		std::vector<std::thread> threads;
		std::atomic_int next(0);
		auto worker = [&]() {
			for (;;) {
				int c = next++;
				if (c >= nChunks) break;
				int b = (int)((long long)n * c / nChunks), e = (int)((long long)n * (c + 1) / nChunks);
				if (e > b) fn(b, e);
			}
		};
		for (int i = 1; i < nThreads; i++) threads.emplace_back(worker);
		worker();
		for (auto& t : threads) t.join();
	}

	RectI Mask::Bounds() const {
		int l = W, t = H, r = -1, b = -1;
		for (int y = 0; y < H; y++) {
			const uint8_t* row = &M[(size_t)y * W];
			for (int x = 0; x < W; x++) {
				if (row[x]) {
					if (x < l) l = x;
					if (x > r) r = x;
					if (y < t) t = y;
					b = y;
				}
			}
		}
		return r < 0 ? RectI() : RectI(l, t, r - l + 1, b - t + 1);
	}

	Image Crop(const Image& img, const RectI& rIn) {
		RectI r = rIn.Intersect(RectI(0, 0, img.W, img.H));
		Image out;
		if (r.Empty()) return out;
		out.W = r.W; out.H = r.H;
		out.Px.resize((size_t)r.W * r.H);
		for (int y = 0; y < r.H; y++) memcpy(&out.Px[(size_t)y * r.W], &img.Px[(size_t)(r.Y + y) * img.W + r.X], r.W * 4);
		return out;
	}

	Image Scale(const Image& img, int w, int h) {
		Image out;
		if (img.Empty() || w <= 0 || h <= 0) return out;
		out.W = w; out.H = h; out.Px.resize((size_t)w * h);
		if (w == img.W && h == img.H) { out.Px = img.Px; return out; }
		bool bShrink = w <= img.W && h <= img.H;
		double sx = (double)img.W / w, sy = (double)img.H / h;
		ParallelFor(h, [&](int y0, int y1) {
			for (int y = y0; y < y1; y++) {
				for (int x = 0; x < w; x++) {
					double r = 0, g = 0, b = 0, a = 0, n = 0;
					if (bShrink) {
						int xs = (int)(x * sx), xe = std::max(xs + 1, (int)((x + 1) * sx));
						int ys = (int)(y * sy), ye = std::max(ys + 1, (int)((y + 1) * sy));
						xe = std::min(xe, img.W); ye = std::min(ye, img.H);
						for (int yy = ys; yy < ye; yy++) {
							const uint32_t* row = &img.Px[(size_t)yy * img.W];
							for (int xx = xs; xx < xe; xx++) {
								uint32_t c = row[xx];
								double al = ChA(c);
								r += ChR(c) * al; g += ChG(c) * al; b += ChB(c) * al; a += al; n++;
							}
						}
					} else {
						double fx = (x + 0.5) * sx - 0.5, fy = (y + 0.5) * sy - 0.5;
						int x0 = (int)std::floor(fx), y0i = (int)std::floor(fy);
						double tx = fx - x0, ty = fy - y0i;
						for (int k = 0; k < 4; k++) {
							int xx = std::min(std::max(x0 + (k & 1), 0), img.W - 1);
							int yy = std::min(std::max(y0i + (k >> 1), 0), img.H - 1);
							double wgt = ((k & 1) ? tx : 1 - tx) * ((k >> 1) ? ty : 1 - ty);
							uint32_t c = img.Px[(size_t)yy * img.W + xx];
							double al = ChA(c) * wgt;
							r += ChR(c) * al; g += ChG(c) * al; b += ChB(c) * al; a += al; n += wgt;
						}
					}
					uint32_t px = 0;
					if (a > 0) px = MakePx((int)(r / a + 0.5), (int)(g / a + 0.5), (int)(b / a + 0.5), (int)(a / n + 0.5));
					out.Px[(size_t)y * w + x] = px;
				}
			}
		});
		return out;
	}

	Image Rotate90(const Image& img, bool bClockwise) {
		Image out;
		if (img.Empty()) return out;
		out.W = img.H; out.H = img.W; out.Px.resize(img.Px.size());
		for (int y = 0; y < img.H; y++)
			for (int x = 0; x < img.W; x++) {
				int nx = bClockwise ? img.H - 1 - y : y;
				int ny = bClockwise ? x : img.W - 1 - x;
				out.Px[(size_t)ny * out.W + nx] = img.Px[(size_t)y * img.W + x];
			}
		return out;
	}

	Image Flip(const Image& img, bool bHorizontal) {
		Image out = img;
		for (int y = 0; y < img.H; y++)
			for (int x = 0; x < img.W; x++) {
				int sx = bHorizontal ? img.W - 1 - x : x, sy = bHorizontal ? y : img.H - 1 - y;
				out.Px[(size_t)y * img.W + x] = img.Px[(size_t)sy * img.W + sx];
			}
		return out;
	}

	// One horizontal and one vertical running sum pass per iteration, three passes approximate a Gaussian
	void BoxBlurChannels(std::vector<float>& data, int w, int h, int nc, int radius, int passes) {
		if (radius <= 0 || w <= 0 || h <= 0) return;
		radius = std::min(radius, std::max(w, h));
		for (int p = 0; p < passes; p++) {
			// rows
			ParallelFor(h, [&](int y0, int y1) {
				std::vector<float> line((size_t)w * nc);
				for (int y = y0; y < y1; y++) {
					float* row = &data[(size_t)y * w * nc];
					memcpy(line.data(), row, sizeof(float) * w * nc);
					for (int c = 0; c < nc; c++) {
						double sum = 0;
						for (int k = -radius; k <= radius; k++) sum += line[(size_t)std::min(std::max(k, 0), w - 1) * nc + c];
						float inv = 1.0f / (2 * radius + 1);
						for (int x = 0; x < w; x++) {
							row[(size_t)x * nc + c] = (float)(sum * inv);
							int xa = std::min(x + radius + 1, w - 1), xr = std::max(x - radius, 0);
							sum += line[(size_t)xa * nc + c] - line[(size_t)xr * nc + c];
						}
					}
				}
			});
			// columns
			ParallelFor(w, [&](int x0, int x1) {
				std::vector<float> col((size_t)h * nc);
				for (int x = x0; x < x1; x++) {
					for (int y = 0; y < h; y++) for (int c = 0; c < nc; c++) col[(size_t)y * nc + c] = data[((size_t)y * w + x) * nc + c];
					for (int c = 0; c < nc; c++) {
						double sum = 0;
						for (int k = -radius; k <= radius; k++) sum += col[(size_t)std::min(std::max(k, 0), h - 1) * nc + c];
						float inv = 1.0f / (2 * radius + 1);
						for (int y = 0; y < h; y++) {
							data[((size_t)y * w + x) * nc + c] = (float)(sum * inv);
							int ya = std::min(y + radius + 1, h - 1), yr = std::max(y - radius, 0);
							sum += col[(size_t)ya * nc + c] - col[(size_t)yr * nc + c];
						}
					}
				}
			});
		}
	}

	static void ToFloat(const Image& img, const RectI& r, std::vector<float>& f) {
		f.resize((size_t)r.W * r.H * 4);
		for (int y = 0; y < r.H; y++)
			for (int x = 0; x < r.W; x++) {
				uint32_t c = img.Px[(size_t)(r.Y + y) * img.W + r.X + x];
				float* p = &f[((size_t)y * r.W + x) * 4];
				p[0] = ChB(c); p[1] = ChG(c); p[2] = ChR(c); p[3] = ChA(c);
			}
	}

	static void BlendInto(Image& img, const Mask& mask, const RectI& r, const std::vector<float>& f) {
		for (int y = 0; y < r.H; y++)
			for (int x = 0; x < r.W; x++) {
				int ix = r.X + x, iy = r.Y + y;
				uint8_t m = mask.At(ix, iy);
				if (!m) continue;
				const float* p = &f[((size_t)y * r.W + x) * 4];
				uint32_t& d = img.Px[(size_t)iy * img.W + ix];
				float t = m / 255.0f;
				auto mix = [t](float a, float b) { return (int)(a + (b - a) * t + 0.5f); };
				d = MakePx(mix(ChR(d), p[2]), mix(ChG(d), p[1]), mix(ChB(d), p[0]), mix(ChA(d), p[3]));
			}
	}

	void BlurImageInMask(Image& img, const Mask& mask, int radius) {
		RectI mb = mask.Bounds();
		if (mb.Empty() || radius <= 0) return;
		RectI r = mb.Inflate(radius * 3).Intersect(RectI(0, 0, img.W, img.H));
		std::vector<float> f;
		ToFloat(img, r, f);
		BoxBlurChannels(f, r.W, r.H, 4, radius, 3);
		BlendInto(img, mask, r, f);
	}

	void PixelateInMask(Image& img, const Mask& mask, int block) {
		RectI mb = mask.Bounds();
		if (mb.Empty()) return;
		block = std::max(2, block);
		std::vector<float> f((size_t)mb.W * mb.H * 4);
		for (int by = mb.Y; by < mb.Bottom(); by += block)
			for (int bx = mb.X; bx < mb.Right(); bx += block) {
				double s[4] = { 0, 0, 0, 0 }; int n = 0;
				int ex = std::min(bx + block, mb.Right()), ey = std::min(by + block, mb.Bottom());
				for (int y = by; y < ey; y++) for (int x = bx; x < ex; x++) {
					uint32_t c = img.At(x, y); s[0] += ChB(c); s[1] += ChG(c); s[2] += ChR(c); s[3] += ChA(c); n++;
				}
				for (int y = by; y < ey; y++) for (int x = bx; x < ex; x++) {
					float* p = &f[((size_t)(y - mb.Y) * mb.W + (x - mb.X)) * 4];
					for (int c = 0; c < 4; c++) p[c] = (float)(s[c] / n);
				}
			}
		BlendInto(img, mask, mb, f);
	}

	void FillMask(Image& img, const Mask& mask, uint32_t color) {
		RectI mb = mask.Bounds();
		for (int y = mb.Y; y < mb.Bottom(); y++)
			for (int x = mb.X; x < mb.Right(); x++) {
				uint8_t m = mask.At(x, y);
				if (!m) continue;
				uint32_t& d = img.At(x, y);
				float t = m / 255.0f;
				auto mix = [t](int a, int b) { return (int)(a + (b - a) * t + 0.5f); };
				d = MakePx(mix(ChR(d), ChR(color)), mix(ChG(d), ChG(color)), mix(ChB(d), ChB(color)), mix(ChA(d), ChA(color)));
			}
	}

	void ClearMask(Image& img, const Mask& mask) {
		RectI mb = mask.Bounds();
		for (int y = mb.Y; y < mb.Bottom(); y++)
			for (int x = mb.X; x < mb.Right(); x++) {
				uint8_t m = mask.At(x, y);
				if (!m) continue;
				uint32_t& d = img.At(x, y);
				int a = ChA(d) * (255 - m) / 255;
				d = (d & 0x00FFFFFF) | ((uint32_t)a << 24);
			}
	}

	Image ExtractMasked(const Image& img, const Mask& mask, RectI* pBounds) {
		RectI mb = mask.Bounds();
		if (pBounds) *pBounds = mb;
		Image out = Crop(img, mb);
		for (int y = 0; y < out.H; y++)
			for (int x = 0; x < out.W; x++) {
				uint8_t m = mask.At(mb.X + x, mb.Y + y);
				uint32_t& d = out.Px[(size_t)y * out.W + x];
				int a = ChA(d) * m / 255;
				d = (d & 0x00FFFFFF) | ((uint32_t)a << 24);
			}
		return out;
	}

	void Dilate(Mask& mask, int radius) {
		if (radius <= 0 || mask.Empty()) return;
		// separable max filter (square structuring element)
		Mask tmp = mask;
		for (int y = 0; y < mask.H; y++)
			for (int x = 0; x < mask.W; x++) {
				uint8_t v = 0;
				for (int k = std::max(0, x - radius); k <= std::min(mask.W - 1, x + radius); k++) v = std::max(v, mask.At(k, y));
				tmp.At(x, y) = v;
			}
		for (int y = 0; y < mask.H; y++)
			for (int x = 0; x < mask.W; x++) {
				uint8_t v = 0;
				for (int k = std::max(0, y - radius); k <= std::min(mask.H - 1, y + radius); k++) v = std::max(v, tmp.At(x, k));
				mask.At(x, y) = v;
			}
	}

	// Multi scale diffusion: the hole is filled at a coarse level first, finer levels start from that and smooth
	// toward their own known border. Works well for flat and gradient backgrounds (text, small objects).
	void Inpaint(Image& img, const Mask& mask) {
		RectI mb = mask.Bounds();
		if (mb.Empty()) return;
		int pad = std::max(8, std::max(mb.W, mb.H) / 4);
		RectI r = mb.Inflate(pad).Intersect(RectI(0, 0, img.W, img.H));
		struct Level { int w, h; std::vector<float> c; std::vector<uint8_t> known; };
		std::vector<Level> levels;
		Level l0; l0.w = r.W; l0.h = r.H; ToFloat(img, r, l0.c); l0.known.resize((size_t)r.W * r.H);
		for (int y = 0; y < r.H; y++) for (int x = 0; x < r.W; x++) l0.known[(size_t)y * r.W + x] = mask.At(r.X + x, r.Y + y) < 128 ? 1 : 0;
		levels.push_back(std::move(l0));
		while (levels.back().w > 8 && levels.back().h > 8 && levels.size() < 12) {
			const Level& f = levels.back();
			Level c; c.w = (f.w + 1) / 2; c.h = (f.h + 1) / 2;
			c.c.assign((size_t)c.w * c.h * 4, 0); c.known.assign((size_t)c.w * c.h, 0);
			for (int y = 0; y < c.h; y++) for (int x = 0; x < c.w; x++) {
				double s[4] = { 0, 0, 0, 0 }; int n = 0;
				for (int k = 0; k < 4; k++) {
					int fx = 2 * x + (k & 1), fy = 2 * y + (k >> 1);
					if (fx >= f.w || fy >= f.h || !f.known[(size_t)fy * f.w + fx]) continue;
					const float* p = &f.c[((size_t)fy * f.w + fx) * 4];
					for (int j = 0; j < 4; j++) s[j] += p[j];
					n++;
				}
				if (n) { for (int j = 0; j < 4; j++) c.c[((size_t)y * c.w + x) * 4 + j] = (float)(s[j] / n); c.known[(size_t)y * c.w + x] = 1; }
			}
			levels.push_back(std::move(c));
		}
		auto relax = [](Level& L, int iters) {
			std::vector<float> nc = L.c;
			for (int it = 0; it < iters; it++) {
				for (int y = 0; y < L.h; y++) for (int x = 0; x < L.w; x++) {
					size_t i = (size_t)y * L.w + x;
					if (L.known[i]) continue;
					double s[4] = { 0, 0, 0, 0 }; int n = 0;
					const int dx[4] = { -1, 1, 0, 0 }, dy[4] = { 0, 0, -1, 1 };
					for (int k = 0; k < 4; k++) {
						int xx = x + dx[k], yy = y + dy[k];
						if (xx < 0 || yy < 0 || xx >= L.w || yy >= L.h) continue;
						const float* p = &L.c[((size_t)yy * L.w + xx) * 4];
						for (int j = 0; j < 4; j++) s[j] += p[j];
						n++;
					}
					if (n) for (int j = 0; j < 4; j++) nc[i * 4 + j] = (float)(s[j] / n);
				}
				L.c.swap(nc); // known pixels are equal in both buffers, unknown ones are written again in the next round
			}
		};
		// coarsest: fill unknown with the mean of the known pixels, then relax
		Level& top = levels.back();
		double mean[4] = { 0, 0, 0, 0 }; int nk = 0;
		for (size_t i = 0; i < top.known.size(); i++) if (top.known[i]) { for (int j = 0; j < 4; j++) mean[j] += top.c[i * 4 + j]; nk++; }
		for (size_t i = 0; i < top.known.size(); i++) if (!top.known[i]) for (int j = 0; j < 4; j++) top.c[i * 4 + j] = nk ? (float)(mean[j] / nk) : 255.0f;
		relax(top, 60);
		for (int li = (int)levels.size() - 2; li >= 0; li--) {
			Level& f = levels[li];
			const Level& c = levels[li + 1];
			for (int y = 0; y < f.h; y++) for (int x = 0; x < f.w; x++) {
				size_t i = (size_t)y * f.w + x;
				if (f.known[i]) continue;
				// bilinear from the coarser level
				float cx = (x - 0.5f) / 2, cy = (y - 0.5f) / 2;
				int x0 = (int)std::floor(cx), y0 = (int)std::floor(cy);
				float tx = cx - x0, ty = cy - y0;
				for (int j = 0; j < 4; j++) {
					float v = 0;
					for (int k = 0; k < 4; k++) {
						int xx = std::min(std::max(x0 + (k & 1), 0), c.w - 1), yy = std::min(std::max(y0 + (k >> 1), 0), c.h - 1);
						float wgt = ((k & 1) ? tx : 1 - tx) * ((k >> 1) ? ty : 1 - ty);
						v += c.c[((size_t)yy * c.w + xx) * 4 + j] * wgt;
					}
					f.c[i * 4 + j] = v;
				}
			}
			relax(f, li == 0 ? 30 : 20);
		}
		const Level& L = levels[0];
		for (int y = 0; y < r.H; y++) for (int x = 0; x < r.W; x++) {
			uint8_t m = mask.At(r.X + x, r.Y + y);
			if (!m) continue;
			const float* p = &L.c[((size_t)y * r.W + x) * 4];
			uint32_t& d = img.At(r.X + x, r.Y + y);
			float t = m / 255.0f;
			auto mix = [t](float a, float b) { return (int)(a + (b - a) * t + 0.5f); };
			d = MakePx(mix(ChR(d), p[2]), mix(ChG(d), p[1]), mix(ChB(d), p[0]), mix(ChA(d), p[3]));
		}
	}

	Mask RectMask(int w, int h, const RectI& rIn) {
		Mask m(w, h);
		RectI r = rIn.Intersect(RectI(0, 0, w, h));
		for (int y = r.Y; y < r.Bottom(); y++) memset(&m.M[(size_t)y * w + r.X], 255, r.W);
		return m;
	}

	Mask EllipseMask(int w, int h, const RectI& r) {
		Mask m(w, h);
		if (r.Empty()) return m;
		double cx = r.X + r.W / 2.0, cy = r.Y + r.H / 2.0, rx = r.W / 2.0, ry = r.H / 2.0;
		RectI b = r.Intersect(RectI(0, 0, w, h));
		for (int y = b.Y; y < b.Bottom(); y++)
			for (int x = b.X; x < b.Right(); x++) {
				int n = 0;
				for (int sy = 0; sy < 4; sy++) for (int sx = 0; sx < 4; sx++) {
					double px = x + (sx + 0.5) / 4 - cx, py = y + (sy + 0.5) / 4 - cy;
					if ((px * px) / (rx * rx) + (py * py) / (ry * ry) <= 1.0) n++;
				}
				m.At(x, y) = (uint8_t)(n * 255 / 16);
			}
		return m;
	}

	Mask PolygonMask(int w, int h, const std::vector<std::pair<float, float>>& ptsIn) {
		Mask m(w, h);
		if (ptsIn.size() < 3 || w <= 0 || h <= 0) return m;
		// no NaN / infinity, and coordinates in a range that converts to int (points far outside are pulled in;
		// the part inside the image keeps its shape as long as they stay outside)
		std::vector<std::pair<float, float>> pts;
		const float limX = 4.0f * w + 64, limY = 4.0f * h + 64;
		for (const auto& p : ptsIn) {
			if (!(p.first == p.first) || !(p.second == p.second)) return m;
			pts.push_back({ std::max(-limX, std::min(limX, p.first)), std::max(-limY, std::min(limY, p.second)) });
		}
		float minY = pts[0].second, maxY = minY;
		for (auto& p : pts) { minY = std::min(minY, p.second); maxY = std::max(maxY, p.second); }
		int y0 = std::max(0, (int)std::floor(minY)), y1 = std::min(h - 1, (int)std::ceil(maxY));
		const int SUB = 4;
		std::vector<float> cover(w);
		std::vector<float> xs;
		for (int y = y0; y <= y1; y++) {
			std::fill(cover.begin(), cover.end(), 0.0f);
			for (int s = 0; s < SUB; s++) {
				float sy = y + (s + 0.5f) / SUB;
				xs.clear();
				for (size_t i = 0; i < pts.size(); i++) {
					auto a = pts[i], b = pts[(i + 1) % pts.size()];
					if ((a.second <= sy && b.second > sy) || (b.second <= sy && a.second > sy)) {
						xs.push_back(a.first + (sy - a.second) / (b.second - a.second) * (b.first - a.first));
					}
				}
				std::sort(xs.begin(), xs.end());
				for (size_t i = 0; i + 1 < xs.size(); i += 2) {
					float xa = std::max(0.0f, xs[i]), xb = std::min((float)w, xs[i + 1]);
					if (xb <= xa) continue;
					int ia = (int)std::floor(xa), ib = (int)std::floor(xb);
					if (ia == ib) { if (ia < w) cover[ia] += (xb - xa) / SUB; continue; }
					cover[ia] += (ia + 1 - xa) / SUB;
					for (int k = ia + 1; k < ib && k < w; k++) cover[k] += 1.0f / SUB;
					if (ib < w) cover[ib] += (xb - ib) / SUB;
				}
			}
			for (int x = 0; x < w; x++) m.At(x, y) = (uint8_t)std::min(255.0f, cover[x] * 255.0f + 0.5f);
		}
		return m;
	}

	std::wstring Trim(const std::wstring& s) {
		size_t b = s.find_first_not_of(L" \t\r\n"), e = s.find_last_not_of(L" \t\r\n");
		return b == std::wstring::npos ? std::wstring() : s.substr(b, e - b + 1);
	}
}
