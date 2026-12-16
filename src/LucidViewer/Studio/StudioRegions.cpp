// Lucid Viewer Studio: finding photos, tables, diagrams and text blocks in an image (no Windows dependency)
//
// 1. The image is reduced to at most 1200 pixels. "Ink" is what differs from its blurred surroundings.
// 2. Photo areas: 12x12 tiles with many distinct colors, joined to nearly rectangular groups.
// 3. Straight lines: long thin horizontal and vertical runs. Groups of parallel horizontal lines with vertical lines
//    are tables with a grid, evenly spaced ones without vertical lines tables with row separators.
// 4. Everything else that is not flat background is closed with a wide kernel into blocks (paragraphs, diagrams).
//    A block with several long lines (boxes, connectors) is a diagram, otherwise text.
#include "StudioRegions.h"
#include <cstring>

namespace Studio {

	namespace {
		struct Line { int A, B, Pos, Thick; }; // horizontal: x A..B at y Pos; vertical: y A..B at x Pos

		struct Work {
			int W, H;
			std::vector<float> L;         // luminance 0..255
			std::vector<uint8_t> Ink;     // differs from surroundings
			std::vector<uint8_t> Flat;    // low local variance
			std::vector<uint32_t> Px;
		};

		void ComputeMaps(Work& w) {
			size_t n = (size_t)w.W * w.H;
			std::vector<float> lb = w.L;
			BoxBlurChannels(lb, w.W, w.H, 1, 6, 2);
			w.Ink.assign(n, 0);
			for (size_t i = 0; i < n; i++) w.Ink[i] = std::fabs(w.L[i] - lb[i]) > 14 ? 1 : 0;
			// local variance over 5x5 via box blurs of L and L^2
			std::vector<float> m = w.L, m2(n);
			for (size_t i = 0; i < n; i++) m2[i] = w.L[i] * w.L[i];
			BoxBlurChannels(m, w.W, w.H, 1, 2, 1);
			BoxBlurChannels(m2, w.W, w.H, 1, 2, 1);
			w.Flat.assign(n, 0);
			for (size_t i = 0; i < n; i++) w.Flat[i] = (m2[i] - m[i] * m[i]) < 6.0f ? 1 : 0;
		}

		// Thin straight runs. bHorizontal: rows, else columns.
		std::vector<Line> FindLines(const Work& w, bool bHorizontal, int minLen) {
			std::vector<Line> raw;
			int outer = bHorizontal ? w.H : w.W, inner = bHorizontal ? w.W : w.H;
			auto L = [&](int o, int i) { return bHorizontal ? w.L[(size_t)o * w.W + i] : w.L[(size_t)i * w.W + o]; };
			for (int o = 2; o < outer - 2; o++) {
				int start = -1, gap = 0, last = -1;
				for (int i = 0; i <= inner; i++) {
					bool on = false;
					if (i < inner) {
						float v = L(o, i);
						// differs from both sides two pixels away (a thin line), or from one side (an edge of a box)
						float d1 = std::fabs(v - L(o - 2, i)), d2 = std::fabs(v - L(o + 2, i));
						on = (d1 > 30 && d2 > 30) || ((d1 > 45 || d2 > 45) && std::fabs(L(o - 2, i) - L(o + 2, i)) > 40);
					}
					if (on) { if (start < 0) start = i; last = i; gap = 0; }
					else if (start >= 0 && ++gap > 2) {
						if (last - start + 1 >= minLen) raw.push_back({ start, last, o, 1 });
						start = -1; gap = 0;
					}
				}
			}
			// merge runs of neighbouring rows into one line
			std::sort(raw.begin(), raw.end(), [](const Line& a, const Line& b) { return a.Pos < b.Pos; });
			std::vector<Line> lines;
			std::vector<bool> used(raw.size(), false);
			for (size_t i = 0; i < raw.size(); i++) {
				if (used[i]) continue;
				Line l = raw[i];
				used[i] = true;
				int lastPos = l.Pos;
				for (size_t j = i + 1; j < raw.size() && raw[j].Pos <= lastPos + 3; j++) {
					if (used[j]) continue;
					int ov = std::min(l.B, raw[j].B) - std::max(l.A, raw[j].A);
					if (ov > 0.7 * std::min(l.B - l.A, raw[j].B - raw[j].A)) {
						used[j] = true;
						l.A = std::min(l.A, raw[j].A); l.B = std::max(l.B, raw[j].B);
						l.Thick += raw[j].Pos - lastPos; lastPos = raw[j].Pos;
					}
				}
				l.Pos = (l.Pos + lastPos) / 2;
				if (l.Thick <= 8) lines.push_back(l); // thicker is a filled area, not a line
			}
			return lines;
		}

		// Photo tiles: many distinct colors
		std::vector<RectI> FindPhotos(const Work& w, std::vector<uint8_t>& photoMask) {
			const int T = 12;
			int tw = (w.W + T - 1) / T, th = (w.H + T - 1) / T;
			std::vector<uint8_t> tile((size_t)tw * th, 0);
			std::vector<uint8_t> seen(32768);
			for (int ty = 0; ty < th; ty++)
				for (int tx = 0; tx < tw; tx++) {
					memset(seen.data(), 0, seen.size());
					int distinct = 0, nonflat = 0, smooth = 0, n = 0;
					for (int y = ty * T; y < std::min(w.H, ty * T + T); y++)
						for (int x = tx * T; x < std::min(w.W, tx * T + T); x++) {
							uint32_t c = w.Px[(size_t)y * w.W + x];
							int q = ((ChR(c) >> 3) << 10) | ((ChG(c) >> 3) << 5) | (ChB(c) >> 3);
							if (!seen[q]) { seen[q] = 1; distinct++; }
							if (!w.Flat[(size_t)y * w.W + x]) nonflat++;
							// small but not zero steps to the neighbours: gradients and texture of photos. Text and
							// UI have zero steps (flat areas) and large ones (edges), also with ClearType colors.
							if (x + 1 < w.W && y + 1 < w.H) {
								float l = w.L[(size_t)y * w.W + x];
								float d = std::max(std::fabs(l - w.L[(size_t)y * w.W + x + 1]), std::fabs(l - w.L[(size_t)(y + 1) * w.W + x]));
								if (d >= 1.5f && d <= 14) smooth++;
							}
							n++;
						}
					bool colorful = (distinct >= n * 0.3 && distinct >= 28) || (distinct >= 18 && nonflat > n * 0.85);
					tile[(size_t)ty * tw + tx] = colorful && smooth >= n * 0.3 ? 1 : 0;
				}
			// close single tile holes
			std::vector<uint8_t> t2 = tile;
			for (int ty = 1; ty < th - 1; ty++)
				for (int tx = 1; tx < tw - 1; tx++) {
					if (tile[(size_t)ty * tw + tx]) continue;
					int nb = tile[(size_t)(ty - 1) * tw + tx] + tile[(size_t)(ty + 1) * tw + tx] + tile[(size_t)ty * tw + tx - 1] + tile[(size_t)ty * tw + tx + 1];
					if (nb >= 3) t2[(size_t)ty * tw + tx] = 1;
				}
			tile.swap(t2);
			// components
			std::vector<int> label((size_t)tw * th, -1);
			std::vector<RectI> out;
			photoMask.assign((size_t)w.W * w.H, 0);
			std::vector<int> stack;
			for (int i = 0; i < tw * th; i++) {
				if (!tile[i] || label[i] >= 0) continue;
				int id = (int)out.size() + 1000;
				int x0 = tw, y0 = th, x1 = -1, y1 = -1, count = 0;
				stack.push_back(i); label[i] = id;
				while (!stack.empty()) {
					int k = stack.back(); stack.pop_back();
					int x = k % tw, y = k / tw;
					count++;
					x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
					const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
					for (int d = 0; d < 4; d++) {
						int nx = x + dx[d], ny = y + dy[d];
						if (nx < 0 || ny < 0 || nx >= tw || ny >= th) continue;
						int nk = ny * tw + nx;
						if (tile[nk] && label[nk] < 0) { label[nk] = id; stack.push_back(nk); }
					}
				}
				int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
				if (count >= 6 && bw >= 3 && bh >= 2 && count >= 0.55 * bw * bh) {
					RectI r(x0 * T, y0 * T, std::min(w.W, (x1 + 1) * T) - x0 * T, std::min(w.H, (y1 + 1) * T) - y0 * T);
					// tighten each side to where the content starts (the tile grid is coarse)
					auto rowBusy = [&](int y, int xa, int xb) {
						int c = 0;
						for (int x = xa; x < xb; x++) if (!w.Flat[(size_t)y * w.W + x] || w.Ink[(size_t)y * w.W + x]) c++;
						return c > (xb - xa) * 0.35;
					};
					auto colBusy = [&](int x, int ya, int yb) {
						int c = 0;
						for (int y = ya; y < yb; y++) if (!w.Flat[(size_t)y * w.W + x] || w.Ink[(size_t)y * w.W + x]) c++;
						return c > (yb - ya) * 0.35;
					};
					int top = r.Y, bottom = r.Bottom() - 1, left = r.X, right = r.Right() - 1;
					while (top > 0 && top > r.Y - T && rowBusy(top - 1, left, right + 1)) top--;
					while (top < bottom && !rowBusy(top, left, right + 1)) top++;
					while (bottom < w.H - 1 && bottom < r.Bottom() + T && rowBusy(bottom + 1, left, right + 1)) bottom++;
					while (bottom > top && !rowBusy(bottom, left, right + 1)) bottom--;
					while (left > 0 && left > r.X - T && colBusy(left - 1, top, bottom + 1)) left--;
					while (left < right && !colBusy(left, top, bottom + 1)) left++;
					while (right < w.W - 1 && right < r.Right() + T && colBusy(right + 1, top, bottom + 1)) right++;
					while (right > left && !colBusy(right, top, bottom + 1)) right--;
					r = RectI(left, top, right - left + 1, bottom - top + 1);
					if (r.W >= 24 && r.H >= 24) {
						out.push_back(r);
						for (int y = r.Y; y < r.Bottom(); y++) memset(&photoMask[(size_t)y * w.W + r.X], 1, r.W);
					}
				}
			}
			return out;
		}

		struct TableCand { RectI R; float Score; };

		// Rectangles framed by two horizontal and two vertical lines (or edges): pictures on a page, cards, boxes
		std::vector<RectI> FindFramedRects(const std::vector<Line>& hl, const std::vector<Line>& vl) {
			std::vector<RectI> out;
			for (size_t i = 0; i < hl.size(); i++)
				for (size_t j = 0; j < hl.size(); j++) {
					const Line& a = hl[i]; const Line& b = hl[j];
					if (b.Pos - a.Pos < 30) continue;
					if (std::abs(a.A - b.A) > 6 || std::abs(a.B - b.B) > 6) continue;
					bool left = false, right = false;
					for (const Line& v : vl) {
						if (v.A > a.Pos + 8 || v.B < b.Pos - 8) continue;
						if (std::abs(v.Pos - a.A) <= 6) left = true;
						if (std::abs(v.Pos - a.B) <= 6) right = true;
					}
					if (left && right) out.push_back(RectI(std::min(a.A, b.A), a.Pos, std::max(a.B, b.B) - std::min(a.A, b.A) + 1, b.Pos - a.Pos + 1));
				}
			return out;
		}

		// Solid rectangles that differ from the background colors (the colors that cover large parts of the image):
		// pictures and panels placed on a page without a frame
		std::vector<RectI> FindSolidRects(const Work& w) {
			size_t n = (size_t)w.W * w.H;
			std::vector<unsigned> hist(32768, 0);
			auto q = [](uint32_t c) { return ((ChR(c) >> 3) << 10) | ((ChG(c) >> 3) << 5) | (ChB(c) >> 3); };
			for (size_t i = 0; i < n; i++) hist[q(w.Px[i])]++;
			std::vector<uint8_t> isBg(32768, 0);
			for (int k = 0; k < 32768; k++) {
				if (hist[k] < n / 25) continue;
				int r = k >> 10, g = (k >> 5) & 31, b = k & 31;
				for (int dr = -1; dr <= 1; dr++) for (int dg = -1; dg <= 1; dg++) for (int db = -1; db <= 1; db++) {
					int rr = r + dr, gg = g + dg, bb = b + db;
					if (rr < 0 || gg < 0 || bb < 0 || rr > 31 || gg > 31 || bb > 31) continue;
					isBg[(rr << 10) | (gg << 5) | bb] = 1;
				}
			}
			std::vector<int> label(n, -1);
			std::vector<RectI> out;
			std::vector<int> stack;
			for (size_t i = 0; i < n; i++) {
				if (label[i] >= 0 || isBg[q(w.Px[i])]) continue;
				int x0 = w.W, y0 = w.H, x1 = -1, y1 = -1;
				long long count = 0;
				stack.push_back((int)i); label[i] = 1;
				while (!stack.empty()) {
					int k = stack.back(); stack.pop_back();
					int x = k % w.W, y = k / w.W;
					count++;
					x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
					const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
					for (int d = 0; d < 4; d++) {
						int nx = x + dx[d], ny = y + dy[d];
						if (nx < 0 || ny < 0 || nx >= w.W || ny >= w.H) continue;
						int nk = ny * w.W + nx;
						if (label[nk] < 0 && !isBg[q(w.Px[nk])]) { label[nk] = 1; stack.push_back(nk); }
					}
				}
				RectI r(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
				if (r.W >= 40 && r.H >= 40 && count >= 0.9 * r.Area() && r.Area() < (long long)n * 0.8) out.push_back(r);
			}
			return out;
		}

		int DistinctColors(const Work& w, const RectI& r) {
			std::vector<uint8_t> seen(32768, 0);
			int distinct = 0;
			for (int y = r.Y; y < r.Bottom(); y++)
				for (int x = r.X; x < r.Right(); x++) {
					uint32_t c = w.Px[(size_t)y * w.W + x];
					int q = ((ChR(c) >> 3) << 10) | ((ChG(c) >> 3) << 5) | (ChB(c) >> 3);
					if (!seen[q]) { seen[q] = 1; distinct++; }
				}
			return distinct;
		}

		std::vector<TableCand> FindTables(const Work& w, const std::vector<Line>& hl, const std::vector<Line>& vl) {
			std::vector<TableCand> out;
			std::vector<Line> h = hl;
			std::sort(h.begin(), h.end(), [](const Line& a, const Line& b) { return a.Pos < b.Pos; });
			std::vector<bool> used(h.size(), false);
			int maxGap = std::max(60, w.H / 8);
			for (size_t i = 0; i < h.size(); i++) {
				if (used[i]) continue;
				std::vector<Line> group = { h[i] };
				used[i] = true;
				for (size_t j = i + 1; j < h.size(); j++) {
					if (used[j]) continue;
					const Line& last = group.back();
					if (h[j].Pos - last.Pos > maxGap) break;
					int ov = std::min(group[0].B, h[j].B) - std::max(group[0].A, h[j].A);
					int len = std::min(group[0].B - group[0].A, h[j].B - h[j].A);
					if (ov > 0.8 * len && std::abs((h[j].B - h[j].A) - (group[0].B - group[0].A)) < 0.25 * (group[0].B - group[0].A) + 8) {
						// a much larger gap than between the rows so far: the next table starts
						if (group.size() >= 2) {
							std::vector<int> g;
							for (size_t k = 1; k < group.size(); k++) g.push_back(group[k].Pos - group[k - 1].Pos);
							std::sort(g.begin(), g.end());
							if (h[j].Pos - last.Pos > 2.2 * g[g.size() / 2] + 4) break;
						}
						if (h[j].Pos - last.Pos >= 8) group.push_back(h[j]);
						used[j] = true;
					}
				}
				if (group.size() < 3) continue;
				int x0 = group[0].A, x1 = group[0].B;
				for (const Line& l : group) { x0 = std::min(x0, l.A); x1 = std::max(x1, l.B); }
				int y0 = group.front().Pos, y1 = group.back().Pos;
				int vcount = 0;
				for (const Line& v : vl) {
					if (v.Pos < x0 - 4 || v.Pos > x1 + 4) continue;
					int ov = std::min(v.B, y1) - std::max(v.A, y0);
					if (ov > 0.5 * (y1 - y0)) vcount++;
				}
				std::vector<int> gaps;
				for (size_t k = 1; k < group.size(); k++) gaps.push_back(group[k].Pos - group[k - 1].Pos);
				std::vector<int> sg = gaps;
				std::sort(sg.begin(), sg.end());
				int med = sg[sg.size() / 2];
				double var = 0;
				for (int g : gaps) var += (g - med) * (g - med);
				double cv = std::sqrt(var / gaps.size()) / std::max(1, med);
				// short vertical edges at both ends of the lines: stacked boxes of a diagram, not table rows
				int edges = 0;
				for (const Line& v : vl) {
					if (std::abs(v.Pos - x0) > 5 && std::abs(v.Pos - x1) > 5) continue;
					if (std::min(v.B, y1) - std::max(v.A, y0) > 0) edges++;
				}
				float score = 0;
				if (vcount >= 2) score = 0.9f;
				else if (group.size() >= 3 && cv < 0.45 && med < w.H / 6 && edges < 2) score = 0.6f;
				if (score <= 0) continue;
				// rows without a line above them (header of a table with separators below each row)
				if (vcount < 2) {
					int top = std::max(0, y0 - med);
					int ink = 0;
					for (int y = top; y < y0 - 2; y++) for (int x = x0; x <= x1; x++) ink += w.Ink[(size_t)y * w.W + x];
					if (ink > (x1 - x0) * 0.3) y0 = top;
				}
				out.push_back({ RectI(x0, y0, x1 - x0 + 1, y1 - y0 + 2), score });
			}
			return out;
		}
	}

	std::vector<Region> FindRegions(const Image& img) {
		std::vector<Region> result;
		if (img.Empty() || img.W < 16 || img.H < 16) return result;
		double s = std::min(1.0, 1200.0 / std::max(img.W, img.H));
		Image small = s < 1 ? Scale(img, std::max(1, (int)(img.W * s)), std::max(1, (int)(img.H * s))) : img;
		Work w;
		w.W = small.W; w.H = small.H;
		w.Px = small.Px;
		size_t n = (size_t)w.W * w.H;
		w.L.resize(n);
		for (size_t i = 0; i < n; i++) {
			uint32_t c = w.Px[i];
			// transparent pixels count as white background
			float a = ChA(c) / 255.0f;
			w.L[i] = Luma(c) * a + 255 * (1 - a);
		}
		ComputeMaps(w);

		std::vector<uint8_t> photoMask;
		std::vector<RectI> photos = FindPhotos(w, photoMask);
		std::vector<Line> hl = FindLines(w, true, std::max(40, w.W / 14));
		std::vector<Line> vl = FindLines(w, false, std::max(20, w.H / 25));
		// lines inside photos are part of the photo
		auto inPhoto = [&](int x, int y) { return photoMask[(size_t)std::min(w.H - 1, std::max(0, y)) * w.W + std::min(w.W - 1, std::max(0, x))] != 0; };
		hl.erase(std::remove_if(hl.begin(), hl.end(), [&](const Line& l) { return inPhoto((l.A + l.B) / 2, l.Pos); }), hl.end());
		vl.erase(std::remove_if(vl.begin(), vl.end(), [&](const Line& l) { return inPhoto(l.Pos, (l.A + l.B) / 2); }), vl.end());
		std::vector<TableCand> tables = FindTables(w, hl, vl);
		// framed pictures and solid pictures: a rectangle with many colors (dark or calm photos have few photo tiles)
		std::vector<RectI> pictureCands = FindFramedRects(hl, vl);
		for (const RectI& r : FindSolidRects(w)) pictureCands.push_back(r.Inflate(3).Intersect(RectI(0, 0, w.W, w.H)));
		for (const RectI& fr : pictureCands) {
			RectI in = fr.Inflate(-3);
			if (in.W < 60 || in.H < 60) continue;
			bool inTable = false;
			for (const TableCand& t : tables) if (t.R.Intersect(fr).Area() > 0.5 * fr.Area()) inTable = true;
			if (inTable || DistinctColors(w, in) < 250) continue;
			bool known = false;
			for (const RectI& p : photos) if (p.Intersect(fr).Area() > 0.9 * fr.Area()) known = true;
			if (known) continue;
			photos.erase(std::remove_if(photos.begin(), photos.end(), [&](const RectI& p) { return p.Intersect(fr).Area() > 0.6 * p.Area(); }), photos.end());
			photos.push_back(fr);
			for (int y = fr.Y; y < fr.Bottom(); y++) memset(&photoMask[(size_t)y * w.W + fr.X], 1, fr.W);
		}

		std::vector<Region> found;
		for (const RectI& r : photos) found.push_back({ r, REGION_PHOTO, 0.8f });
		for (const TableCand& t : tables) found.push_back({ t.R, REGION_TABLE, t.Score });

		// content blocks
		std::vector<uint8_t> content(n, 0);
		for (size_t i = 0; i < n; i++) content[i] = (w.Ink[i] || !w.Flat[i]) ? 1 : 0;
		std::vector<uint8_t> taken(n, 0);
		for (const Region& r : found) {
			// a little larger: the frame and antialiased border belong to the photo or table
			RectI t = r.Rect.Inflate(3).Intersect(RectI(0, 0, w.W, w.H));
			for (int y = t.Y; y < t.Bottom(); y++) memset(&taken[(size_t)y * w.W + t.X], 1, t.W);
		}
		int kx = std::max(6, w.W / 90), ky = std::max(5, w.H / 110);
		// dilate the content (separable, rectangle kernel) to join letters, words and lines
		std::vector<uint8_t> dil(n, 0), tmp(n, 0);
		for (int y = 0; y < w.H; y++) {
			int cnt = 0;
			const uint8_t* src = &content[(size_t)y * w.W];
			const uint8_t* tk = &taken[(size_t)y * w.W];
			auto v = [&](int x) { return (x >= 0 && x < w.W && src[x] && !tk[x]) ? 1 : 0; };
			for (int x = -kx; x <= kx; x++) cnt += v(x);
			for (int x = 0; x < w.W; x++) {
				tmp[(size_t)y * w.W + x] = cnt > 0;
				cnt += v(x + kx + 1) - v(x - kx);
			}
		}
		for (int x = 0; x < w.W; x++) {
			int cnt = 0;
			auto v = [&](int y) { return (y >= 0 && y < w.H && tmp[(size_t)y * w.W + x]) ? 1 : 0; };
			for (int y = -ky; y <= ky; y++) cnt += v(y);
			for (int y = 0; y < w.H; y++) {
				dil[(size_t)y * w.W + x] = cnt > 0 && !taken[(size_t)y * w.W + x];
				cnt += v(y + ky + 1) - v(y - ky);
			}
		}
		std::vector<int> label(n, -1);
		std::vector<RectI> blocks;
		std::vector<int> stack;
		for (size_t i = 0; i < n; i++) {
			if (!dil[i] || label[i] >= 0) continue;
			int id = (int)blocks.size();
			blocks.push_back(RectI());
			stack.push_back((int)i); label[i] = id;
			while (!stack.empty()) {
				int k = stack.back(); stack.pop_back();
				int x = k % w.W, y = k / w.W;
				for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
					int nx = x + dx, ny = y + dy;
					if (nx < 0 || ny < 0 || nx >= w.W || ny >= w.H) continue;
					int nk = ny * w.W + nx;
					if (dil[nk] && label[nk] < 0) { label[nk] = id; stack.push_back(nk); }
				}
			}
		}
		// real extent: the content pixels of each component
		std::vector<int> x0(blocks.size(), w.W), y0(blocks.size(), w.H), x1(blocks.size(), -1), y1(blocks.size(), -1);
		for (int y = 0; y < w.H; y++)
			for (int x = 0; x < w.W; x++) {
				size_t i = (size_t)y * w.W + x;
				if (!content[i] || taken[i] || label[i] < 0) continue;
				int id = label[i];
				x0[id] = std::min(x0[id], x); x1[id] = std::max(x1[id], x);
				y0[id] = std::min(y0[id], y); y1[id] = std::max(y1[id], y);
			}
		long long minArea = (long long)n / 2500;
		for (size_t b = 0; b < blocks.size(); b++) {
			if (x1[b] < 0) continue;
			RectI r(x0[b], y0[b], x1[b] - x0[b] + 1, y1[b] - y0[b] + 1);
			if (r.W < 12 || r.H < 8 || r.Area() < minArea) continue;
			// the whole image as one block says nothing
			if (r.W > w.W * 0.97 && r.H > w.H * 0.97) continue;
			int nLines = 0, longest = 0;
			auto free = [&](int x, int y) { return !taken[(size_t)std::min(w.H - 1, std::max(0, y)) * w.W + std::min(w.W - 1, std::max(0, x))]; };
			for (const Line& l : hl) if (r.Inflate(2).Contains((l.A + l.B) / 2, l.Pos) && free((l.A + l.B) / 2, l.Pos)) { nLines++; longest = std::max(longest, l.B - l.A); }
			for (const Line& l : vl) if (r.Inflate(2).Contains(l.Pos, (l.A + l.B) / 2) && free(l.Pos, (l.A + l.B) / 2)) { nLines++; longest = std::max(longest, l.B - l.A); }
			ERegionKind kind = REGION_TEXT;
			float score = 0.6f;
			if (nLines >= 4 || (nLines >= 2 && longest > std::min(r.W, r.H) * 0.4)) { kind = REGION_DIAGRAM; score = std::min(0.9f, 0.5f + nLines * 0.05f); }
			found.push_back({ r, kind, score });
		}

		// small blocks next to a diagram (connectors, arrow heads, labels) belong to it
		for (bool changed = true; changed;) {
			changed = false;
			for (size_t d = 0; d < found.size() && !changed; d++) {
				if (found[d].Kind != REGION_DIAGRAM) continue;
				for (size_t k = 0; k < found.size(); k++) {
					if (k == d || found[k].Kind != REGION_TEXT) continue;
					if (found[k].Rect.Area() > found[d].Rect.Area() / 3) continue;
					if (found[k].Rect.Inflate(kx).Intersect(found[d].Rect.Inflate(kx)).Empty()) continue;
					found[d].Rect = found[d].Rect.Union(found[k].Rect);
					found.erase(found.begin() + k);
					changed = true;
					break;
				}
			}
		}

		// drop duplicates: a block almost covered by a region of the same or a more specific kind
		std::sort(found.begin(), found.end(), [](const Region& a, const Region& b) { return a.Rect.Area() > b.Rect.Area(); });
		// of two nearly equal regions the more specific kind stays (photo, table before diagram before text)
		auto priority = [](ERegionKind k) { return k == REGION_PHOTO || k == REGION_TABLE ? 2 : k == REGION_DIAGRAM ? 1 : 0; };
		std::vector<Region> kept;
		for (const Region& r : found) {
			bool dup = false;
			for (Region& k : kept) {
				long long inter = r.Rect.Intersect(k.Rect).Area();
				if (inter > 0.85 * r.Rect.Area() && inter > 0.85 * k.Rect.Area()) {
					if (priority(r.Kind) > priority(k.Kind)) k = r;
					dup = true;
					break;
				}
			}
			if (!dup) kept.push_back(r);
		}
		for (Region& r : kept) {
			RectI q = r.Rect;
			int X = (int)std::floor(q.X / s), Y = (int)std::floor(q.Y / s);
			int R = (int)std::ceil(q.Right() / s), B = (int)std::ceil(q.Bottom() / s);
			r.Rect = RectI(X, Y, R - X, B - Y).Intersect(RectI(0, 0, img.W, img.H));
			result.push_back(r);
		}
		return result;
	}

	int RegionAt(const std::vector<Region>& regions, int x, int y) {
		int best = -1;
		long long bestArea = 0;
		for (int i = 0; i < (int)regions.size(); i++) {
			if (!regions[i].Rect.Contains(x, y)) continue;
			if (best < 0 || regions[i].Rect.Area() < bestArea) { best = i; bestArea = regions[i].Rect.Area(); }
		}
		return best;
	}

	const wchar_t* RegionKindName(ERegionKind kind) {
		switch (kind) {
			case REGION_PHOTO: return L"Foto\u011fraf";
			case REGION_TABLE: return L"Tablo";
			case REGION_DIAGRAM: return L"\u015eema";
			default: return L"Yaz\u0131";
		}
	}
}
