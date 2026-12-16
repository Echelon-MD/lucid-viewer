// Lucid Viewer Studio: text analysis, font matching, erasing and drawing text (GDI+)
#include "StudioText.h"
#include <cstring>

namespace Studio {

	static uint32_t MedianColor(std::vector<uint32_t>& cols) {
		if (cols.empty()) return 0xFFFFFFFF;
		std::vector<int> r, g, b;
		for (uint32_t c : cols) { r.push_back(ChR(c)); g.push_back(ChG(c)); b.push_back(ChB(c)); }
		auto med = [](std::vector<int>& v) { std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; };
		return MakePx(med(r), med(g), med(b));
	}

	static float ColorDist(uint32_t a, uint32_t b) {
		float dr = (float)ChR(a) - ChR(b), dg = (float)ChG(a) - ChG(b), db = (float)ChB(a) - ChB(b);
		return std::sqrt(dr * dr + dg * dg + db * db);
	}

	TextAnalysis AnalyzeText(const Image& img, const RectI& rIn) {
		TextAnalysis a;
		RectI r = rIn.Intersect(RectI(0, 0, img.W, img.H));
		a.Rect = r;
		if (r.W < 3 || r.H < 3) return a;
		// background: the pixels along the border of the area
		std::vector<uint32_t> border;
		for (int x = r.X; x < r.Right(); x++) { border.push_back(img.At(x, r.Y)); border.push_back(img.At(x, r.Bottom() - 1)); }
		for (int y = r.Y; y < r.Bottom(); y++) { border.push_back(img.At(r.X, y)); border.push_back(img.At(r.Right() - 1, y)); }
		std::vector<uint32_t> tmp = border;
		a.BackColor = MedianColor(tmp);
		double spread = 0;
		for (uint32_t c : border) spread += ColorDist(c, a.BackColor);
		spread /= border.size();
		a.FlatBackground = spread < 6;
		// text color: the pixels farthest from the background
		std::vector<std::pair<float, uint32_t>> d;
		for (int y = r.Y; y < r.Bottom(); y++) for (int x = r.X; x < r.Right(); x++) d.push_back({ ColorDist(img.At(x, y), a.BackColor), img.At(x, y) });
		std::sort(d.begin(), d.end(), [](const std::pair<float, uint32_t>& p, const std::pair<float, uint32_t>& q) { return p.first > q.first; });
		float maxd = d.empty() ? 0 : d[0].first;
		if (maxd < 20) return a;
		std::vector<uint32_t> fg;
		for (auto& p : d) { if (p.first < maxd * 0.75f) break; fg.push_back(p.second); }
		a.TextColor = MedianColor(fg) | 0xFF000000;
		// coverage: projection on the line background -> text color
		float vx = (float)ChR(a.TextColor) - ChR(a.BackColor), vy = (float)ChG(a.TextColor) - ChG(a.BackColor), vz = (float)ChB(a.TextColor) - ChB(a.BackColor);
		float len2 = vx * vx + vy * vy + vz * vz;
		a.Ink = Mask(img.W, img.H);
		for (int y = r.Y; y < r.Bottom(); y++)
			for (int x = r.X; x < r.Right(); x++) {
				uint32_t c = img.At(x, y);
				float t = (((float)ChR(c) - ChR(a.BackColor)) * vx + ((float)ChG(c) - ChG(a.BackColor)) * vy + ((float)ChB(c) - ChB(a.BackColor)) * vz) / len2;
				// a flat background has no noise: everything clearly different is ink. Else only toward the text color.
				if (a.FlatBackground && t < 0.15f && ColorDist(c, a.BackColor) > 40) t = 1;
				if (t > 0.12f) a.Ink.At(x, y) = (uint8_t)(std::min(1.0f, t) * 255);
			}
		// bounds of the solid ink
		int x0 = img.W, y0 = img.H, x1 = -1, y1 = -1;
		for (int y = r.Y; y < r.Bottom(); y++) for (int x = r.X; x < r.Right(); x++) if (a.Ink.At(x, y) > 110) {
			x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
		}
		if (x1 >= 0) a.InkBounds = RectI(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
		return a;
	}

	static Gdiplus::FontFamily* MakeFamily(const std::wstring& name) {
		Gdiplus::FontFamily* f = new Gdiplus::FontFamily(name.c_str());
		if (f->GetLastStatus() != Gdiplus::Ok) { delete f; f = Gdiplus::FontFamily::GenericSansSerif()->Clone(); }
		return f;
	}

	static int GdiStyle(const TextStyle& s) {
		int st = Gdiplus::FontStyleRegular;
		if (s.Bold) st |= Gdiplus::FontStyleBold;
		if (s.Italic) st |= Gdiplus::FontStyleItalic;
		if (s.Underline) st |= Gdiplus::FontStyleUnderline;
		if (s.Strikeout) st |= Gdiplus::FontStyleStrikeout;
		return st;
	}

	// Renders text white on black (coverage) at the given em size; returns the ink box in the bitmap and the origin used
	struct Rendered { int W = 0, H = 0; std::vector<uint8_t> A; RectI Ink; float OriginX = 0, OriginY = 0; };

	static Rendered RenderCoverage(const std::wstring& text, const std::wstring& family, int style, float em) {
		Rendered out;
		Gdiplus::FontFamily* fam = MakeFamily(family);
		Gdiplus::Font font(fam, em, style, Gdiplus::UnitPixel);
		Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
		fmt.SetFormatFlags(fmt.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces | Gdiplus::StringFormatFlagsNoClip);
		Gdiplus::Bitmap probe(1, 1, PixelFormat32bppARGB);
		Gdiplus::Graphics gp(&probe);
		Gdiplus::RectF box;
		gp.MeasureString(text.c_str(), -1, &font, Gdiplus::PointF(0, 0), &fmt, &box);
		int pad = (int)(em * 0.6f) + 4;
		out.W = (int)box.Width + 2 * pad;
		out.H = (int)box.Height + 2 * pad;
		if (out.W <= 0 || out.H <= 0 || out.W > 20000) { delete fam; return out; }
		Gdiplus::Bitmap bmp(out.W, out.H, PixelFormat32bppARGB);
		{
			Gdiplus::Graphics g(&bmp);
			g.Clear(Gdiplus::Color(255, 0, 0, 0));
			g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
			Gdiplus::SolidBrush white(Gdiplus::Color(255, 255, 255, 255));
			g.DrawString(text.c_str(), -1, &font, Gdiplus::PointF((Gdiplus::REAL)pad, (Gdiplus::REAL)pad), &fmt, &white);
		}
		Image im = FromBitmap(bmp);
		out.A.resize((size_t)out.W * out.H);
		int x0 = out.W, y0 = out.H, x1 = -1, y1 = -1;
		for (int y = 0; y < out.H; y++)
			for (int x = 0; x < out.W; x++) {
				uint8_t v = ChG(im.Px[(size_t)y * out.W + x]);
				out.A[(size_t)y * out.W + x] = v;
				if (v > 110) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
			}
		if (x1 >= 0) out.Ink = RectI(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
		out.OriginX = (float)pad;
		out.OriginY = (float)pad;
		delete fam;
		return out;
	}

	std::vector<std::wstring> InstalledFonts() {
		EnsureGdiplus();
		std::vector<std::wstring> out;
		Gdiplus::InstalledFontCollection coll;
		int n = coll.GetFamilyCount();
		if (n <= 0) return out;
		std::vector<Gdiplus::FontFamily> fams(n);
		int found = 0;
		coll.GetFamilies(n, fams.data(), &found);
		for (int i = 0; i < found; i++) {
			wchar_t name[LF_FACESIZE];
			if (fams[i].GetFamilyName(name) == Gdiplus::Ok && name[0] != L'@') out.push_back(name);
		}
		std::sort(out.begin(), out.end());
		out.erase(std::unique(out.begin(), out.end()), out.end());
		return out;
	}

	std::vector<FontMatch> MatchFont(const TextAnalysis& a, const std::wstring& textIn, bool bAllFonts, int nResults) {
		std::vector<FontMatch> results;
		std::wstring text = Trim(textIn);
		if (!a.Valid() || text.empty()) return results;
		EnsureGdiplus();
		static const wchar_t* common[] = { L"Segoe UI", L"Segoe UI Semibold", L"Segoe UI Light", L"Arial", L"Calibri", L"Times New Roman",
			L"Verdana", L"Tahoma", L"Georgia", L"Cambria", L"Consolas", L"Courier New", L"Trebuchet MS", L"Comic Sans MS", L"Impact",
			L"Lucida Console", L"Lucida Sans Unicode", L"Franklin Gothic Medium", L"Garamond", L"Century Gothic", L"Candara", L"Corbel",
			L"Constantia", L"Bahnschrift", L"Arial Black", L"Palatino Linotype", L"Book Antiqua", L"Microsoft Sans Serif", L"Roboto",
			L"Open Sans", L"Lato", L"Montserrat", L"Inter", L"Noto Sans", L"Source Sans Pro", L"Helvetica", L"Ubuntu", L"Poppins",
			L"Liberation Sans", L"Liberation Serif", L"Liberation Mono", L"DejaVu Sans", L"DejaVu Serif", L"DejaVu Sans Mono", nullptr };
		std::vector<std::wstring> installed = InstalledFonts();
		std::vector<std::wstring> candidates;
		if (bAllFonts) candidates = installed;
		else for (int i = 0; common[i]; i++) if (std::binary_search(installed.begin(), installed.end(), std::wstring(common[i]))) candidates.push_back(common[i]);
		if (candidates.empty()) candidates = installed;

		// target: ink coverage inside its bounds
		const RectI& tb = a.InkBounds;
		std::vector<float> target((size_t)tb.W * tb.H);
		double tsum = 0;
		for (int y = 0; y < tb.H; y++) for (int x = 0; x < tb.W; x++) { float v = a.Ink.At(tb.X + x, tb.Y + y) / 255.0f; target[(size_t)y * tb.W + x] = v; tsum += v; }
		const float EM = 64;
		for (const std::wstring& fam : candidates) {
			Gdiplus::FontFamily ff(fam.c_str());
			if (ff.GetLastStatus() != Gdiplus::Ok) continue;
			const int styles[4] = { Gdiplus::FontStyleRegular, Gdiplus::FontStyleBold, Gdiplus::FontStyleItalic, Gdiplus::FontStyleBoldItalic };
			for (int st : styles) {
				if (!ff.IsStyleAvailable(st)) continue;
				Rendered r = RenderCoverage(text, fam, st, EM);
				if (r.Ink.Empty()) continue;
				float k = (float)tb.H / r.Ink.H;
				float widthRatio = r.Ink.W * k / tb.W;
				if (widthRatio < 0.5f || widthRatio > 2.0f) continue;
				// stretch the rendered ink onto the target box and compare the coverage
				double inter = 0, uni = 0;
				for (int y = 0; y < tb.H; y++) {
					float sy = (y + 0.5f) / tb.H * r.Ink.H - 0.5f + r.Ink.Y;
					int iy = std::min(std::max((int)std::floor(sy), 0), r.H - 2);
					float fy = std::min(1.0f, std::max(0.0f, sy - iy));
					for (int x = 0; x < tb.W; x++) {
						float sx = (x + 0.5f) / tb.W * r.Ink.W - 0.5f + r.Ink.X;
						int ix = std::min(std::max((int)std::floor(sx), 0), r.W - 2);
						float fx = std::min(1.0f, std::max(0.0f, sx - ix));
						auto A = [&](int xx, int yy) { return r.A[(size_t)yy * r.W + xx] / 255.0f; };
						float v = (A(ix, iy) * (1 - fx) + A(ix + 1, iy) * fx) * (1 - fy) + (A(ix, iy + 1) * (1 - fx) + A(ix + 1, iy + 1) * fx) * fy;
						float t = target[(size_t)y * tb.W + x];
						inter += std::min(v, t);
						uni += std::max(v, t);
					}
				}
				float sim = uni > 0 ? (float)(inter / uni) : 0;
				float score = sim * std::exp(-2.5f * std::fabs(std::log(widthRatio)));
				FontMatch m;
				m.Style.Font = fam;
				m.Style.SizePx = EM * k;
				m.Style.Bold = (st & Gdiplus::FontStyleBold) != 0;
				m.Style.Italic = (st & Gdiplus::FontStyleItalic) != 0;
				m.Style.Color = a.TextColor;
				m.Score = score;
				// the ink of the text starts (r.Ink.X - OriginX) * k after the origin
				m.OriginX = tb.X - (r.Ink.X - r.OriginX) * k;
				m.OriginY = tb.Y - (r.Ink.Y - r.OriginY) * k;
				results.push_back(m);
			}
		}
		std::sort(results.begin(), results.end(), [](const FontMatch& p, const FontMatch& q) { return p.Score > q.Score; });
		if ((int)results.size() > nResults) results.resize(nResults);
		return results;
	}

	void EraseText(Image& img, const TextAnalysis& a) {
		if (!a.Valid()) return;
		Mask m(img.W, img.H);
		for (int y = a.Rect.Y; y < a.Rect.Bottom(); y++)
			for (int x = a.Rect.X; x < a.Rect.Right(); x++) m.At(x, y) = a.Ink.At(x, y) > 25 ? 255 : 0;
		Dilate(m, std::max(1, a.InkBounds.H / 14));
		if (a.FlatBackground) FillMask(img, m, a.BackColor | 0xFF000000);
		else Inpaint(img, m);
	}

	static void Draw(Gdiplus::Graphics& g, const std::wstring& text, const TextStyle& s, float x, float y, Gdiplus::RectF& box) {
		Gdiplus::FontFamily* fam = MakeFamily(s.Font);
		Gdiplus::Font font(fam, std::max(1.0f, s.SizePx), GdiStyle(s), Gdiplus::UnitPixel);
		Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
		fmt.SetFormatFlags(fmt.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces | Gdiplus::StringFormatFlagsNoClip);
		g.MeasureString(text.c_str(), -1, &font, Gdiplus::PointF(x, y), &fmt, &box);
		g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
		g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
		auto col = [](uint32_t c) { return Gdiplus::Color(ChA(c), ChR(c), ChG(c), ChB(c)); };
		if (ChA(s.Background)) {
			float p = s.SizePx * 0.25f;
			Gdiplus::SolidBrush bg(col(s.Background));
			g.FillRectangle(&bg, box.X - p, box.Y - p * 0.5f, box.Width + 2 * p, box.Height + p);
		}
		if (s.Shadow) {
			Gdiplus::SolidBrush sh(Gdiplus::Color(110, 0, 0, 0));
			float o = std::max(1.0f, s.SizePx / 18);
			g.DrawString(text.c_str(), -1, &font, Gdiplus::PointF(x + o, y + o), &fmt, &sh);
		}
		if (ChA(s.Outline)) {
			Gdiplus::GraphicsPath path;
			path.AddString(text.c_str(), -1, fam, GdiStyle(s), std::max(1.0f, s.SizePx), Gdiplus::PointF(x, y), &fmt);
			Gdiplus::Pen pen(col(s.Outline), std::max(2.0f, s.SizePx / 12));
			pen.SetLineJoin(Gdiplus::LineJoinRound);
			g.DrawPath(&pen, &path);
			Gdiplus::SolidBrush fill(col(s.Color));
			g.FillPath(&fill, &path);
		} else {
			Gdiplus::SolidBrush brush(col(s.Color));
			g.DrawString(text.c_str(), -1, &font, Gdiplus::PointF(x, y), &fmt, &brush);
		}
		delete fam;
	}

	RectI DrawText(Image& img, const std::wstring& text, const TextStyle& style, float x, float y) {
		if (img.Empty() || text.empty()) return RectI();
		Gdiplus::Bitmap* bmp = ToBitmap(img);
		Gdiplus::RectF box;
		{
			Gdiplus::Graphics g(bmp);
			Draw(g, text, style, x, y, box);
		}
		img = FromBitmap(*bmp);
		delete bmp;
		return RectI((int)box.X, (int)box.Y, (int)std::ceil(box.Width), (int)std::ceil(box.Height));
	}

	RectI MeasureText(const std::wstring& text, const TextStyle& s) {
		EnsureGdiplus();
		Gdiplus::FontFamily* fam = MakeFamily(s.Font);
		Gdiplus::Font font(fam, std::max(1.0f, s.SizePx), GdiStyle(s), Gdiplus::UnitPixel);
		Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
		fmt.SetFormatFlags(fmt.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
		Gdiplus::Bitmap probe(1, 1, PixelFormat32bppARGB);
		Gdiplus::Graphics g(&probe);
		Gdiplus::RectF box;
		g.MeasureString(text.empty() ? L" " : text.c_str(), -1, &font, Gdiplus::PointF(0, 0), &fmt, &box);
		delete fam;
		return RectI(0, 0, (int)std::ceil(box.Width), (int)std::ceil(box.Height));
	}
}
