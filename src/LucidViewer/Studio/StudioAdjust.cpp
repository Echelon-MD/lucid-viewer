// Lucid Viewer Studio: photo adjustments (no Windows dependency)
#include "StudioAdjust.h"
#include <cstring>

namespace Studio {

	static bool IsIdentityCurve(const std::vector<CurvePoint>& c) {
		if (c.size() < 2) return true;
		for (const CurvePoint& p : c) if (std::fabs(p.X - p.Y) > 1e-4f) return false;
		return true;
	}

	bool AdjustParams::IsIdentity() const {
		if (Exposure || Brightness || Contrast || Highlights || Shadows || Whites || Blacks || Gamma) return false;
		if (LevelInBlack != 0 || LevelInWhite != 255 || LevelGamma != 1.0f || LevelOutBlack != 0 || LevelOutWhite != 255) return false;
		if (!IsIdentityCurve(Curve) || !IsIdentityCurve(CurveR) || !IsIdentityCurve(CurveG) || !IsIdentityCurve(CurveB)) return false;
		if (Temperature || Tint || Vibrance || Saturation || Hue) return false;
		for (int i = 0; i < HSL_COUNT; i++) if (HslHue[i] || HslSat[i] || HslLum[i]) return false;
		for (int i = 0; i < 3; i++) if (BalShadows[i] || BalMidtones[i] || BalHighlights[i]) return false;
		if (Clarity || Dehaze || Sharpness || NoiseReduction || Blur || Vignette || Grain) return false;
		if (Effect != EFFECT_NONE || Posterize || Threshold) return false;
		return Opacity >= 100;
	}

	// Monotone cubic interpolation (Fritsch-Carlson)
	float EvalCurve(const std::vector<CurvePoint>& ptsIn, float x) {
		if (ptsIn.size() < 2) return x;
		std::vector<CurvePoint> p = ptsIn;
		std::sort(p.begin(), p.end(), [](const CurvePoint& a, const CurvePoint& b) { return a.X < b.X; });
		if (x <= p.front().X) return p.front().Y;
		if (x >= p.back().X) return p.back().Y;
		size_t n = p.size();
		std::vector<float> d(n - 1), m(n);
		for (size_t i = 0; i + 1 < n; i++) {
			float dx = std::max(1e-6f, p[i + 1].X - p[i].X);
			d[i] = (p[i + 1].Y - p[i].Y) / dx;
		}
		m[0] = d[0]; m[n - 1] = d[n - 2];
		for (size_t i = 1; i + 1 < n; i++) m[i] = (d[i - 1] * d[i] <= 0) ? 0 : (d[i - 1] + d[i]) / 2;
		for (size_t i = 0; i + 1 < n; i++) {
			if (d[i] == 0) { m[i] = m[i + 1] = 0; continue; }
			float a = m[i] / d[i], b = m[i + 1] / d[i];
			float s = a * a + b * b;
			if (s > 9) { float t = 3 / std::sqrt(s); m[i] = t * a * d[i]; m[i + 1] = t * b * d[i]; }
		}
		size_t k = 0;
		while (k + 1 < n && x > p[k + 1].X) k++;
		float h = std::max(1e-6f, p[k + 1].X - p[k].X), t = (x - p[k].X) / h;
		float t2 = t * t, t3 = t2 * t;
		float y = (2 * t3 - 3 * t2 + 1) * p[k].Y + (t3 - 2 * t2 + t) * h * m[k] + (-2 * t3 + 3 * t2) * p[k + 1].Y + (t3 - t2) * h * m[k + 1];
		return std::min(1.0f, std::max(0.0f, y));
	}

	static inline float Clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
	static inline float SrgbToLin(float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); }
	static inline float LinToSrgb(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f; }
	static inline float Smoothstep(float a, float b, float x) { float t = Clamp01((x - a) / (b - a)); return t * t * (3 - 2 * t); }
	static inline float Lum(const float* p) { return 0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2]; }

	// Per channel tone function: exposure, levels, blacks/whites, brightness, gamma, contrast, curves
	static float Tone(const AdjustParams& p, float v) {
		if (p.Exposure != 0) v = LinToSrgb(Clamp01(SrgbToLin(Clamp01(v)) * std::pow(2.0f, p.Exposure)));
		// levels
		float inB = p.LevelInBlack / 255.0f, inW = std::max(inB + 1.0f / 255, p.LevelInWhite / 255.0f);
		v = Clamp01((v - inB) / (inW - inB));
		if (p.LevelGamma != 1.0f && v > 0) v = std::pow(v, 1.0f / std::max(0.05f, p.LevelGamma));
		v = (p.LevelOutBlack + v * (p.LevelOutWhite - p.LevelOutBlack)) / 255.0f;
		// blacks and whites move the ends
		if (p.Blacks != 0) { float b = p.Blacks / 100; float w = (1 - v) * (1 - v) * (1 - v); v = Clamp01(v + b * 0.2f * w); }
		if (p.Whites != 0) { float b = p.Whites / 100; float w = v * v * v; v = Clamp01(v + b * 0.2f * w); }
		// brightness: midtone weighted shift
		if (p.Brightness != 0) { float b = p.Brightness / 100; v = Clamp01(v + b * 0.3f * 4 * v * (1 - v)); }
		if (p.Gamma != 0 && v > 0) v = std::pow(v, std::pow(2.0f, -p.Gamma / 100 * 0.8f));
		// contrast: normalized logistic S-curve or linear flattening
		if (p.Contrast > 0) {
			float a = p.Contrast / 100 * 9;
			auto s = [a](float x) { return 1 / (1 + std::exp(-a * (x - 0.5f))); };
			float s0 = s(0), s1 = s(1);
			v = (s(v) - s0) / (s1 - s0);
		} else if (p.Contrast < 0) {
			v = 0.5f + (v - 0.5f) * (1 + p.Contrast / 100 * 0.75f);
		}
		if (!IsIdentityCurve(p.Curve)) v = EvalCurve(p.Curve, Clamp01(v));
		return Clamp01(v);
	}

	struct ToneLut {
		static const int N = 1024;
		float T[3][N + 1];
		void Build(const AdjustParams& p) {
			const std::vector<CurvePoint>* ch[3] = { &p.CurveR, &p.CurveG, &p.CurveB };
			for (int i = 0; i <= N; i++) {
				float v = Tone(p, (float)i / N);
				for (int c = 0; c < 3; c++) T[c][i] = IsIdentityCurve(*ch[c]) ? v : EvalCurve(*ch[c], v);
			}
		}
		float Get(int c, float v) const {
			v = Clamp01(v) * N;
			int i = (int)v; if (i >= N) return T[c][N];
			float t = v - i;
			return T[c][i] + (T[c][i + 1] - T[c][i]) * t;
		}
	};

	static void RgbToHsl(float r, float g, float b, float& h, float& s, float& l) {
		float mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b));
		l = (mx + mn) / 2;
		if (mx - mn < 1e-6f) { h = 0; s = 0; return; }
		float d = mx - mn;
		s = l > 0.5f ? d / (2 - mx - mn) : d / (mx + mn);
		if (mx == r) h = (g - b) / d + (g < b ? 6 : 0);
		else if (mx == g) h = (b - r) / d + 2;
		else h = (r - g) / d + 4;
		h *= 60;
	}
	static float HueToRgb(float p, float q, float t) {
		if (t < 0) t += 1;
		if (t > 1) t -= 1;
		if (t < 1.0f / 6) return p + (q - p) * 6 * t;
		if (t < 0.5f) return q;
		if (t < 2.0f / 3) return p + (q - p) * (2.0f / 3 - t) * 6;
		return p;
	}
	static void HslToRgb(float h, float s, float l, float& r, float& g, float& b) {
		if (s <= 0) { r = g = b = l; return; }
		h = std::fmod(h, 360.0f); if (h < 0) h += 360;
		float q = l < 0.5f ? l * (1 + s) : l + s - l * s, p = 2 * l - q, hk = h / 360;
		r = HueToRgb(p, q, hk + 1.0f / 3); g = HueToRgb(p, q, hk); b = HueToRgb(p, q, hk - 1.0f / 3);
	}

	// Weights of the 8 color bands for a hue (triangular between neighbouring band centers)
	static void BandWeights(float h, float w[HSL_COUNT]) {
		static const float centers[HSL_COUNT + 1] = { 0, 30, 60, 120, 180, 240, 270, 300, 360 };
		for (int i = 0; i < HSL_COUNT; i++) w[i] = 0;
		for (int i = 0; i < HSL_COUNT; i++) {
			float a = centers[i], b = centers[i + 1];
			if (h >= a && h < b) {
				float t = (h - a) / (b - a);
				w[i] += 1 - t;
				w[(i + 1) % HSL_COUNT] += t;
				break;
			}
		}
	}

	static float Hash(unsigned x, unsigned y) {
		unsigned h = x * 374761393u + y * 668265263u;
		h = (h ^ (h >> 13)) * 1274126177u;
		h ^= h >> 16;
		return (h & 0xFFFF) / 65535.0f;
	}

	Image ApplyAdjust(const Image& src, const AdjustParams& p, int fullWidth, const Mask* mask) {
		if (src.Empty() || p.IsIdentity()) return src;
		const int W = src.W, H = src.H;
		const size_t N = (size_t)W * H;
		float scale = fullWidth > 0 ? (float)W / fullWidth : 1.0f;
		int diag = (int)std::sqrt((double)W * W + (double)H * H);
		std::vector<float> f(N * 3);
		for (size_t i = 0; i < N; i++) {
			uint32_t c = src.Px[i];
			f[i * 3] = ChR(c) / 255.0f; f[i * 3 + 1] = ChG(c) / 255.0f; f[i * 3 + 2] = ChB(c) / 255.0f;
		}
		auto radius = [&](float rel) { return std::max(1, (int)(rel * diag + 0.5f)); };

		// 1. Noise reduction: blend toward a blurred copy where the difference is small (edges stay)
		if (p.NoiseReduction > 0) {
			float s = p.NoiseReduction / 100;
			std::vector<float> b = f;
			BoxBlurChannels(b, W, H, 3, std::max(1, (int)(std::max(1.0f, 1 + 2 * s) * scale * 1.5f + 0.5f)), 2);
			float sigma = 0.02f + 0.12f * s;
			ParallelFor(H, [&](int y0, int y1) {
				for (size_t i = (size_t)y0 * W; i < (size_t)y1 * W; i++) {
					float d = (std::fabs(f[i * 3] - b[i * 3]) + std::fabs(f[i * 3 + 1] - b[i * 3 + 1]) + std::fabs(f[i * 3 + 2] - b[i * 3 + 2])) / 3;
					float w = std::exp(-d * d / (2 * sigma * sigma)) * std::min(1.0f, s * 1.3f);
					for (int c = 0; c < 3; c++) f[i * 3 + c] += (b[i * 3 + c] - f[i * 3 + c]) * w;
				}
			});
		}

		// 2. Dehaze (dark channel prior, blurred instead of eroded)
		if (p.Dehaze != 0) {
			float amount = p.Dehaze / 100;
			std::vector<float> dark(N);
			for (size_t i = 0; i < N; i++) dark[i] = std::min(f[i * 3], std::min(f[i * 3 + 1], f[i * 3 + 2]));
			std::vector<float> db = dark;
			BoxBlurChannels(db, W, H, 1, radius(0.015f), 2);
			// atmospheric light: mean color of the pixels with the haziest 0.2 %
			std::vector<float> sorted = db;
			size_t k = N - std::max<size_t>(1, N / 500);
			std::nth_element(sorted.begin(), sorted.begin() + k, sorted.end());
			float thr = sorted[k];
			double A[3] = { 0, 0, 0 }; size_t nA = 0;
			for (size_t i = 0; i < N; i++) if (db[i] >= thr) { for (int c = 0; c < 3; c++) A[c] += f[i * 3 + c]; nA++; }
			for (int c = 0; c < 3; c++) A[c] = nA ? std::max(0.3, A[c] / nA) : 1.0;
			float Am = (float)((A[0] + A[1] + A[2]) / 3);
			ParallelFor(H, [&](int y0, int y1) {
				for (size_t i = (size_t)y0 * W; i < (size_t)y1 * W; i++) {
					if (amount > 0) {
						float t = std::max(0.2f, 1 - 0.95f * amount * db[i] / Am);
						for (int c = 0; c < 3; c++) f[i * 3 + c] = Clamp01((f[i * 3 + c] - (float)A[c]) / t + (float)A[c]);
					} else {
						for (int c = 0; c < 3; c++) f[i * 3 + c] += ((float)A[c] - f[i * 3 + c]) * (-amount) * 0.45f;
					}
				}
			});
		}

		// 3. White balance, 4. tone (LUT)
		ToneLut* lut = new ToneLut();
		lut->Build(p);
		float T = p.Temperature / 100, M = p.Tint / 100;
		float wr = (1 + 0.22f * T) * (1 + 0.08f * M), wg = (1 - 0.18f * M), wb = (1 - 0.22f * T) * (1 + 0.08f * M);
		ParallelFor(H, [&](int y0, int y1) {
			for (size_t i = (size_t)y0 * W; i < (size_t)y1 * W; i++) {
				f[i * 3] = lut->Get(0, f[i * 3] * wr);
				f[i * 3 + 1] = lut->Get(1, f[i * 3 + 1] * wg);
				f[i * 3 + 2] = lut->Get(2, f[i * 3 + 2] * wb);
			}
		});
		delete lut;

		// 5. Shadows / highlights and 6. clarity: on the luminance, colors scaled with it
		if (p.Shadows != 0 || p.Highlights != 0 || p.Clarity != 0) {
			std::vector<float> L(N);
			for (size_t i = 0; i < N; i++) L[i] = Lum(&f[i * 3]);
			std::vector<float> Lb, Lc;
			if (p.Shadows != 0 || p.Highlights != 0) { Lb = L; BoxBlurChannels(Lb, W, H, 1, radius(0.02f), 3); }
			if (p.Clarity != 0) { Lc = L; BoxBlurChannels(Lc, W, H, 1, radius(0.008f), 3); }
			float sh = p.Shadows / 100, hi = p.Highlights / 100, cl = p.Clarity / 100;
			ParallelFor(H, [&](int y0, int y1) {
				for (size_t i = (size_t)y0 * W; i < (size_t)y1 * W; i++) {
					float l = L[i], nl = l;
					if (!Lb.empty()) {
						float ws = 1 - Smoothstep(0.0f, 0.6f, Lb[i]);
						float wh = Smoothstep(0.4f, 1.0f, Lb[i]);
						if (sh > 0) nl += sh * 0.38f * ws * ws * (1 - nl) * (0.3f + 0.7f * (1 - nl));
						else nl += sh * 0.5f * ws * ws * nl;
						if (hi < 0) nl += hi * 0.5f * wh * wh * nl;
						else nl += hi * 0.5f * wh * wh * (1 - nl);
					}
					if (!Lc.empty()) {
						float mid = 1 - (2 * l - 1) * (2 * l - 1);
						nl += cl * 1.2f * (l - Lc[i]) * mid;
					}
					nl = Clamp01(nl);
					// colors scale with the luminance, but at most 2.5 times: near black pixels would turn their noise
					// into strong colors, the rest of the change is added as gray
					float ratio = l > 1e-4f ? std::min(2.5f, nl / l) : 1.0f;
					float add = nl - l * ratio;
					for (int c = 0; c < 3; c++) f[i * 3 + c] = Clamp01(f[i * 3 + c] * ratio + add);
				}
			});
		}

		// 7. Color: saturation, vibrance, hue, HSL bands, color balance
		bool bHsl = p.Hue != 0;
		for (int i = 0; i < HSL_COUNT; i++) if (p.HslHue[i] || p.HslSat[i] || p.HslLum[i]) bHsl = true;
		bool bBal = false;
		for (int i = 0; i < 3; i++) if (p.BalShadows[i] || p.BalMidtones[i] || p.BalHighlights[i]) bBal = true;
		if (p.Saturation != 0 || p.Vibrance != 0 || bHsl || bBal) {
			ParallelFor(H, [&](int y0, int y1) {
				for (size_t i = (size_t)y0 * W; i < (size_t)y1 * W; i++) {
					float* px = &f[i * 3];
					if (bHsl) {
						float h, s, l;
						RgbToHsl(px[0], px[1], px[2], h, s, l);
						float w[HSL_COUNT];
						BandWeights(h, w);
						float dh = p.Hue, ds = 0, dl = 0;
						for (int b = 0; b < HSL_COUNT; b++) {
							dh += w[b] * p.HslHue[b] * 0.3f;
							ds += w[b] * p.HslSat[b] / 100;
							dl += w[b] * p.HslLum[b] / 100;
						}
						s = Clamp01(s * (1 + ds));
						l = Clamp01(l + dl * 0.35f * s * (dl > 0 ? (1 - l) : l) * 2);
						HslToRgb(h + dh, s, l, px[0], px[1], px[2]);
					}
					if (p.Saturation != 0 || p.Vibrance != 0) {
						float g = Lum(px);
						float mx = std::max(px[0], std::max(px[1], px[2])), mn = std::min(px[0], std::min(px[1], px[2]));
						float sat = mx - mn;
						float k = 1 + p.Saturation / 100;
						if (p.Vibrance > 0) k *= 1 + p.Vibrance / 100 * (1 - sat) * (1 - sat);
						else if (p.Vibrance < 0) k *= 1 + p.Vibrance / 100 * (1 - sat * 0.5f);
						for (int c = 0; c < 3; c++) px[c] = Clamp01(g + (px[c] - g) * k);
					}
					if (bBal) {
						float l = Lum(px);
						float wS = (1 - l) * (1 - l), wH = l * l, wM = std::max(0.0f, 1 - std::fabs(2 * l - 1));
						for (int c = 0; c < 3; c++) {
							float a = (p.BalShadows[c] * wS + p.BalMidtones[c] * wM + p.BalHighlights[c] * wH) / 100 * 0.15f;
							// component c: + on channel c, - half on the other two (cyan-red -> R, magenta-green -> G, yellow-blue -> B)
							for (int d = 0; d < 3; d++) px[d] = Clamp01(px[d] + (d == c ? a : -a * 0.5f));
						}
					}
				}
			});
		}

		// 8. Sharpening (unsharp mask) and 9. blur
		if (p.Sharpness > 0) {
			std::vector<float> b = f;
			int r = std::max(1, (int)(p.SharpRadius * scale + 0.5f));
			BoxBlurChannels(b, W, H, 3, r, 2);
			float a = p.Sharpness / 100 * 1.8f;
			ParallelFor(H, [&](int y0, int y1) {
				for (size_t i = (size_t)y0 * W * 3; i < (size_t)y1 * W * 3; i++) f[i] = Clamp01(f[i] + a * (f[i] - b[i]));
			});
		}
		if (p.Blur > 0) BoxBlurChannels(f, W, H, 3, std::max(1, (int)(p.Blur * 0.25f * scale + 0.5f)), 3);

		// 10. Effects
		if (p.Effect != EFFECT_NONE || p.Posterize >= 2 || p.Threshold > 0) {
			ParallelFor(H, [&](int y0, int y1) {
				for (size_t i = (size_t)y0 * W; i < (size_t)y1 * W; i++) {
					float* px = &f[i * 3];
					if (p.Effect == EFFECT_BW) { float l = Lum(px); px[0] = px[1] = px[2] = l; }
					else if (p.Effect == EFFECT_SEPIA) {
						float r = px[0], g = px[1], b = px[2];
						px[0] = Clamp01(0.393f * r + 0.769f * g + 0.189f * b);
						px[1] = Clamp01(0.349f * r + 0.686f * g + 0.168f * b);
						px[2] = Clamp01(0.272f * r + 0.534f * g + 0.131f * b);
					} else if (p.Effect == EFFECT_INVERT) { for (int c = 0; c < 3; c++) px[c] = 1 - px[c]; }
					if (p.Posterize >= 2) { float n = (float)(p.Posterize - 1); for (int c = 0; c < 3; c++) px[c] = std::round(px[c] * n) / n; }
					if (p.Threshold > 0) { float v = Lum(px) * 255 >= p.Threshold ? 1.0f : 0.0f; px[0] = px[1] = px[2] = v; }
				}
			});
		}

		// 11. Vignette and grain
		if (p.Vignette != 0 || p.Grain > 0) {
			float cx = W / 2.0f, cy = H / 2.0f, v = p.Vignette / 100, g = p.Grain / 100 * 0.14f;
			ParallelFor(H, [&](int y0, int y1) {
				for (int y = y0; y < y1; y++)
					for (int x = 0; x < W; x++) {
						float* px = &f[((size_t)y * W + x) * 3];
						if (v != 0) {
							float dx = (x - cx) / cx, dy = (y - cy) / cy;
							float d = std::sqrt(dx * dx + dy * dy) / 1.4142f;
							float w = Smoothstep(0.25f, 1.05f, d);
							for (int c = 0; c < 3; c++) px[c] = v < 0 ? px[c] * (1 + v * 0.85f * w) : px[c] + (1 - px[c]) * v * 0.85f * w;
						}
						if (g > 0) {
							unsigned fx = (unsigned)(x / scale), fy = (unsigned)(y / scale);
							float n = (Hash(fx, fy) + Hash(fx + 7919, fy + 104729) - 1.0f) * g;
							for (int c = 0; c < 3; c++) px[c] = Clamp01(px[c] + n);
						}
					}
			});
		}

		// back to 8 bit, opacity and mask
		Image out(W, H);
		float op = std::min(100.0f, std::max(0.0f, p.Opacity)) / 100;
		ParallelFor(H, [&](int y0, int y1) {
			for (size_t i = (size_t)y0 * W; i < (size_t)y1 * W; i++) {
				uint32_t s = src.Px[i];
				float t = op;
				if (mask) t *= mask->M[i] / 255.0f;
				int r = (int)(f[i * 3] * 255 + 0.5f), g = (int)(f[i * 3 + 1] * 255 + 0.5f), b = (int)(f[i * 3 + 2] * 255 + 0.5f);
				if (t < 1) {
					r = (int)(ChR(s) + (r - ChR(s)) * t + 0.5f);
					g = (int)(ChG(s) + (g - ChG(s)) * t + 0.5f);
					b = (int)(ChB(s) + (b - ChB(s)) * t + 0.5f);
				}
				out.Px[i] = MakePx(r, g, b, ChA(s));
			}
		});
		return out;
	}

	void Histogram(const Image& img, std::vector<unsigned> hist[4]) {
		for (int c = 0; c < 4; c++) hist[c].assign(256, 0);
		size_t step = std::max<size_t>(1, img.Px.size() / 2000000);
		for (size_t i = 0; i < img.Px.size(); i += step) {
			uint32_t c = img.Px[i];
			if (ChA(c) < 8) continue;
			hist[0][(int)(Luma(c) + 0.5f) > 255 ? 255 : (int)(Luma(c) + 0.5f)]++;
			hist[1][ChR(c)]++; hist[2][ChG(c)]++; hist[3][ChB(c)]++;
		}
	}

	void AutoAdjust(const Image& img, AdjustParams& p) {
		p = AdjustParams();
		if (img.Empty()) return;
		std::vector<unsigned> h[4];
		Histogram(img, h);
		unsigned long long total = 0;
		for (unsigned v : h[0]) total += v;
		if (total == 0) return;
		auto percentile = [&](double q) {
			unsigned long long acc = 0, target = (unsigned long long)(total * q);
			for (int i = 0; i < 256; i++) { acc += h[0][i]; if (acc >= target) return i; }
			return 255;
		};
		int lo = percentile(0.005), hi = percentile(0.995), med = percentile(0.5);
		if (hi - lo > 20) {
			p.LevelInBlack = (float)std::min(lo, 60);
			p.LevelInWhite = (float)std::max(hi, 195);
			float m = Clamp01((med - p.LevelInBlack) / (p.LevelInWhite - p.LevelInBlack));
			if (m > 0.05f && m < 0.95f) {
				// v^(1/gamma) = 0.5 for v = m  ->  gamma = log(m)/log(0.5), softened
				float g = std::pow(std::log(m) / std::log(0.5f), 0.6f);
				p.LevelGamma = std::min(1.6f, std::max(0.65f, g));
			}
		}
		// gray world white balance on the midtones, half strength
		double R = 0, G = 0, B = 0; size_t n = 0;
		size_t step = std::max<size_t>(1, img.Px.size() / 500000);
		for (size_t i = 0; i < img.Px.size(); i += step) {
			uint32_t c = img.Px[i];
			float l = Luma(c);
			if (l < 40 || l > 220) continue;
			R += ChR(c); G += ChG(c); B += ChB(c); n++;
		}
		if (n > 100) {
			R /= n; G /= n; B /= n;
			float T = (float)((B - R) / (0.22 * (B + R)));
			float Mt = (float)((G - (R + B) / 2) / (0.18 * G));
			p.Temperature = std::min(40.0f, std::max(-40.0f, T * 100 * 0.5f));
			p.Tint = std::min(30.0f, std::max(-30.0f, Mt * 100 * 0.5f));
		}
		p.Vibrance = 15;
		p.Contrast = 8;
	}
}
