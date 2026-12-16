// Lucid Viewer Studio: free collage
//
// Photos are placed anywhere on a canvas, without a grid: moved, scaled, rotated, layered, with optional border,
// rounded corners and shadow. "Scatter" lays them out loosely with small rotations, "Grid" in rows.
#include "StudioWin.h"
#include "Studio.h"
#include "StudioUi.h"
#include <memory>
#include <random>
#include <cwchar>

namespace Studio {

	const Host& GetHost();
	void RunEditorWithImage(HWND hOwner, const Image& img, const std::wstring& title);

	namespace {
		struct Item {
			Image Img;
			std::shared_ptr<Gdiplus::Bitmap> Bmp;
			float Cx = 0, Cy = 0;      // center on the canvas
			float W = 100, H = 100;    // size on the canvas
			float Angle = 0;           // degrees
			float Opacity = 100;
			float Border = 0;          // px
			uint32_t BorderColor = 0xFFFFFFFF;
			float Radius = 0;          // corner radius px
			bool Shadow = false;
			bool FlipH = false;

			void Local(float px, float py, float& lx, float& ly) const {
				float a = -Angle * 3.14159265f / 180, dx = px - Cx, dy = py - Cy;
				lx = dx * std::cos(a) - dy * std::sin(a);
				ly = dx * std::sin(a) + dy * std::cos(a);
			}
			void World(float lx, float ly, float& px, float& py) const {
				float a = Angle * 3.14159265f / 180;
				px = Cx + lx * std::cos(a) - ly * std::sin(a);
				py = Cy + lx * std::sin(a) + ly * std::cos(a);
			}
			bool Hit(float px, float py) const {
				float lx, ly;
				Local(px, py, lx, ly);
				return std::fabs(lx) <= W / 2 + Border && std::fabs(ly) <= H / 2 + Border;
			}
		};

		enum EDrag { D_NONE, D_MOVE, D_SCALE, D_ROTATE, D_PAN };
	}

	class Collage {
	public:
		HWND m_hWnd = NULL;
		Ui m_ui;
		bool m_bClosed = false;
		std::vector<Item> m_items;
		std::vector<std::vector<Item>> m_undo;
		int m_sel = -1;
		int m_canvasW = 1920, m_canvasH = 1080;
		uint32_t m_bg = 0xFFFFFFFF;
		bool m_transparent = false;
		bool m_dirty = false;
		float m_gap = 24;

		RECT m_view = {}, m_panelRect = {}, m_toolbar = {}, m_status = {};
		float m_zoom = 0.5f, m_panX = 0, m_panY = 0;
		bool m_fit = true;
		EDrag m_drag = D_NONE;
		int m_dragCorner = 0;
		float m_downX = 0, m_downY = 0;    // canvas coordinates
		POINT m_downScreen = {};
		Item m_dragStartItem;
		float m_panStartX = 0, m_panStartY = 0;
		bool m_spaceDown = false;
		std::wstring m_statusText;
		Gdiplus::Bitmap* m_back = nullptr;
		struct Btn { RECT R; int Id; std::wstring Text; };
		std::vector<Btn> m_buttons;
		int m_pressed = -1;
		std::mt19937 m_rng{ 12345 };

		~Collage() { delete m_back; }

		int S(int v) const { return Dpi(m_hWnd, v); }

		void PushUndo() {
			m_undo.push_back(m_items);
			if (m_undo.size() > 50) m_undo.erase(m_undo.begin());
			m_dirty = true;
		}
		void Undo() {
			if (m_undo.empty()) return;
			m_items = m_undo.back();
			m_undo.pop_back();
			if (m_sel >= (int)m_items.size()) m_sel = -1;
			Invalidate();
		}
		void Invalidate() { InvalidateRect(m_hWnd, NULL, FALSE); }
		void Status(const std::wstring& s) { m_statusText = s; Invalidate(); }

		void Layout() {
			RECT rc;
			GetClientRect(m_hWnd, &rc);
			int tb = S(46), sb = S(24), pw = S(310);
			m_toolbar = { 0, 0, rc.right, tb };
			m_status = { 0, rc.bottom - sb, rc.right, rc.bottom };
			m_panelRect = { rc.right - pw, tb, rc.right, rc.bottom - sb };
			m_view = { 0, tb, rc.right - pw, rc.bottom - sb };
		}

		void FitView() {
			float vw = (float)(m_view.right - m_view.left - S(40)), vh = (float)(m_view.bottom - m_view.top - S(40));
			m_zoom = std::min(vw / m_canvasW, vh / m_canvasH);
			if (m_zoom <= 0) m_zoom = 0.1f;
			m_panX = (m_view.right - m_view.left - m_canvasW * m_zoom) / 2;
			m_panY = (m_view.bottom - m_view.top - m_canvasH * m_zoom) / 2;
		}

		void ToCanvas(int sx, int sy, float& cx, float& cy) const {
			cx = (sx - m_view.left - m_panX) / m_zoom;
			cy = (sy - m_view.top - m_panY) / m_zoom;
		}
		Gdiplus::PointF ToScreen(float cx, float cy) const { return Gdiplus::PointF(m_view.left + m_panX + cx * m_zoom, m_view.top + m_panY + cy * m_zoom); }

		// ------------------------------------------------------------------ items

		void AddImage(const Image& img, float cx, float cy) {
			if (img.Empty()) return;
			Item it;
			it.Img = img;
			it.Bmp.reset(ToBitmap(img));
			// a new photo takes about a third of the shorter canvas side
			float target = std::min(m_canvasW, m_canvasH) * 0.45f;
			float s = std::min(1.0f, target / std::max(img.W, img.H));
			it.W = img.W * s; it.H = img.H * s;
			it.Cx = cx; it.Cy = cy;
			m_items.push_back(it);
			m_sel = (int)m_items.size() - 1;
			Invalidate();
		}

		void AddFiles(const std::vector<std::wstring>& files, float cx, float cy) {
			if (files.empty()) return;
			PushUndo();
			HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
			int n = 0, failed = 0;
			for (const std::wstring& f : files) {
				Image img;
				if (!LoadImageFile(f, img)) { failed++; continue; }
				// several files: a little offset each, the user moves them freely afterwards
				AddImage(img, cx + n * m_canvasW * 0.04f, cy + n * m_canvasH * 0.04f);
				n++;
			}
			SetCursor(old);
			if (failed) Status(std::to_wstring(failed) + L" dosya a\u00e7\u0131lamad\u0131.");
			else Status(std::to_wstring(n) + L" foto\u011fraf eklendi. S\u00fcr\u00fckleyerek ta\u015f\u0131y\u0131n, k\u00f6\u015felerden b\u00fcy\u00fct\u00fcn, \u00fcstteki tutama\u00e7la d\u00f6nd\u00fcr\u00fcn.");
		}

		void Paste() {
			Image img;
			if (!PasteImageFromClipboard(m_hWnd, img)) { Status(L"Panoda g\u00f6r\u00fcnt\u00fc yok."); return; }
			PushUndo();
			AddImage(img, m_canvasW / 2.0f, m_canvasH / 2.0f);
		}

		int HitItem(float cx, float cy) const {
			for (int i = (int)m_items.size() - 1; i >= 0; i--) if (m_items[i].Hit(cx, cy)) return i;
			return -1;
		}

		// corner handles 1..4 (TL, TR, BR, BL), rotation handle 5, in screen pixels
		int HitHandle(int sx, int sy) const {
			if (m_sel < 0) return 0;
			const Item& it = m_items[m_sel];
			const float lx[4] = { -it.W / 2, it.W / 2, it.W / 2, -it.W / 2 }, ly[4] = { -it.H / 2, -it.H / 2, it.H / 2, it.H / 2 };
			for (int k = 0; k < 4; k++) {
				float px, py;
				it.World(lx[k], ly[k], px, py);
				Gdiplus::PointF s = ToScreen(px, py);
				if (std::fabs(s.X - sx) <= S(8) && std::fabs(s.Y - sy) <= S(8)) return k + 1;
			}
			float px, py;
			it.World(0, -it.H / 2 - S(28) / m_zoom, px, py);
			Gdiplus::PointF s = ToScreen(px, py);
			if (std::hypot(s.X - sx, s.Y - sy) <= S(10)) return 5;
			return 0;
		}

		void BringToFront() { if (m_sel < 0) return; PushUndo(); Item it = m_items[m_sel]; m_items.erase(m_items.begin() + m_sel); m_items.push_back(it); m_sel = (int)m_items.size() - 1; Invalidate(); }
		void SendToBack() { if (m_sel < 0) return; PushUndo(); Item it = m_items[m_sel]; m_items.erase(m_items.begin() + m_sel); m_items.insert(m_items.begin(), it); m_sel = 0; Invalidate(); }
		void Delete() { if (m_sel < 0) return; PushUndo(); m_items.erase(m_items.begin() + m_sel); m_sel = -1; Invalidate(); }
		void Duplicate() {
			if (m_sel < 0) return;
			PushUndo();
			Item it = m_items[m_sel];
			it.Cx += m_canvasW * 0.03f; it.Cy += m_canvasH * 0.03f;
			m_items.push_back(it);
			m_sel = (int)m_items.size() - 1;
			Invalidate();
		}

		// rows of equal height filling the canvas width (justified like a photo album)
		void ArrangeGrid() {
			if (m_items.empty()) return;
			PushUndo();
			int n = (int)m_items.size();
			int cols = (int)std::ceil(std::sqrt(n * (float)m_canvasW / m_canvasH));
			cols = std::max(1, std::min(cols, n));
			int rows = (n + cols - 1) / cols;
			float gap = m_gap;
			float cellW = (m_canvasW - gap * (cols + 1)) / cols, cellH = (m_canvasH - gap * (rows + 1)) / rows;
			for (int i = 0; i < n; i++) {
				Item& it = m_items[i];
				int r = i / cols, c = i % cols;
				int inRow = std::min(cols, n - r * cols);
				float offset = (cols - inRow) * (cellW + gap) / 2;
				float s = std::min(cellW / it.Img.W, cellH / it.Img.H);
				it.W = it.Img.W * s; it.H = it.Img.H * s;
				it.Angle = 0;
				it.Cx = gap + offset + c * (cellW + gap) + cellW / 2;
				it.Cy = gap + r * (cellH + gap) + cellH / 2;
			}
			Invalidate();
		}

		// loose layout: random places spread over the canvas, overlapping a little, small rotations
		void Scatter() {
			if (m_items.empty()) return;
			PushUndo();
			int n = (int)m_items.size();
			int cols = std::max(1, (int)std::ceil(std::sqrt(n * (float)m_canvasW / m_canvasH)));
			int rows = (n + cols - 1) / cols;
			std::uniform_real_distribution<float> jitter(-0.18f, 0.18f), rot(-12, 12), size(0.95f, 1.25f);
			for (int i = 0; i < n; i++) {
				Item& it = m_items[i];
				int r = i / cols, c = i % cols;
				float cellW = (float)m_canvasW / cols, cellH = (float)m_canvasH / rows;
				float s = std::min(cellW / it.Img.W, cellH / it.Img.H) * size(m_rng) * 0.95f;
				it.W = it.Img.W * s; it.H = it.Img.H * s;
				it.Cx = (c + 0.5f + jitter(m_rng)) * cellW;
				it.Cy = (r + 0.5f + jitter(m_rng)) * cellH;
				it.Angle = rot(m_rng);
				// inside the canvas (with the rotated corners)
				float a = std::fabs(it.Angle) * 3.14159265f / 180;
				float hw = (it.W * std::cos(a) + it.H * std::sin(a)) / 2 + m_gap, hh = (it.W * std::sin(a) + it.H * std::cos(a)) / 2 + m_gap;
				if (hw * 2 > m_canvasW || hh * 2 > m_canvasH) {
					float k = std::min(m_canvasW / (hw * 2), m_canvasH / (hh * 2));
					it.W *= k; it.H *= k; hw *= k; hh *= k;
				}
				it.Cx = std::min(m_canvasW - hw, std::max(hw, it.Cx));
				it.Cy = std::min(m_canvasH - hh, std::max(hh, it.Cy));
				if (it.Border == 0) it.Border = std::max(4.0f, std::min(m_canvasW, m_canvasH) * 0.008f);
				it.Shadow = true;
			}
			std::shuffle(m_items.begin(), m_items.end(), m_rng);
			m_sel = -1;
			Invalidate();
		}

		// canvas to the bounds of the photos
		void FitCanvasToItems() {
			if (m_items.empty()) return;
			PushUndo();
			float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
			for (const Item& it : m_items) {
				const float lx[4] = { -it.W / 2 - it.Border, it.W / 2 + it.Border, it.W / 2 + it.Border, -it.W / 2 - it.Border };
				const float ly[4] = { -it.H / 2 - it.Border, -it.H / 2 - it.Border, it.H / 2 + it.Border, it.H / 2 + it.Border };
				for (int k = 0; k < 4; k++) { float px, py; it.World(lx[k], ly[k], px, py); x0 = std::min(x0, px); y0 = std::min(y0, py); x1 = std::max(x1, px); y1 = std::max(y1, py); }
			}
			float m = m_gap;
			for (Item& it : m_items) { it.Cx -= x0 - m; it.Cy -= y0 - m; }
			m_canvasW = std::max(16, (int)std::ceil(x1 - x0 + 2 * m));
			m_canvasH = std::max(16, (int)std::ceil(y1 - y0 + 2 * m));
			m_fit = true;
			Invalidate();
		}

		void SetCanvas(int w, int h) {
			if (w == m_canvasW && h == m_canvasH) return;
			PushUndo();
			// items keep their relative place
			float sx = (float)w / m_canvasW, sy = (float)h / m_canvasH, s = std::min(sx, sy);
			for (Item& it : m_items) { it.Cx *= sx; it.Cy *= sy; it.W *= s; it.H *= s; }
			m_canvasW = w; m_canvasH = h;
			m_fit = true;
			Invalidate();
		}

		// ------------------------------------------------------------------ drawing

		void DrawItem(Gdiplus::Graphics& g, const Item& it, float scale) {
			Gdiplus::GraphicsState state = g.Save();
			g.TranslateTransform(it.Cx * scale, it.Cy * scale, Gdiplus::MatrixOrderPrepend);
			g.RotateTransform(it.Angle, Gdiplus::MatrixOrderPrepend);
			float w = it.W * scale, h = it.H * scale, b = it.Border * scale, r = it.Radius * scale;
			Gdiplus::RectF outer(-w / 2 - b, -h / 2 - b, w + 2 * b, h + 2 * b);
			if (it.Shadow) {
				// soft shadow from a few widening translucent rectangles
				float off = std::max(2.0f, std::min(w, h) * 0.02f);
				for (int k = 4; k >= 1; k--) {
					Gdiplus::GraphicsPath sp;
					Gdiplus::RectF sr = outer;
					sr.Offset(off, off * 1.4f);
					sr.Inflate(k * off * 0.5f, k * off * 0.5f);
					AddRoundRect(sp, sr, r + k * off * 0.5f);
					Gdiplus::SolidBrush sb(Gdiplus::Color((BYTE)(it.Opacity / 100 * 22), 0, 0, 0));
					g.FillPath(&sb, &sp);
				}
			}
			if (b > 0) {
				Gdiplus::GraphicsPath bp;
				AddRoundRect(bp, outer, r > 0 ? r + b : 0);
				Gdiplus::SolidBrush bb(Gdiplus::Color((BYTE)(ChA(it.BorderColor) * it.Opacity / 100), ChR(it.BorderColor), ChG(it.BorderColor), ChB(it.BorderColor)));
				g.FillPath(&bb, &bp);
			}
			Gdiplus::RectF dest(-w / 2, -h / 2, w, h);
			if (r > 0) {
				Gdiplus::GraphicsPath clip;
				AddRoundRect(clip, dest, r);
				g.SetClip(&clip, Gdiplus::CombineModeIntersect);
			}
			if (it.FlipH) g.ScaleTransform(-1, 1, Gdiplus::MatrixOrderPrepend);
			Gdiplus::ImageAttributes attr;
			if (it.Opacity < 100) {
				Gdiplus::ColorMatrix cm = { { { 1, 0, 0, 0, 0 }, { 0, 1, 0, 0, 0 }, { 0, 0, 1, 0, 0 }, { 0, 0, 0, it.Opacity / 100, 0 }, { 0, 0, 0, 0, 1 } } };
				attr.SetColorMatrix(&cm);
			}
			attr.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
			g.DrawImage(it.Bmp.get(), dest, 0, 0, (Gdiplus::REAL)it.Img.W, (Gdiplus::REAL)it.Img.H, Gdiplus::UnitPixel, &attr);
			g.Restore(state);
		}

		Image Render() {
			Gdiplus::Bitmap bmp(m_canvasW, m_canvasH, PixelFormat32bppARGB);
			{
				Gdiplus::Graphics g(&bmp);
				g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
				g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
				g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
				g.Clear(m_transparent ? Gdiplus::Color(0, 0, 0, 0) : Gdiplus::Color(255, ChR(m_bg), ChG(m_bg), ChB(m_bg)));
				for (const Item& it : m_items) DrawItem(g, it, 1.0f);
			}
			return FromBitmap(bmp);
		}

		void DrawView(Gdiplus::Graphics& g) {
			Gdiplus::RectF view((float)m_view.left, (float)m_view.top, (float)(m_view.right - m_view.left), (float)(m_view.bottom - m_view.top));
			Gdiplus::SolidBrush bg(Theme::Canvas);
			g.FillRectangle(&bg, view);
			if (m_fit) FitView();
			g.SetClip(view);
			Gdiplus::PointF o = ToScreen(0, 0);
			Gdiplus::RectF page(o.X, o.Y, m_canvasW * m_zoom, m_canvasH * m_zoom);
			// canvas
			if (m_transparent) {
				Gdiplus::SolidBrush c1(Gdiplus::Color(255, 200, 200, 200)), c2(Gdiplus::Color(255, 240, 240, 240));
				g.FillRectangle(&c2, page);
				float cs = (float)S(10);
				Gdiplus::RectF vis = page; vis.Intersect(view);
				for (float y = vis.Y; y < vis.Y + vis.Height; y += cs)
					for (float x = vis.X; x < vis.X + vis.Width; x += cs)
						if (((int)((x - page.X) / cs) + (int)((y - page.Y) / cs)) & 1) g.FillRectangle(&c1, x, y, std::min(cs, vis.X + vis.Width - x), std::min(cs, vis.Y + vis.Height - y));
			} else {
				Gdiplus::SolidBrush pb(Gdiplus::Color(255, ChR(m_bg), ChG(m_bg), ChB(m_bg)));
				g.FillRectangle(&pb, page);
			}
			g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
			g.SetInterpolationMode(m_drag != D_NONE ? Gdiplus::InterpolationModeBilinear : Gdiplus::InterpolationModeHighQualityBilinear);
			Gdiplus::GraphicsState st = g.Save();
			g.SetClip(page, Gdiplus::CombineModeIntersect);
			g.TranslateTransform(o.X, o.Y);
			for (const Item& it : m_items) DrawItem(g, it, m_zoom);
			g.Restore(st);
			// page border
			Gdiplus::Pen pp(Theme::Border, 1);
			g.DrawRectangle(&pp, page);
			// selection frame and handles
			if (m_sel >= 0 && m_sel < (int)m_items.size()) {
				const Item& it = m_items[m_sel];
				const float lx[4] = { -it.W / 2, it.W / 2, it.W / 2, -it.W / 2 }, ly[4] = { -it.H / 2, -it.H / 2, it.H / 2, it.H / 2 };
				Gdiplus::PointF pts[4];
				for (int k = 0; k < 4; k++) { float px, py; it.World(lx[k], ly[k], px, py); pts[k] = ToScreen(px, py); }
				Gdiplus::Pen sel(Theme::Accent, 2);
				g.DrawPolygon(&sel, pts, 4);
				float tx, ty, hx, hy;
				it.World(0, -it.H / 2, tx, ty);
				it.World(0, -it.H / 2 - S(28) / m_zoom, hx, hy);
				Gdiplus::PointF top = ToScreen(tx, ty), rot = ToScreen(hx, hy);
				g.DrawLine(&sel, top, rot);
				Gdiplus::SolidBrush white(Gdiplus::Color(255, 255, 255, 255));
				Gdiplus::Pen edge(Theme::Accent, 2);
				for (int k = 0; k < 4; k++) {
					g.FillRectangle(&white, pts[k].X - S(5), pts[k].Y - S(5), (float)S(10), (float)S(10));
					g.DrawRectangle(&edge, pts[k].X - S(5), pts[k].Y - S(5), (float)S(10), (float)S(10));
				}
				g.FillEllipse(&white, rot.X - S(7), rot.Y - S(7), (float)S(14), (float)S(14));
				g.DrawEllipse(&edge, rot.X - S(7), rot.Y - S(7), (float)S(14), (float)S(14));
			}
			if (m_items.empty()) {
				m_ui.DrawTextIn(L"Foto\u011fraf ekleyin: sa\u011fdaki \"Foto\u011fraf ekle\", dosyalar\u0131 buraya s\u00fcr\u00fckleyin veya Ctrl+V", page, m_ui.Font(), Theme::Dim, 1);
			}
			g.ResetClip();
		}

		void DrawToolbar(Gdiplus::Graphics& g) {
			Gdiplus::SolidBrush bg(Theme::Toolbar);
			g.FillRectangle(&bg, (float)m_toolbar.left, (float)m_toolbar.top, (float)(m_toolbar.right - m_toolbar.left), (float)(m_toolbar.bottom - m_toolbar.top));
			m_buttons.clear();
			int x = S(8);
			auto add = [&](int id, const std::wstring& t) {
				Gdiplus::RectF box;
				g.MeasureString(t.c_str(), -1, m_ui.Font(), Gdiplus::PointF(0, 0), &box);
				int w = (int)box.Width + S(20);
				m_buttons.push_back({ { x, S(7), x + w, S(39) }, id, t });
				x += w + S(4);
			};
			add(1, L"Foto\u011fraf ekle");
			add(2, L"Yap\u0131\u015ft\u0131r");
			add(3, L"Serbest da\u011f\u0131t");
			add(4, L"Izgara");
			add(5, L"\u21b6 Geri al");
			add(6, L"Kopyala");
			add(7, L"Kaydet");
			if (GetHost().Ocr || true) add(8, L"D\u00fczenleyicide a\u00e7");
			POINT pt; GetCursorPos(&pt); ScreenToClient(m_hWnd, &pt);
			for (const Btn& b : m_buttons) {
				Gdiplus::RectF r((float)b.R.left, (float)b.R.top, (float)(b.R.right - b.R.left), (float)(b.R.bottom - b.R.top));
				Gdiplus::GraphicsPath p;
				AddRoundRect(p, r, (float)S(5));
				Gdiplus::SolidBrush br(PtInRect(&b.R, pt) ? Theme::ItemHot : Theme::Item);
				g.FillPath(&br, &p);
				m_ui.DrawTextIn(b.Text, r, m_ui.Font(), Theme::Text, 1);
			}
		}

		void DrawStatus(Gdiplus::Graphics& g) {
			Gdiplus::SolidBrush bg(Theme::Toolbar);
			Gdiplus::RectF r((float)m_status.left, (float)m_status.top, (float)(m_status.right - m_status.left), (float)(m_status.bottom - m_status.top));
			g.FillRectangle(&bg, r);
			wchar_t info[96];
			swprintf(info, 96, L"Tuval %d \u00d7 %d   %d foto\u011fraf   %d%%", m_canvasW, m_canvasH, (int)m_items.size(), (int)std::lround(m_zoom * 100));
			std::wstring left = m_statusText.empty() ? L"S\u00fcr\u00fckle: ta\u015f\u0131  \u2022  k\u00f6\u015feler: boyut (Shift: serbest oran)  \u2022  \u00fcst tutama\u00e7: d\u00f6nd\u00fcr (Shift: 15\u00b0)  \u2022  Del: sil  \u2022  Ctrl+D: \u00e7o\u011falt" : m_statusText;
			m_ui.DrawTextIn(left, Gdiplus::RectF(r.X + S(10), r.Y, r.Width * 0.72f, r.Height), m_ui.SmallFont(), Theme::Dim, 0);
			m_ui.DrawTextIn(info, Gdiplus::RectF(r.X, r.Y, r.Width - S(10), r.Height), m_ui.SmallFont(), Theme::Dim, 2);
		}

		// ------------------------------------------------------------------ panel

		void RunPanel(Ui::EPass pass, Gdiplus::Graphics* g, int mx, int my) {
			m_ui.Wnd = m_hWnd;
			m_ui.Scale = S(100) / 100.0f;
			m_ui.Begin(pass, g, Gdiplus::RectF((float)m_panelRect.left, (float)m_panelRect.top, (float)(m_panelRect.right - m_panelRect.left), (float)(m_panelRect.bottom - m_panelRect.top)), mx, my);
			m_ui.Header(L"Tuval");
			int p = m_ui.ButtonRow("preset", { L"16:9", L"Kare", L"Dikey", L"A4", L"A4 yatay" });
			if (p == 0) SetCanvas(1920, 1080);
			if (p == 1) SetCanvas(2048, 2048);
			if (p == 2) SetCanvas(1080, 1920);
			if (p == 3) SetCanvas(2480, 3508);
			if (p == 4) SetCanvas(3508, 2480);
			float cw = (float)m_canvasW, ch = (float)m_canvasH;
			bool bChangedW = m_ui.Slider("cw", L"Geni\u015flik", cw, 200, 8000, 1920, 0, L" px");
			bool bChangedH = m_ui.Slider("ch", L"Y\u00fckseklik", ch, 200, 8000, 1080, 0, L" px");
			if (bChangedW || bChangedH) {
				if (m_ui.Pass() == Ui::PASS_DOWN || m_ui.Pass() == Ui::PASS_DOUBLE) PushUndo();
				m_canvasW = (int)cw; m_canvasH = (int)ch; m_fit = true;
			}
			if (m_ui.Button("fitcanvas", L"Tuvali foto\u011fraflara s\u0131\u011fd\u0131r")) FitCanvasToItems();
			if (m_ui.Toggle("transp", L"Saydam arka plan", m_transparent)) {}
			if (!m_transparent && m_ui.ColorButton("bg", L"Arka plan rengi", m_bg)) {}
			m_ui.Slider("gap", L"Bo\u015fluk (\u0131zgara ve s\u0131\u011fd\u0131rma)", m_gap, 0, 200, 24, 0, L" px");
			m_ui.Separator();
			if (m_sel < 0 || m_sel >= (int)m_items.size()) {
				m_ui.Header(L"Foto\u011fraflar");
				m_ui.Label(L"Bir foto\u011fraf se\u00e7mek i\u00e7in \u00fczerine t\u0131klay\u0131n. Foto\u011fraflar\u0131 tuvalin istedi\u011finiz yerine, istedi\u011finiz boyutta ve a\u00e7\u0131da koyabilirsiniz; \u00e7izgi veya kutu zorunlulu\u011fu yok.", true);
				if (m_ui.Button("addp", L"Foto\u011fraf ekle...")) OnButton(1);
				if (!m_items.empty()) {
					int a = m_ui.ButtonRow("arr", { L"Serbest da\u011f\u0131t", L"Izgara" });
					if (a == 0) Scatter();
					if (a == 1) ArrangeGrid();
					bool allBorder = false;
					if (m_ui.Toggle("allshadow", L"Hepsine g\u00f6lge ve \u00e7er\u00e7eve", allBorder)) {
						PushUndo();
						for (Item& it : m_items) { it.Shadow = true; if (it.Border == 0) it.Border = std::max(4.0f, std::min(m_canvasW, m_canvasH) * 0.008f); }
					}
				}
			} else {
				Item& it = m_items[m_sel];
				m_ui.Header(L"Se\u00e7ili foto\u011fraf");
				float scale = it.W / it.Img.W * 100;
				bool startDrag = m_ui.Pass() == Ui::PASS_DOWN || m_ui.Pass() == Ui::PASS_DOUBLE;
				float before = scale;
				if (m_ui.Slider("isc", L"Boyut", scale, 1, 300, 100, 0, L"%")) {
					if (startDrag) PushUndo();
					float k = scale / std::max(0.01f, before);
					it.W *= k; it.H *= k;
				}
				float ang = it.Angle;
				if (m_ui.Slider("iang", L"A\u00e7\u0131", ang, -180, 180, 0, 0, L"\u00b0")) { if (startDrag) PushUndo(); it.Angle = ang; }
				float op = it.Opacity;
				if (m_ui.Slider("iop", L"Opakl\u0131k", op, 5, 100, 100, 0, L"%")) { if (startDrag) PushUndo(); it.Opacity = op; }
				float bw = it.Border;
				if (m_ui.Slider("ibw", L"\u00c7er\u00e7eve", bw, 0, 80, 0, 0, L" px")) { if (startDrag) PushUndo(); it.Border = bw; }
				if (it.Border > 0) m_ui.ColorButton("ibc", L"\u00c7er\u00e7eve rengi", it.BorderColor);
				float rad = it.Radius;
				if (m_ui.Slider("irad", L"K\u00f6\u015fe yuvarlakl\u0131\u011f\u0131", rad, 0, 300, 0, 0, L" px")) { if (startDrag) PushUndo(); it.Radius = rad; }
				bool sh = it.Shadow;
				if (m_ui.Toggle("ish", L"G\u00f6lge", sh)) { PushUndo(); m_items[m_sel].Shadow = sh; }
				int z = m_ui.ButtonRow("iz", { L"\u00d6ne", L"Arkaya", L"\u00c7o\u011falt", L"Sil" });
				if (z == 0) BringToFront();
				if (z == 1) SendToBack();
				if (z == 2) Duplicate();
				if (z == 3) Delete();
				if (m_sel >= 0) {
					int f = m_ui.ButtonRow("if", { L"Yatay \u00e7evir", L"Ger\u00e7ek boyut", L"D\u00fcz yap" });
					Item& it2 = m_items[m_sel];
					if (f == 0) { PushUndo(); it2.FlipH = !it2.FlipH; }
					if (f == 1) { PushUndo(); it2.W = (float)it2.Img.W; it2.H = (float)it2.Img.H; }
					if (f == 2) { PushUndo(); it2.Angle = 0; }
					if (m_ui.Button("iedit", L"Bu foto\u011fraf\u0131 d\u00fczenle...")) EditItem(m_sel);
				}
			}
			m_ui.End();
			float maxScroll = std::max(0.0f, m_ui.ContentHeight - m_ui.Area.Height);
			if (m_ui.ScrollY > maxScroll) m_ui.ScrollY = maxScroll;
			if (pass != Ui::PASS_PAINT) Invalidate();
		}

		void EditItem(int i) {
			if (i < 0 || i >= (int)m_items.size()) return;
			// the editor works on a copy; "Kolaja geri al" is not needed: the edited photo is taken from the clipboard
			// when the user copies it there. Simple and safe: open the editor, then ask.
			RunEditorWithImage(m_hWnd, m_items[i].Img, L"Kolaj foto\u011fraf\u0131");
			Image img;
			if (PasteImageFromClipboard(m_hWnd, img) && !img.Empty() &&
				MessageBoxW(m_hWnd, L"Panodaki g\u00f6r\u00fcnt\u00fc bu foto\u011fraf\u0131n yerine konsun mu?\n(D\u00fczenleyicide \"Kopyala\" ile panoya al\u0131nan son g\u00f6r\u00fcnt\u00fc)", L"Lucid Viewer", MB_YESNO | MB_ICONQUESTION) == IDYES) {
				PushUndo();
				Item& it = m_items[i];
				float s = it.W / it.Img.W;
				it.Img = img;
				it.Bmp.reset(ToBitmap(img));
				it.W = img.W * s; it.H = img.H * s;
				Invalidate();
			}
		}

		// ------------------------------------------------------------------ commands

		void OnButton(int id) {
			switch (id) {
				case 1: {
					std::vector<std::wstring> files = AskOpenImagePaths(m_hWnd, true);
					AddFiles(files, m_canvasW / 2.0f, m_canvasH / 2.0f);
					break;
				}
				case 2: Paste(); break;
				case 3: Scatter(); break;
				case 4: ArrangeGrid(); break;
				case 5: Undo(); break;
				case 6: {
					HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
					bool ok = CopyImageToClipboard(m_hWnd, Render());
					SetCursor(old);
					Status(ok ? L"Kolaj panoya kopyaland\u0131." : L"Kopyalanamad\u0131.");
					break;
				}
				case 7: Save(); break;
				case 8: {
					Image img = Render();
					RunEditorWithImage(m_hWnd, img, L"Kolaj");
					break;
				}
			}
		}

		bool Save() {
			const Host& h = GetHost();
			std::wstring folder = h.SaveFolder.empty() ? DefaultSaveFolder() : h.SaveFolder;
			std::wstring path = AskSaveImagePath(m_hWnd, TimestampName(L"Kolaj", m_transparent ? L"png" : L"jpg"), folder);
			if (path.empty()) return false;
			HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
			bool ok = SaveImageFile(path, Render(), 95);
			SetCursor(old);
			if (!ok) { MessageBoxW(m_hWnd, L"Dosya kaydedilemedi.", L"Lucid Viewer", MB_ICONERROR); return false; }
			m_dirty = false;
			Status(L"Kaydedildi: " + path);
			return true;
		}

		// ------------------------------------------------------------------ mouse

		void OnDown(int x, int y, bool bMiddle) {
			SetFocus(m_hWnd);
			if (y < m_toolbar.bottom) {
				for (int i = 0; i < (int)m_buttons.size(); i++) if (PtInRect(&m_buttons[i].R, POINT{ x, y })) m_pressed = i;
				return;
			}
			SetCapture(m_hWnd);
			if (x >= m_panelRect.left) { RunPanel(Ui::PASS_DOWN, nullptr, x, y); return; }
			m_downScreen = { x, y };
			ToCanvas(x, y, m_downX, m_downY);
			if (bMiddle || m_spaceDown) { m_drag = D_PAN; m_panStartX = m_panX; m_panStartY = m_panY; return; }
			int h = HitHandle(x, y);
			if (h >= 1 && h <= 4) { PushUndo(); m_drag = D_SCALE; m_dragCorner = h; m_dragStartItem = m_items[m_sel]; return; }
			if (h == 5) { PushUndo(); m_drag = D_ROTATE; m_dragStartItem = m_items[m_sel]; return; }
			int i = HitItem(m_downX, m_downY);
			if (i >= 0) {
				PushUndo();
				// the photo being moved comes to the front
				if (i != (int)m_items.size() - 1) { Item it = m_items[i]; m_items.erase(m_items.begin() + i); m_items.push_back(it); i = (int)m_items.size() - 1; }
				m_drag = D_MOVE;
				m_dragStartItem = m_items[i];
			}
			m_sel = i;
			Invalidate();
		}

		void OnMove(int x, int y) {
			if (m_ui.HasActive()) { RunPanel(Ui::PASS_MOVE, nullptr, x, y); return; }
			if (m_drag == D_NONE) {
				if (y < m_toolbar.bottom) InvalidateRect(m_hWnd, &m_toolbar, FALSE);
				return;
			}
			float cx, cy;
			ToCanvas(x, y, cx, cy);
			if (m_drag == D_PAN) { m_panX = m_panStartX + (x - m_downScreen.x); m_panY = m_panStartY + (y - m_downScreen.y); m_fit = false; Invalidate(); return; }
			if (m_sel < 0) return;
			Item& it = m_items[m_sel];
			const Item& s0 = m_dragStartItem;
			if (m_drag == D_MOVE) {
				it.Cx = s0.Cx + (cx - m_downX);
				it.Cy = s0.Cy + (cy - m_downY);
			} else if (m_drag == D_ROTATE) {
				float a = std::atan2(cy - s0.Cy, cx - s0.Cx) * 180 / 3.14159265f + 90;
				if (GetKeyState(VK_SHIFT) < 0) a = std::round(a / 15) * 15;
				while (a > 180) a -= 360;
				while (a < -180) a += 360;
				it.Angle = a;
			} else if (m_drag == D_SCALE) {
				// the opposite corner stays in place
				const float sx[4] = { -1, 1, 1, -1 }, sy[4] = { -1, -1, 1, 1 };
				int k = m_dragCorner - 1;
				float ox, oy;
				s0.World(-sx[k] * s0.W / 2, -sy[k] * s0.H / 2, ox, oy);
				float lx, ly;
				Item tmp = s0; tmp.Cx = ox; tmp.Cy = oy;
				tmp.Local(cx, cy, lx, ly);
				float nw = std::max(8.0f, lx * sx[k]), nh = std::max(8.0f, ly * sy[k]);
				if (GetKeyState(VK_SHIFT) >= 0) {
					float ratio = s0.W / s0.H;
					if (nw / nh > ratio) nh = nw / ratio; else nw = nh * ratio;
				}
				it.W = nw; it.H = nh;
				float mx, my;
				tmp.World(sx[k] * nw / 2, sy[k] * nh / 2, mx, my);
				it.Cx = mx; it.Cy = my;
			}
			Invalidate();
		}

		void OnUp(int x, int y) {
			ReleaseCapture();
			if (m_pressed >= 0) {
				int i = m_pressed;
				m_pressed = -1;
				if (i < (int)m_buttons.size() && PtInRect(&m_buttons[i].R, POINT{ x, y })) OnButton(m_buttons[i].Id);
				return;
			}
			if (m_ui.HasActive()) { RunPanel(Ui::PASS_UP, nullptr, x, y); return; }
			// a click without moving does not need an undo step
			if (m_drag != D_NONE && m_drag != D_PAN && std::abs(x - m_downScreen.x) < 2 && std::abs(y - m_downScreen.y) < 2 && !m_undo.empty()) m_undo.pop_back();
			m_drag = D_NONE;
			Invalidate();
		}

		bool OnKey(WPARAM vk) {
			bool ctrl = GetKeyState(VK_CONTROL) < 0;
			if (ctrl) {
				switch (vk) {
					case 'Z': Undo(); return true;
					case 'V': Paste(); return true;
					case 'C': OnButton(6); return true;
					case 'S': Save(); return true;
					case 'D': Duplicate(); return true;
					case 'O': OnButton(1); return true;
					case '0': m_fit = true; Invalidate(); return true;
				}
				return false;
			}
			if (vk == VK_DELETE) { Delete(); return true; }
			if (vk == VK_ESCAPE) { m_sel = -1; Invalidate(); return true; }
			if (vk == VK_PRIOR) { BringToFront(); return true; }
			if (vk == VK_NEXT) { SendToBack(); return true; }
			if (vk == VK_SPACE) { m_spaceDown = true; return true; }
			if (m_sel >= 0 && (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN)) {
				float step = GetKeyState(VK_SHIFT) < 0 ? 20.0f : 2.0f;
				Item& it = m_items[m_sel];
				if (vk == VK_LEFT) it.Cx -= step;
				if (vk == VK_RIGHT) it.Cx += step;
				if (vk == VK_UP) it.Cy -= step;
				if (vk == VK_DOWN) it.Cy += step;
				m_dirty = true;
				Invalidate();
				return true;
			}
			return false;
		}

		void Paint() {
			RefreshTheme();
			PAINTSTRUCT ps;
			HDC hdc = BeginPaint(m_hWnd, &ps);
			RECT rc;
			GetClientRect(m_hWnd, &rc);
			int w = std::max(1L, rc.right), h = std::max(1L, rc.bottom);
			if (!m_back || (int)m_back->GetWidth() != w || (int)m_back->GetHeight() != h) { delete m_back; m_back = new Gdiplus::Bitmap(w, h, PixelFormat32bppPARGB); }
			{
				Gdiplus::Graphics g(m_back);
				m_ui.Wnd = m_hWnd;
				m_ui.Scale = S(100) / 100.0f;
				m_ui.Begin(Ui::PASS_PAINT, &g, Gdiplus::RectF(0, 0, 0, 0), 0, 0);
				m_ui.End();
				DrawView(g);
				DrawToolbar(g);
				DrawStatus(g);
				POINT pt; GetCursorPos(&pt); ScreenToClient(m_hWnd, &pt);
				RunPanel(Ui::PASS_PAINT, &g, pt.x, pt.y);
			}
			Gdiplus::Graphics screen(hdc);
			screen.DrawImage(m_back, 0, 0);
			EndPaint(m_hWnd, &ps);
		}

		LRESULT WndProc(UINT msg, WPARAM wp, LPARAM lp) {
			switch (msg) {
				case WM_CREATE: RegisterThemedWindow(m_hWnd, true); Layout(); DragAcceptFiles(m_hWnd, TRUE); return 0;
				case WM_SIZE: Layout(); Invalidate(); return 0;
				case WM_GETMINMAXINFO: ((MINMAXINFO*)lp)->ptMinTrackSize = { S(860), S(520) }; return 0;
				case WM_ERASEBKGND: return 1;
				case WM_PAINT: Paint(); return 0;
				case WM_LBUTTONDOWN: OnDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), false); return 0;
				case WM_MBUTTONDOWN: OnDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), true); return 0;
				case WM_LBUTTONDBLCLK: {
					int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
					if (x >= m_panelRect.left && y >= m_panelRect.top) { RunPanel(Ui::PASS_DOUBLE, nullptr, x, y); return 0; }
					float cx, cy; ToCanvas(x, y, cx, cy);
					int i = HitItem(cx, cy);
					if (i >= 0 && y > m_toolbar.bottom) { m_sel = i; EditItem(i); return 0; }
					OnDown(x, y, false);
					return 0;
				}
				case WM_MOUSEMOVE: OnMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); return 0;
				case WM_LBUTTONUP: case WM_MBUTTONUP: OnUp(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); return 0;
				case WM_MOUSEWHEEL: {
					POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
					ScreenToClient(m_hWnd, &pt);
					int delta = GET_WHEEL_DELTA_WPARAM(wp);
					if (pt.x >= m_panelRect.left) {
						m_ui.ScrollY = std::max(0.0f, std::min(std::max(0.0f, m_ui.ContentHeight - m_ui.Area.Height), m_ui.ScrollY - delta * S(60) / 120.0f));
					} else {
						float cx, cy; ToCanvas(pt.x, pt.y, cx, cy);
						float nz = std::min(8.0f, std::max(0.02f, m_zoom * (delta > 0 ? 1.15f : 1 / 1.15f)));
						m_panX = pt.x - m_view.left - cx * nz; m_panY = pt.y - m_view.top - cy * nz;
						m_zoom = nz; m_fit = false;
					}
					Invalidate();
					return 0;
				}
				case WM_SETCURSOR:
					if (LOWORD(lp) == HTCLIENT) {
						POINT pt; GetCursorPos(&pt); ScreenToClient(m_hWnd, &pt);
						if (pt.x < m_panelRect.left && pt.y > m_toolbar.bottom && pt.y < m_status.top) {
							int h = HitHandle(pt.x, pt.y);
							float cx, cy; ToCanvas(pt.x, pt.y, cx, cy);
							LPCWSTR c = h == 5 ? IDC_HAND : (h == 1 || h == 3) ? IDC_SIZENWSE : (h == 2 || h == 4) ? IDC_SIZENESW : HitItem(cx, cy) >= 0 ? IDC_SIZEALL : IDC_ARROW;
							SetCursor(LoadCursor(NULL, c));
							return TRUE;
						}
					}
					break;
				case WM_KEYDOWN: if (OnKey(wp)) return 0; break;
				case WM_KEYUP: if (wp == VK_SPACE) m_spaceDown = false; return 0;
				case WM_DROPFILES: {
					HDROP drop = (HDROP)wp;
					POINT pt;
					DragQueryPoint(drop, &pt);
					std::vector<std::wstring> files;
					UINT n = DragQueryFileW(drop, 0xFFFFFFFF, NULL, 0);
					for (UINT i = 0; i < n; i++) { wchar_t f[MAX_PATH * 2]; if (DragQueryFileW(drop, i, f, MAX_PATH * 2)) files.push_back(f); }
					DragFinish(drop);
					float cx, cy;
					ToCanvas(pt.x, pt.y, cx, cy);
					if (cx < 0 || cy < 0 || cx > m_canvasW || cy > m_canvasH) { cx = m_canvasW / 2.0f; cy = m_canvasH / 2.0f; }
					AddFiles(files, cx, cy);
					return 0;
				}
				case WM_CLOSE:
					if (m_dirty && !m_items.empty()) {
						int r = MessageBoxW(m_hWnd, L"Kolaj kaydedilsin mi?", L"Lucid Viewer", MB_YESNOCANCEL | MB_ICONQUESTION);
						if (r == IDCANCEL) return 0;
						if (r == IDYES && !Save()) return 0;
					}
					DestroyWindow(m_hWnd);
					return 0;
				case WM_DESTROY: RegisterThemedWindow(m_hWnd, false); m_bClosed = true; return 0;
			}
			return DefWindowProcW(m_hWnd, msg, wp, lp);
		}

		static LRESULT CALLBACK StaticProc(HWND hWnd, UINT msg, WPARAM wp, LPARAM lp) {
			Collage* c = (Collage*)GetWindowLongPtrW(hWnd, GWLP_USERDATA);
			if (msg == WM_NCCREATE) {
				c = (Collage*)((CREATESTRUCTW*)lp)->lpCreateParams;
				SetWindowLongPtrW(hWnd, GWLP_USERDATA, (LONG_PTR)c);
				c->m_hWnd = hWnd;
			}
			return c ? c->WndProc(msg, wp, lp) : DefWindowProcW(hWnd, msg, wp, lp);
		}

		void Run(HWND hOwner, const std::vector<std::wstring>& files) {
			EnsureGdiplus();
			WNDCLASSEXW wc = { sizeof(wc) };
			wc.style = CS_DBLCLKS;
			wc.lpfnWndProc = StaticProc;
			wc.hInstance = GetModuleHandleW(NULL);
			wc.hCursor = LoadCursor(NULL, IDC_ARROW);
			wc.hIcon = LoadIcon(GetModuleHandleW(NULL), MAKEINTRESOURCE(1));
			if (!wc.hIcon) wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
			wc.lpszClassName = L"LucidViewerCollage";
			RegisterClassExW(&wc);
			MONITORINFO mi = { sizeof(mi) };
			POINT pt; GetCursorPos(&pt);
			GetMonitorInfoW(hOwner ? MonitorFromWindow(hOwner, MONITOR_DEFAULTTONEAREST) : MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi);
			RECT wa = mi.rcWork;
			int w = (wa.right - wa.left) * 85 / 100, h = (wa.bottom - wa.top) * 85 / 100;
			HWND hWnd = CreateWindowExW(0, wc.lpszClassName, L"Lucid Viewer \u2013 Serbest kolaj", WS_OVERLAPPEDWINDOW,
				wa.left + (wa.right - wa.left - w) / 2, wa.top + (wa.bottom - wa.top - h) / 2, w, h, NULL, NULL, wc.hInstance, this);
			if (!hWnd) return;
			if (!files.empty()) {
				AddFiles(files, m_canvasW / 2.0f, m_canvasH / 2.0f);
				if (files.size() > 1) Scatter();
				m_undo.clear();
				m_dirty = true;
			}
			if (hOwner) EnableWindow(hOwner, FALSE);
			ShowWindow(hWnd, SW_SHOW);
			SetForegroundWindow(hWnd);
			MSG msg;
			while (!m_bClosed && GetMessageW(&msg, NULL, 0, 0) > 0) {
				TranslateMessage(&msg);
				DispatchMessageW(&msg);
			}
			if (hOwner) { EnableWindow(hOwner, TRUE); SetForegroundWindow(hOwner); }
		}
	};

	void RunCollage(HWND hOwner, const std::vector<std::wstring>& files) {
		std::unique_ptr<Collage> c(new Collage());
		c->Run(hOwner, files);
	}
}
