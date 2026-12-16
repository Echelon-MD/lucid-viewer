#include "StudioWarp.h"
#include <cmath>
#include <algorithm>

namespace Studio {

	static const float PI_F = 3.14159265358979f;

	static bool Finite(float v) { return v == v && v > -1e30f && v < 1e30f; }

	// bilinear sample at a point in pixel coordinates (pixel i covers [i, i + 1)), premultiplied so that edges
	// against transparent areas do not get dark fringes; outside the image: transparent
	static uint32_t Sample(const Image& src, float sx, float sy) {
		if (!Finite(sx) || !Finite(sy)) return 0;
		float fx = sx - 0.5f, fy = sy - 0.5f;
		if (fx < -1 || fy < -1 || fx > src.W || fy > src.H) return 0;
		int x0 = (int)std::floor(fx), y0 = (int)std::floor(fy);
		float tx = fx - x0, ty = fy - y0;
		float acc[4] = { 0, 0, 0, 0 };
		for (int k = 0; k < 4; k++) {
			int x = x0 + (k & 1), y = y0 + (k >> 1);
			float w = ((k & 1) ? tx : 1 - tx) * ((k >> 1) ? ty : 1 - ty);
			if (w <= 0 || x < 0 || y < 0 || x >= src.W || y >= src.H) continue;
			uint32_t c = src.Px[(size_t)y * src.W + x];
			float a = ChA(c) * w;
			acc[0] += ChB(c) * a; acc[1] += ChG(c) * a; acc[2] += ChR(c) * a; acc[3] += a;
		}
		if (acc[3] <= 0.01f) return 0;
		auto ch = [](float v) { return (uint32_t)std::min(255.0f, std::max(0.0f, v + 0.5f)); };
		uint32_t a = ch(acc[3]);
		return (a << 24) | (ch(acc[2] / acc[3]) << 16) | (ch(acc[1] / acc[3]) << 8) | ch(acc[0] / acc[3]);
	}

	Image ApplyWarp(const Image& src, const WarpParams& p) {
		if (src.Empty() || p.IsIdentity()) return src;
		Image out(src.W, src.H, 0);
		const float hw = src.W / 2.0f, hh = src.H / 2.0f;
		const float s = std::max(0.1f, p.Scale / 100.0f);
		const float a = -p.Angle * PI_F / 180.0f, ca = std::cos(a), sa = std::sin(a);
		const float kv = std::max(-1.0f, std::min(1.0f, p.Vertical / 100.0f)) * 0.5f;
		const float kh = std::max(-1.0f, std::min(1.0f, p.Horizontal / 100.0f)) * 0.5f;
		const float shx = std::max(-1.0f, std::min(1.0f, p.ShearX / 100.0f)) * 0.5f;
		const float shy = std::max(-1.0f, std::min(1.0f, p.ShearY / 100.0f)) * 0.5f;
		const float bx = std::max(-1.0f, std::min(1.0f, p.BendX / 100.0f)) * 0.25f;
		const float by = std::max(-1.0f, std::min(1.0f, p.BendY / 100.0f)) * 0.25f;
		ParallelFor(src.H, [&](int y0, int y1) {
			for (int py = y0; py < y1; py++) {
				uint32_t* row = &out.Px[(size_t)py * out.W];
				for (int px = 0; px < src.W; px++) {
					// from the output pixel back to the source (the inverse of each step, last step first)
					float x = (px + 0.5f - hw) / s, y = (py + 0.5f - hh) / s;
					float rx = x * ca - y * sa, ry = x * sa + y * ca;
					x = rx; y = ry;
					float nx = x / hw, ny = y / hh;
					float dv = 1.0f - kv * ny, dh = 1.0f + kh * nx;
					if (dv < 0.05f || dh < 0.05f) { row[px] = 0; continue; }
					x /= dv; y /= dh;
					x += shx * y; y += shy * x;
					nx = x / hw; ny = y / hh;
					y += bx * hh * (1.0f - nx * nx);
					x -= by * hw * (1.0f - ny * ny);
					row[px] = Sample(src, x + hw, y + hh);
				}
			}
		});
		return out;
	}

	std::vector<PointF2> DefaultPolygon(int w, int h, int n) {
		n = std::max(3, std::min(64, n));
		std::vector<PointF2> pts;
		if (w <= 0 || h <= 0) return pts;
		float ix = w * 0.04f, iy = h * 0.04f;
		if (n == 4) {
			pts = { { ix, iy }, { w - ix, iy }, { w - ix, h - iy }, { ix, h - iy } };
			return pts;
		}
		float cx = w / 2.0f, cy = h / 2.0f, rx = w / 2.0f - ix, ry = h / 2.0f - iy;
		for (int i = 0; i < n; i++) {
			float t = -PI_F / 2 + 2 * PI_F * i / n;
			pts.push_back({ cx + rx * std::cos(t), cy + ry * std::sin(t) });
		}
		return pts;
	}

	Image PolygonCrop(const Image& src, const std::vector<PointF2>& points, uint32_t fill) {
		if (src.Empty() || points.size() < 3) return Image();
		std::vector<PointF2> pts;
		float minX = 1e30f, minY = 1e30f, maxX = -1e30f, maxY = -1e30f;
		for (const PointF2& q : points) {
			float x = Finite(q.first) ? std::max(0.0f, std::min((float)src.W, q.first)) : 0.0f;
			float y = Finite(q.second) ? std::max(0.0f, std::min((float)src.H, q.second)) : 0.0f;
			pts.push_back({ x, y });
			minX = std::min(minX, x); minY = std::min(minY, y); maxX = std::max(maxX, x); maxY = std::max(maxY, y);
		}
		RectI box((int)std::floor(minX), (int)std::floor(minY), (int)std::ceil(maxX) - (int)std::floor(minX), (int)std::ceil(maxY) - (int)std::floor(minY));
		box = box.Intersect(RectI(0, 0, src.W, src.H));
		if (box.Empty()) return Image();
		Mask m = PolygonMask(src.W, src.H, pts);
		Image out(box.W, box.H, 0);
		uint8_t fa = ChA(fill), fr = ChR(fill), fg = ChG(fill), fb = ChB(fill);
		for (int y = 0; y < box.H; y++)
			for (int x = 0; x < box.W; x++) {
				uint32_t c = src.Px[(size_t)(box.Y + y) * src.W + box.X + x];
				int cov = m.At(box.X + x, box.Y + y);
				int a = ChA(c) * cov / 255;
				uint32_t& d = out.Px[(size_t)y * box.W + x];
				if (fa == 0) {
					d = (c & 0x00FFFFFF) | ((uint32_t)a << 24);
				} else {
					// over an opaque fill color
					auto mix = [a](int v, int f) { return (v * a + f * (255 - a) + 127) / 255; };
					d = MakePx(mix(ChR(c), fr), mix(ChG(c), fg), mix(ChB(c), fb));
				}
			}
		return out;
	}

	Image PerspectiveCrop(const Image& src, const PointF2 quad[4], int outW, int outH) {
		if (src.Empty()) return Image();
		for (int i = 0; i < 4; i++) if (!Finite(quad[i].first) || !Finite(quad[i].second)) return Image();
		double x0 = quad[0].first, y0 = quad[0].second, x1 = quad[1].first, y1 = quad[1].second;
		double x2 = quad[2].first, y2 = quad[2].second, x3 = quad[3].first, y3 = quad[3].second;
		auto len = [](double ax, double ay, double bx, double by) { return std::sqrt((ax - bx) * (ax - bx) + (ay - by) * (ay - by)); };
		// a quadrilateral without area (corners on one point or one line) gives no image
		double area = 0.5 * std::fabs((x0 * y1 - x1 * y0) + (x1 * y2 - x2 * y1) + (x2 * y3 - x3 * y2) + (x3 * y0 - x0 * y3));
		if (area < 1.0) return Image();
		int limit = std::min(16384, 2 * std::max(src.W, src.H));
		if (outW <= 0) outW = (int)std::lround(std::max(len(x0, y0, x1, y1), len(x3, y3, x2, y2)));
		if (outH <= 0) outH = (int)std::lround(std::max(len(x0, y0, x3, y3), len(x1, y1, x2, y2)));
		outW = std::max(1, std::min(limit, outW));
		outH = std::max(1, std::min(limit, outH));
		// unit square to quadrilateral (Heckbert): X = (a u + b v + c) / (g u + h v + 1), Y = (d u + e v + f) / (...)
		double a, b, c, d, e, f, g, h;
		double sx = x0 - x1 + x2 - x3, sy = y0 - y1 + y2 - y3;
		if (std::fabs(sx) < 1e-9 && std::fabs(sy) < 1e-9) {
			a = x1 - x0; b = x2 - x1; c = x0; d = y1 - y0; e = y2 - y1; f = y0; g = 0; h = 0;
		} else {
			double dx1 = x1 - x2, dx2 = x3 - x2, dy1 = y1 - y2, dy2 = y3 - y2;
			double den = dx1 * dy2 - dx2 * dy1;
			if (std::fabs(den) < 1e-12) return Image();   // three corners on one line
			g = (sx * dy2 - dx2 * sy) / den;
			h = (dx1 * sy - sx * dy1) / den;
			a = x1 - x0 + g * x1; b = x3 - x0 + h * x3; c = x0;
			d = y1 - y0 + g * y1; e = y3 - y0 + h * y3; f = y0;
		}
		Image out(outW, outH, 0);
		ParallelFor(outH, [&](int r0, int r1) {
			for (int py = r0; py < r1; py++) {
				double v = (py + 0.5) / outH;
				for (int px = 0; px < outW; px++) {
					double u = (px + 0.5) / outW;
					double w = g * u + h * v + 1;
					uint32_t col = 0;
					if (w > 1e-9) col = Sample(src, (float)((a * u + b * v + c) / w), (float)((d * u + e * v + f) / w));
					out.Px[(size_t)py * outW + px] = col;
				}
			}
		});
		return out;
	}
}
