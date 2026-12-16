// Lucid Viewer Studio: editor window
//
// Selection (rectangle, ellipse, freehand, smart regions) with blur, pixelate, erase (fill from the surroundings),
// cut, copy, crop and save; drawing; adding text and replacing text in the image in the matching font;
// QR codes, links and text (OCR); Photoshop style adjustments with live preview; undo.
// StudioWin.h first: NOMINMAX and UNICODE before windows.h
#include "StudioWin.h"
#include "Studio.h"
#include "StudioUi.h"
#include "StudioAdjust.h"
#include "StudioRegions.h"
#include "StudioQr.h"
#include "StudioText.h"
#include "StudioWarp.h"
#include <memory>
#include <cwchar>

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#endif

namespace Studio {

	static Host g_host;
	void SetHost(const Host& host) { g_host = host; }
	const Host& GetHost() { return g_host; }

	// OCR through the host, words joined to lines
	bool RecognizeText(const Image& img, std::wstring& text, std::vector<OcrWord>* pWords, std::wstring& error) {
		text.clear();
		if (!g_host.Ocr) { error = L"Bu derlemede yaz\u0131 tan\u0131ma (OCR) yok."; return false; }
		std::vector<OcrWord> words;
		// OCR works on opaque pixels: transparent parts over white
		Image op = img;
		for (uint32_t& c : op.Px) {
			int a = ChA(c);
			if (a < 255) { auto m = [a](int v) { return (v * a + 255 * (255 - a)) / 255; }; c = MakePx(m(ChR(c)), m(ChG(c)), m(ChB(c))); }
		}
		if (!g_host.Ocr(op.Px.data(), op.W, op.H, words, error)) return false;
		int line = -1;
		for (const OcrWord& w : words) {
			if (line >= 0) text += (w.Line != line) ? L"\r\n" : L" ";
			text += w.Text;
			line = w.Line;
		}
		if (pWords) *pWords = words;
		return true;
	}

	namespace {
		enum ETool { T_RECT, T_ELLIPSE, T_LASSO, T_SMART, T_PEN, T_ARROW, T_BOX, T_OVAL, T_TEXT, T_REPLACE, T_COUNT };
		enum EPanel { P_ADJUST, P_SELECTION, P_TEXT, P_FIND, P_IMAGE, P_DRAW };
		enum ECmd { CMD_UNDO = 100, CMD_REDO, CMD_COPY, CMD_SAVE, CMD_OPEN, CMD_PASTE, CMD_CROP, CMD_WARP };

		const wchar_t* ToolName(int t) {
			static const wchar_t* names[T_COUNT] = { L"Dikd\u00f6rtgen", L"Oval", L"Serbest", L"Ak\u0131ll\u0131", L"Kalem", L"Ok", L"Kutu", L"Daire",
				L"Yaz\u0131", L"Yaz\u0131y\u0131 de\u011fi\u015ftir" };
			return names[t];
		}
		const wchar_t* ToolTip(int t) {
			static const wchar_t* tips[T_COUNT] = {
				L"Dikd\u00f6rtgen se\u00e7im (M), Shift: kare", L"Oval se\u00e7im (E), Shift: daire", L"Elle serbest se\u00e7im (L)",
				L"Ak\u0131ll\u0131 se\u00e7im (W): foto\u011fraf, tablo, \u015fema ve yaz\u0131 bloklar\u0131n\u0131 bulur",
				L"Kalemle \u00e7iz (P)", L"Ok \u00e7iz (A)", L"Dikd\u00f6rtgen \u00e7iz (R)", L"Oval \u00e7iz (O)",
				L"Yaz\u0131 ekle (T): t\u0131klay\u0131n ve yaz\u0131n", L"Fotodaki yaz\u0131y\u0131 de\u011fi\u015ftir (D): yaz\u0131n\u0131n \u00fczerinden bir dikd\u00f6rtgen \u00e7izin" };
			return tips[t];
		}

		const wchar_t* CommandTip(int id) {
			switch (id) {
				case CMD_UNDO: return L"Geri al (Ctrl+Z)";
				case CMD_REDO: return L"Yinele (Ctrl+Y)";
				case CMD_COPY: return L"Se\u00e7imi ya da t\u00fcm g\u00f6r\u00fcnt\u00fcy\u00fc panoya kopyala (Ctrl+C), yaz\u0131 olarak: Ctrl+Shift+C";
				case CMD_SAVE: return L"Kaydet (Ctrl+S), farkl\u0131 kaydet: Ctrl+Shift+S";
				case CMD_CROP: return L"K\u0131rp (C): k\u00f6\u015fe say\u0131s\u0131n\u0131 se\u00e7in, k\u00f6\u015feleri s\u00fcr\u00fckleyin; perspektif d\u00fczeltme de burada";
				case CMD_WARP: return L"B\u00fck ve e\u011f (B): yatay / dikey perspektif, e\u011fme, b\u00fckme, d\u00f6nd\u00fcrme";
			}
			return L"";
		}

		struct ToolbarItem { RECT R; int Id; std::wstring Text; bool On; bool Enabled; };

		// zoom buttons at the right of the status bar
		enum EZoomBtn { Z_OUT, Z_PERCENT, Z_IN, Z_FIT, Z_ONE, Z_COUNT };
		struct StatusButton { RECT R; int Id; };
		const wchar_t* StatusTip(int id) {
			switch (id) {
				case Z_OUT: return L"Uzakla\u015ft\u0131r (Ctrl+\u2212, fare tekerle\u011fi)";
				case Z_PERCENT: return L"Ekrana s\u0131\u011fd\u0131r";
				case Z_IN: return L"Yak\u0131nla\u015ft\u0131r (Ctrl++, fare tekerle\u011fi)";
				case Z_FIT: return L"Ekrana s\u0131\u011fd\u0131r (Ctrl+0)";
				case Z_ONE: return L"Ger\u00e7ek boyut, %100 (Ctrl+1)";
			}
			return L"";
		}


		struct PendingText {
			bool Active = false;
			bool Replace = false;     // replaces text of the image (erases the analysed text)
			bool EraseOnly = false;
			std::wstring Text;
			TextStyle Style;
			float X = 0, Y = 0;       // origin in image pixels
			TextAnalysis A;
			std::vector<FontMatch> Matches;
			int MatchSel = 0;
			RectI Box;                // drawn box of the preview
		};

		struct FoundItem { std::wstring Kind, Text; RectI Rect; };
	}

	class Editor {
	public:
		HWND m_hWnd = NULL;
		HWND m_hEdit = NULL;
		HFONT m_hEditFont = NULL;
		HBRUSH m_hEditBrush = NULL;
		COLORREF m_editBack = 0;
		Ui m_ui;
		bool m_bClosed = false;

		Image m_img;
		std::vector<Image> m_undo, m_redo;
		int m_version = 0;           // changes with every edit of m_img
		bool m_dirty = false;
		std::wstring m_title, m_path;

		// view
		float m_zoom = 1;
		float m_panX = 0, m_panY = 0;   // image origin inside the canvas
		bool m_fit = true;
		RECT m_canvas = {}, m_panelRect = {}, m_toolbar = {}, m_statusRect = {};
		std::vector<ToolbarItem> m_items;
		int m_hoverItem = -1, m_pressedItem = -1;

		// crop and transform session (panel "Goruntu"): polygon crop, perspective crop, bend / shear / perspective
		enum EXf { XF_NONE, XF_POLY, XF_PERSP, XF_WARP };
		int m_xf = XF_NONE;
		std::vector<PointF2> m_xfPts;      // corners in image pixels
		int m_xfCorners = 4;
		int m_xfFill = 0;                  // outside the polygon: 0 transparent, 1 white, 2 black
		int m_xfDrag = -1;                 // dragged corner, -2 the whole polygon
		float m_xfGrabX = 0, m_xfGrabY = 0;
		WarpParams m_warp;
		Image m_warpPreview;
		bool m_warpDirty = true;

		int m_tool = T_RECT;
		int m_panel = P_ADJUST;

		// selection
		Mask m_sel;
		std::vector<std::pair<float, float>> m_selOutline;
		bool m_hasSel = false;
		int m_antsPhase = 0;

		// mouse
		bool m_dragging = false, m_panning = false, m_movingText = false;
		bool m_spaceDown = false;
		POINT m_downScreen = {};
		float m_downX = 0, m_downY = 0, m_curX = 0, m_curY = 0;
		std::vector<std::pair<float, float>> m_stroke;
		float m_panStartX = 0, m_panStartY = 0;
		float m_textGrabX = 0, m_textGrabY = 0;

		// adjustments
		AdjustParams m_adj;
		Image m_previewBase, m_preview;
		int m_previewVersion = -1;
		bool m_previewDirty = true;
		int m_curveChannel = 0, m_curveDrag = -1, m_hslBand = 0, m_balRange = 1;
		bool m_secLight = true, m_secColor = true, m_secHsl = false, m_secCurve = false, m_secLevels = false, m_secBalance = false, m_secDetail = false, m_secEffects = false;
		std::vector<unsigned> m_hist[4];
		int m_histVersion = -1;

		// drawing
		uint32_t m_drawColor = 0xFFE53935;
		float m_drawWidth = 4;
		bool m_drawFill = false;

		// selection actions
		float m_blurAmount = 12, m_pixelBlock = 12;
		uint32_t m_fillColor = 0xFFFFFFFF;
		float m_resizePercent = 100;

		// text
		PendingText m_text;
		Image m_textPreview;
		int m_textPreviewKey = -1;
		bool m_updatingEdit = false;
		TextStyle m_lastStyle;

		// find
		std::vector<Region> m_regions;
		int m_regionsVersion = -1, m_regionHover = -1, m_regionSel = -1;
		std::vector<FoundItem> m_found;
		std::wstring m_ocrText;
		std::wstring m_status;

		// display cache
		Gdiplus::Bitmap* m_dispBmp = nullptr;
		int m_dispKey = -1;
		float m_dispScale = 1;          // display image width / m_img width
		Image m_viewImg;
		Gdiplus::Bitmap* m_viewBmp = nullptr;
		float m_viewZoom = -1;
		int m_viewKey = -1;
		int m_dispSerial = 0;           // increments with every new display image
		Gdiplus::Bitmap* m_backBuffer = nullptr;

		~Editor() {
			delete m_dispBmp; delete m_viewBmp; delete m_backBuffer;
			if (m_hEditFont) DeleteObject(m_hEditFont);
			if (m_hEditBrush) DeleteObject(m_hEditBrush);
		}

		// ---------------------------------------------------------------- helpers

		int S(int v) const { return Dpi(m_hWnd, v); }

		void SetImage(const Image& img, bool bNewDocument) {
			m_img = img;
			if (bNewDocument) { m_undo.clear(); m_redo.clear(); m_dirty = false; m_fit = true; m_path.clear(); }
			ClearSelection();
			m_adj = AdjustParams();
			m_text = PendingText();
			ShowEdit(false);
			m_found.clear();
			m_regions.clear();
			m_regionSel = m_regionHover = -1;
			Changed();
		}

		void Changed() {
			m_version++;
			m_previewDirty = true;
			InvalidateRect(m_hWnd, NULL, FALSE);
		}

		void PushUndo() {
			m_undo.push_back(m_img);
			size_t total = 0;
			for (const Image& u : m_undo) total += u.Px.size() * 4;
			while (m_undo.size() > 1 && (m_undo.size() > 40 || total > 1500ull * 1024 * 1024)) { total -= m_undo.front().Px.size() * 4; m_undo.erase(m_undo.begin()); }
			m_redo.clear();
			m_dirty = true;
		}

		void Undo() {
			CommitOrCancelPending(false);
			if (m_undo.empty()) return;
			m_redo.push_back(m_img);
			Image prev = m_undo.back();
			m_undo.pop_back();
			bool sameSize = prev.W == m_img.W && prev.H == m_img.H;
			m_img = prev;
			if (!sameSize) { ClearSelection(); m_fit = true; }
			m_dirty = true;
			Changed();
		}

		void Redo() {
			CommitOrCancelPending(false);
			if (m_redo.empty()) return;
			m_undo.push_back(m_img);
			Image next = m_redo.back();
			m_redo.pop_back();
			bool sameSize = next.W == m_img.W && next.H == m_img.H;
			m_img = next;
			if (!sameSize) { ClearSelection(); m_fit = true; }
			m_dirty = true;
			Changed();
		}

		void Status(const std::wstring& s) { m_status = s; InvalidateRect(m_hWnd, &m_statusRect, FALSE); }

		void ClearSelection() {
			m_hasSel = false;
			m_sel = Mask();
			m_selOutline.clear();
			m_regionSel = -1;
			InvalidateRect(m_hWnd, NULL, FALSE);
		}

		void SetSelection(const Mask& m, const std::vector<std::pair<float, float>>& outline) {
			m_sel = m;
			m_selOutline = outline;
			m_hasSel = !m.Bounds().Empty();
			// pending adjustments stay in view (they then apply to the selection), else the selection actions are shown
			if (m_hasSel && m_panel != P_FIND && !(m_panel == P_ADJUST && !m_adj.IsIdentity())) m_panel = P_SELECTION;
			m_previewDirty = true;
			InvalidateRect(m_hWnd, NULL, FALSE);
		}

		static std::vector<std::pair<float, float>> RectOutline(const RectI& r) {
			return { { (float)r.X, (float)r.Y }, { (float)r.Right(), (float)r.Y }, { (float)r.Right(), (float)r.Bottom() }, { (float)r.X, (float)r.Bottom() } };
		}
		static std::vector<std::pair<float, float>> EllipseOutline(const RectI& r) {
			std::vector<std::pair<float, float>> pts;
			for (int i = 0; i < 72; i++) {
				double a = i * 3.14159265358979 * 2 / 72;
				pts.push_back({ (float)(r.X + r.W / 2.0 + std::cos(a) * r.W / 2.0), (float)(r.Y + r.H / 2.0 + std::sin(a) * r.H / 2.0) });
			}
			return pts;
		}

		void SelectRect(const RectI& r) {
			RectI c = r.Intersect(RectI(0, 0, m_img.W, m_img.H));
			if (c.Empty()) { ClearSelection(); return; }
			SetSelection(RectMask(m_img.W, m_img.H, c), RectOutline(c));
		}

		RectI SelBounds() const { return m_hasSel ? m_sel.Bounds() : RectI(0, 0, m_img.W, m_img.H); }

		bool IsRectSelection() const {
			if (!m_hasSel) return true;
			RectI b = m_sel.Bounds();
			for (int y = b.Y; y < b.Bottom(); y += std::max(1, b.H / 16))
				for (int x = b.X; x < b.Right(); x += std::max(1, b.W / 16))
					if (m_sel.At(x, y) < 250) return false;
			return m_sel.At(b.X, b.Y) > 250 && m_sel.At(b.Right() - 1, b.Bottom() - 1) > 250;
		}

		Image SelectedImage() const {
			if (!m_hasSel) return m_img;
			if (IsRectSelection()) return Crop(m_img, m_sel.Bounds());
			return ExtractMasked(m_img, m_sel);
		}

		// ---------------------------------------------------------------- view

		void Layout() {
			RECT rc;
			GetClientRect(m_hWnd, &rc);
			int tb = S(46), sb = S(24), pw = S(330);
			m_toolbar = { 0, 0, rc.right, tb };
			m_statusRect = { 0, rc.bottom - sb, rc.right, rc.bottom };
			m_panelRect = { rc.right - pw, tb, rc.right, rc.bottom - sb };
			m_canvas = { 0, tb, rc.right - pw, rc.bottom - sb };
		}

		void FitView() {
			if (m_img.Empty()) return;
			float cw = (float)(m_canvas.right - m_canvas.left - S(24)), ch = (float)(m_canvas.bottom - m_canvas.top - S(24));
			m_zoom = std::min(1.0f, std::min(cw / m_img.W, ch / m_img.H));
			if (m_zoom <= 0) m_zoom = 1;
			m_panX = (m_canvas.right - m_canvas.left - m_img.W * m_zoom) / 2;
			m_panY = (m_canvas.bottom - m_canvas.top - m_img.H * m_zoom) / 2;
		}

		void ZoomAt(float factor, int sx, int sy) {
			float ix, iy;
			ScreenToImage(sx, sy, ix, iy);
			float nz = std::min(32.0f, std::max(0.02f, m_zoom * factor));
			m_panX = sx - m_canvas.left - ix * nz;
			m_panY = sy - m_canvas.top - iy * nz;
			m_zoom = nz;
			m_fit = false;
			InvalidateRect(m_hWnd, NULL, FALSE);
		}

		void SetZoom100() {
			float cx = (m_canvas.left + m_canvas.right) / 2.0f, cy = (m_canvas.top + m_canvas.bottom) / 2.0f;
			ZoomAt(1.0f / m_zoom, (int)cx, (int)cy);
		}

		void ScreenToImage(int sx, int sy, float& ix, float& iy) const {
			ix = (sx - m_canvas.left - m_panX) / m_zoom;
			iy = (sy - m_canvas.top - m_panY) / m_zoom;
		}
		Gdiplus::PointF ImageToScreen(float ix, float iy) const {
			return Gdiplus::PointF(m_canvas.left + m_panX + ix * m_zoom, m_canvas.top + m_panY + iy * m_zoom);
		}
		bool InCanvas(int x, int y) const { return x >= m_canvas.left && x < m_canvas.right && y >= m_canvas.top && y < m_canvas.bottom; }

		// the image shown: adjustments preview, text preview or the image itself
		const Image& DisplayImage(float& scale, int& key) {
			scale = 1;
			if (m_xf == XF_WARP && !m_warp.IsIdentity() && !m_img.Empty()) {
				// live preview of the transform on the reduced copy (as the adjustments)
				if (m_previewVersion != m_version || m_previewBase.Empty()) {
					float s = std::min(1.0f, 1600.0f / std::max(m_img.W, m_img.H));
					m_previewBase = s < 1 ? Scale(m_img, std::max(1, (int)(m_img.W * s)), std::max(1, (int)(m_img.H * s))) : m_img;
					m_previewVersion = m_version;
					m_warpDirty = true;
				}
				if (m_warpDirty) { m_warpPreview = ApplyWarp(m_previewBase, m_warp); m_warpDirty = false; m_dispSerial++; }
				scale = (float)m_warpPreview.W / m_img.W;
				key = m_dispSerial;
				return m_warpPreview;
			}
			if (m_text.Active) {
				int k = m_version * 7919 + (int)std::hash<std::wstring>()(m_text.Text + m_text.Style.Font) % 100000 + (int)(m_text.Style.SizePx * 13) +
					(int)(m_text.X * 31) + (int)(m_text.Y * 17) + (int)m_text.Style.Color + m_text.Style.Bold * 3 + m_text.Style.Italic * 5 +
					m_text.Style.Underline * 11 + m_text.EraseOnly * 101 + (int)m_text.Style.Outline + (int)m_text.Style.Background + m_text.Style.Shadow * 23 + m_text.Style.Strikeout * 29;
				if (k != m_textPreviewKey || m_textPreview.Empty()) {
					m_textPreview = m_img;
					if (m_text.Replace) EraseText(m_textPreview, m_text.A);
					m_text.Box = RectI((int)m_text.X, (int)m_text.Y, S(40), (int)m_text.Style.SizePx);
					if (!m_text.EraseOnly && !Trim(m_text.Text).empty()) m_text.Box = DrawText(m_textPreview, m_text.Text, m_text.Style, m_text.X, m_text.Y);
					m_textPreviewKey = k;
					m_dispSerial++;
				}
				key = m_dispSerial;
				return m_textPreview;
			}
			if (!m_adj.IsIdentity()) {
				if (m_previewVersion != m_version || m_previewBase.Empty()) {
					float s = std::min(1.0f, 1600.0f / std::max(m_img.W, m_img.H));
					m_previewBase = s < 1 ? Scale(m_img, std::max(1, (int)(m_img.W * s)), std::max(1, (int)(m_img.H * s))) : m_img;
					m_previewVersion = m_version;
					m_previewDirty = true;
				}
				if (m_previewDirty) {
					Mask sm;
					if (m_hasSel) {
						sm = Mask(m_previewBase.W, m_previewBase.H);
						for (int y = 0; y < sm.H; y++) for (int x = 0; x < sm.W; x++)
							sm.At(x, y) = m_sel.At(std::min(m_img.W - 1, x * m_img.W / sm.W), std::min(m_img.H - 1, y * m_img.H / sm.H));
					}
					m_preview = ApplyAdjust(m_previewBase, m_adj, m_img.W, m_hasSel ? &sm : nullptr);
					m_previewDirty = false;
					m_dispSerial++;
				}
				scale = (float)m_preview.W / m_img.W;
				key = m_dispSerial;
				return m_preview;
			}
			static int s_lastVersion = -1;
			(void)s_lastVersion;
			key = -1000000 - m_version;
			return m_img;
		}

		void DrawCanvas(Gdiplus::Graphics& g) {
			Gdiplus::SolidBrush bg(Theme::Canvas);
			Gdiplus::RectF canvas((float)m_canvas.left, (float)m_canvas.top, (float)(m_canvas.right - m_canvas.left), (float)(m_canvas.bottom - m_canvas.top));
			g.FillRectangle(&bg, canvas);
			if (m_img.Empty()) {
				m_ui.DrawTextIn(L"G\u00f6r\u00fcnt\u00fc a\u00e7\u0131n (Ctrl+O), yap\u0131\u015ft\u0131r\u0131n (Ctrl+V) veya buraya s\u00fcr\u00fckleyin", canvas, m_ui.Font(), Theme::Dim, 1);
				return;
			}
			if (m_fit) FitView();
			g.SetClip(canvas);
			Gdiplus::PointF o = ImageToScreen(0, 0);
			Gdiplus::RectF dest(o.X, o.Y, m_img.W * m_zoom, m_img.H * m_zoom);
			// checker board for transparent pixels
			{
				Gdiplus::RectF vis = dest;
				vis.Intersect(canvas);
				Gdiplus::SolidBrush c1(Gdiplus::Color(255, 205, 205, 205)), c2(Gdiplus::Color(255, 245, 245, 245));
				g.FillRectangle(&c2, vis);
				float cs = (float)S(8);
				for (float y = vis.Y; y < vis.Y + vis.Height; y += cs)
					for (float x = vis.X; x < vis.X + vis.Width; x += cs)
						if (((int)((x - dest.X) / cs) + (int)((y - dest.Y) / cs)) & 1)
							g.FillRectangle(&c1, x, y, std::min(cs, vis.X + vis.Width - x), std::min(cs, vis.Y + vis.Height - y));
			}
			float scale; int key;
			const Image& disp = DisplayImage(scale, key);
			if (key != m_dispKey || !m_dispBmp) {
				delete m_dispBmp;
				m_dispBmp = ToBitmap(disp);
				m_dispKey = key;
				m_dispScale = scale;
				m_viewZoom = -1;
			}
			float pz = m_zoom / m_dispScale; // screen pixels per display pixel
			if (pz < 0.95f) {
				// prescaled copy for a sharp and fast reduced view
				if (m_viewZoom != m_zoom || m_viewKey != m_dispKey || !m_viewBmp) {
					int vw = std::max(1, (int)std::lround(disp.W * pz)), vh = std::max(1, (int)std::lround(disp.H * pz));
					m_viewImg = Scale(disp, vw, vh);
					delete m_viewBmp;
					m_viewBmp = ToBitmap(m_viewImg);
					m_viewZoom = m_zoom;
					m_viewKey = m_dispKey;
				}
				g.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
				g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
				g.DrawImage(m_viewBmp, Gdiplus::RectF(std::round(dest.X), std::round(dest.Y), (float)m_viewImg.W, (float)m_viewImg.H),
					0, 0, (float)m_viewImg.W, (float)m_viewImg.H, Gdiplus::UnitPixel);
			} else {
				// only the visible part of the image
				Gdiplus::RectF vis = dest;
				vis.Intersect(canvas);
				if (vis.Width > 0 && vis.Height > 0) {
					float sx = (vis.X - dest.X) / pz, sy = (vis.Y - dest.Y) / pz, sw = vis.Width / pz, sh = vis.Height / pz;
					g.SetInterpolationMode(pz >= 2 ? Gdiplus::InterpolationModeNearestNeighbor : Gdiplus::InterpolationModeBilinear);
					g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
					g.DrawImage(m_dispBmp, vis, sx, sy, sw, sh, Gdiplus::UnitPixel);
				}
			}
			g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeDefault);
			g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
			DrawOverlays(g);
			g.ResetClip();
		}

		void DrawPolyline(Gdiplus::Graphics& g, const std::vector<std::pair<float, float>>& pts, bool bClosed, bool bAnts) {
			if (pts.size() < 2) return;
			std::vector<Gdiplus::PointF> sp;
			for (auto& p : pts) sp.push_back(ImageToScreen(p.first, p.second));
			Gdiplus::Pen black(Gdiplus::Color(255, 0, 0, 0), 1.5f);
			Gdiplus::Pen white(Gdiplus::Color(255, 255, 255, 255), 1.5f);
			if (bAnts) {
				Gdiplus::REAL dash[2] = { 4, 4 };
				white.SetDashPattern(dash, 2);
				white.SetDashOffset((Gdiplus::REAL)m_antsPhase);
			}
			if (bClosed) { g.DrawPolygon(&black, sp.data(), (INT)sp.size()); g.DrawPolygon(&white, sp.data(), (INT)sp.size()); }
			else { g.DrawLines(&black, sp.data(), (INT)sp.size()); g.DrawLines(&white, sp.data(), (INT)sp.size()); }
		}

		Gdiplus::Color KindColor(ERegionKind k) {
			switch (k) {
				case REGION_PHOTO: return Gdiplus::Color(255, 255, 160, 0);
				case REGION_TABLE: return Gdiplus::Color(255, 230, 60, 60);
				case REGION_DIAGRAM: return Gdiplus::Color(255, 70, 140, 255);
				default: return Gdiplus::Color(255, 60, 190, 100);
			}
		}

		void DrawOverlays(Gdiplus::Graphics& g) {
			// smart regions
			if (m_tool == T_SMART || m_panel == P_FIND) {
				for (int i = 0; i < (int)m_regions.size(); i++) {
					const Region& r = m_regions[i];
					Gdiplus::PointF a = ImageToScreen((float)r.Rect.X, (float)r.Rect.Y), b = ImageToScreen((float)r.Rect.Right(), (float)r.Rect.Bottom());
					Gdiplus::Color c = KindColor(r.Kind);
					bool hot = i == m_regionHover || i == m_regionSel;
					if (hot) { Gdiplus::SolidBrush f(Gdiplus::Color(50, c.GetR(), c.GetG(), c.GetB())); g.FillRectangle(&f, a.X, a.Y, b.X - a.X, b.Y - a.Y); }
					Gdiplus::Pen p(c, hot ? 3.0f : 1.5f);
					if (!hot) { Gdiplus::REAL d[2] = { 5, 3 }; p.SetDashPattern(d, 2); }
					g.DrawRectangle(&p, a.X, a.Y, b.X - a.X, b.Y - a.Y);
					// label
					std::wstring label = RegionKindName(r.Kind);
					Gdiplus::RectF lr(a.X, a.Y - S(18), (float)S(70), (float)S(18));
					if (lr.Y < m_canvas.top) lr.Y = a.Y;
					Gdiplus::SolidBrush lb(c);
					g.FillRectangle(&lb, lr);
					m_ui.DrawTextIn(label, lr, m_ui.SmallFont(), Gdiplus::Color(255, 255, 255, 255), 1);
				}
			}
			// found QR codes
			for (const FoundItem& f : m_found) {
				if (f.Rect.Empty()) continue;
				Gdiplus::PointF a = ImageToScreen((float)f.Rect.X, (float)f.Rect.Y), b = ImageToScreen((float)f.Rect.Right(), (float)f.Rect.Bottom());
				Gdiplus::Pen p(Gdiplus::Color(255, 200, 90, 255), 3);
				g.DrawRectangle(&p, a.X, a.Y, b.X - a.X, b.Y - a.Y);
			}
			// selection
			if (m_hasSel) DrawPolyline(g, m_selOutline, true, true);
			// pending text box
			if (m_text.Active) {
				Gdiplus::PointF a = ImageToScreen((float)m_text.Box.X - 3, (float)m_text.Box.Y - 3), b = ImageToScreen((float)m_text.Box.Right() + 3, (float)m_text.Box.Bottom() + 3);
				Gdiplus::Pen p(Theme::Accent, 1.5f);
				Gdiplus::REAL d[2] = { 3, 3 };
				p.SetDashPattern(d, 2);
				g.DrawRectangle(&p, a.X, a.Y, b.X - a.X, b.Y - a.Y);
			}
			// shape in progress
			if (m_dragging) {
				float x0 = std::min(m_downX, m_curX), y0 = std::min(m_downY, m_curY), x1 = std::max(m_downX, m_curX), y1 = std::max(m_downY, m_curY);
				RectI r((int)x0, (int)y0, (int)(x1 - x0), (int)(y1 - y0));
				if (m_tool == T_RECT || m_tool == T_REPLACE) DrawPolyline(g, RectOutline(ShapeRect()), true, false);
				else if (m_tool == T_ELLIPSE) DrawPolyline(g, EllipseOutline(ShapeRect()), true, false);
				else if (m_tool == T_LASSO) DrawPolyline(g, m_stroke, false, false);
				else if (m_tool == T_PEN || m_tool == T_ARROW || m_tool == T_BOX || m_tool == T_OVAL) {
					// live preview of the shape in its color
					Gdiplus::Matrix mtx(m_zoom, 0, 0, m_zoom, m_canvas.left + m_panX, m_canvas.top + m_panY);
					g.SetTransform(&mtx);
					DrawShape(g, true);
					g.ResetTransform();
				}
				(void)r;
			}
		}

		RectI ShapeRect() const {
			float x0 = m_downX, y0 = m_downY, x1 = m_curX, y1 = m_curY;
			if (GetKeyState(VK_SHIFT) < 0) {
				float d = std::max(std::fabs(x1 - x0), std::fabs(y1 - y0));
				x1 = x0 + (x1 >= x0 ? d : -d);
				y1 = y0 + (y1 >= y0 ? d : -d);
			}
			int l = (int)std::floor(std::min(x0, x1)), t = (int)std::floor(std::min(y0, y1));
			int r = (int)std::ceil(std::max(x0, x1)), b = (int)std::ceil(std::max(y0, y1));
			return RectI(l, t, r - l, b - t);
		}

		// draws the current drawing tool shape in image coordinates
		void DrawShape(Gdiplus::Graphics& g, bool) {
			g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
			Gdiplus::Color c(ChA(m_drawColor), ChR(m_drawColor), ChG(m_drawColor), ChB(m_drawColor));
			Gdiplus::Pen pen(c, m_drawWidth);
			pen.SetLineJoin(Gdiplus::LineJoinRound);
			pen.SetStartCap(Gdiplus::LineCapRound);
			pen.SetEndCap(Gdiplus::LineCapRound);
			RectI r = ShapeRect();
			if (m_tool == T_PEN && m_stroke.size() >= 2) {
				std::vector<Gdiplus::PointF> p;
				for (auto& s : m_stroke) p.push_back(Gdiplus::PointF(s.first, s.second));
				g.DrawLines(&pen, p.data(), (INT)p.size());
			} else if (m_tool == T_ARROW) {
				Gdiplus::AdjustableArrowCap cap(4, 4, TRUE);
				pen.SetCustomEndCap(&cap);
				g.DrawLine(&pen, m_downX, m_downY, m_curX, m_curY);
			} else if (m_tool == T_BOX) {
				if (m_drawFill) { Gdiplus::SolidBrush b(c); g.FillRectangle(&b, (float)r.X, (float)r.Y, (float)r.W, (float)r.H); }
				else g.DrawRectangle(&pen, (float)r.X, (float)r.Y, (float)r.W, (float)r.H);
			} else if (m_tool == T_OVAL) {
				if (m_drawFill) { Gdiplus::SolidBrush b(c); g.FillEllipse(&b, (float)r.X, (float)r.Y, (float)r.W, (float)r.H); }
				else g.DrawEllipse(&pen, (float)r.X, (float)r.Y, (float)r.W, (float)r.H);
			}
		}

		void CommitShape() {
			PushUndo();
			Gdiplus::Bitmap* bmp = ToBitmap(m_img);
			{
				Gdiplus::Graphics g(bmp);
				DrawShape(g, false);
			}
			m_img = FromBitmap(*bmp);
			delete bmp;
			Changed();
		}

		// ---------------------------------------------------------------- toolbar and status

		static bool IsLeftItem(int id) { return id < T_COUNT || id == CMD_CROP || id == CMD_WARP; }

		void BuildToolbar() {
			m_items.clear();
			int x = S(8), y = S(7), h = S(32);
			HDC dc = GetDC(m_hWnd);
			Gdiplus::Graphics g(dc);
			auto add = [&](int id, const std::wstring& text, bool on, bool enabled) {
				Gdiplus::RectF box;
				g.MeasureString(text.c_str(), -1, m_ui.Font(), Gdiplus::PointF(0, 0), &box);
				int w = (int)box.Width + S(18);
				m_items.push_back({ { x, y, x + w, y + h }, id, text, on, enabled });
				x += w + S(4);
			};
			for (int t = 0; t < T_COUNT; t++) {
				if (t == T_PEN || t == T_TEXT) x += S(10);
				add(t, ToolName(t), m_tool == t, true);
			}
			x += S(10);
			add(CMD_CROP, L"K\u0131rp", m_xf == XF_POLY || m_xf == XF_PERSP, !m_img.Empty());
			add(CMD_WARP, L"B\u00fck", m_xf == XF_WARP, !m_img.Empty());
			ReleaseDC(m_hWnd, dc);
			// right aligned commands
			int rx = m_toolbar.right - S(8);
			auto addRight = [&](int id, const std::wstring& text, bool enabled) {
				int w = (int)(text.size() * S(8)) + S(20);
				rx -= w;
				m_items.push_back({ { rx, y, rx + w, y + h }, id, text, false, enabled });
				rx -= S(4);
			};
			addRight(CMD_SAVE, L"Kaydet", !m_img.Empty());
			addRight(CMD_COPY, L"Kopyala", !m_img.Empty());
			addRight(CMD_REDO, L"\u21b7", !m_redo.empty());
			addRight(CMD_UNDO, L"\u21b6", !m_undo.empty() || m_text.Active || !m_adj.IsIdentity());
			// the tools must not run under the commands on narrow windows
			for (ToolbarItem& it : m_items) if (IsLeftItem(it.Id) && it.R.right > rx) it.Enabled = it.Enabled && false;
		}

		void DrawToolbar(Gdiplus::Graphics& g) {
			Gdiplus::SolidBrush bg(Theme::Toolbar);
			g.FillRectangle(&bg, (float)m_toolbar.left, (float)m_toolbar.top, (float)(m_toolbar.right - m_toolbar.left), (float)(m_toolbar.bottom - m_toolbar.top));
			BuildToolbar();
			for (int i = 0; i < (int)m_items.size(); i++) {
				const ToolbarItem& it = m_items[i];
				if (!it.Enabled && IsLeftItem(it.Id)) continue;
				Gdiplus::RectF r((float)it.R.left, (float)it.R.top, (float)(it.R.right - it.R.left), (float)(it.R.bottom - it.R.top));
				Gdiplus::GraphicsPath p;
				AddRoundRect(p, r, (float)S(5));
				Gdiplus::SolidBrush b(it.On ? Theme::ItemOn : (i == m_hoverItem && it.Enabled ? Theme::ItemHot : Theme::Item));
				g.FillPath(&b, &p);
				m_ui.DrawTextIn(it.Text, r, it.Id >= CMD_UNDO && it.Id <= CMD_REDO ? m_ui.BoldFont() : m_ui.Font(), !it.Enabled ? Theme::Dim : (it.On ? Theme::ItemOnText : Theme::Text), 1);
			}
		}

		std::vector<StatusButton> m_statusBtns;
		int m_hoverStatus = -1;

		void BuildStatusButtons() {
			m_statusBtns.clear();
			if (m_img.Empty()) return;
			int h = m_statusRect.bottom - m_statusRect.top;
			int y = m_statusRect.top + S(2), bh = h - S(4);
			int x = m_statusRect.right - S(6);
			const int widths[Z_COUNT] = { S(26), S(48), S(26), S(50), S(34) };
			for (int id = Z_COUNT - 1; id >= 0; id--) {
				x -= widths[id];
				m_statusBtns.push_back({ { x, y, x + widths[id], y + bh }, id });
				x -= S(2);
			}
		}

		void StatusCommand(int id) {
			int cx = (m_canvas.left + m_canvas.right) / 2, cy = (m_canvas.top + m_canvas.bottom) / 2;
			switch (id) {
				case Z_OUT: ZoomAt(0.8f, cx, cy); break;
				case Z_IN: ZoomAt(1.25f, cx, cy); break;
				case Z_PERCENT: case Z_FIT: m_fit = true; InvalidateRect(m_hWnd, NULL, FALSE); break;
				case Z_ONE: SetZoom100(); break;
			}
		}

		void DrawStatus(Gdiplus::Graphics& g) {
			Gdiplus::SolidBrush bg(Theme::Toolbar);
			Gdiplus::RectF r((float)m_statusRect.left, (float)m_statusRect.top, (float)(m_statusRect.right - m_statusRect.left), (float)(m_statusRect.bottom - m_statusRect.top));
			g.FillRectangle(&bg, r);
			BuildStatusButtons();
			float infoRight = r.X + r.Width - S(10);
			for (int i = 0; i < (int)m_statusBtns.size(); i++) {
				const StatusButton& b = m_statusBtns[i];
				Gdiplus::RectF br((float)b.R.left, (float)b.R.top, (float)(b.R.right - b.R.left), (float)(b.R.bottom - b.R.top));
				if (i == m_hoverStatus) {
					Gdiplus::GraphicsPath p;
					AddRoundRect(p, br, (float)S(4));
					Gdiplus::SolidBrush hb(Theme::ItemHot);
					g.FillPath(&hb, &p);
				}
				wchar_t text[32];
				switch (b.Id) {
					case Z_OUT: wcscpy_s(text, L"\u2212"); break;
					case Z_IN: wcscpy_s(text, L"+"); break;
					case Z_PERCENT: swprintf(text, 32, L"%d%%", (int)std::lround(m_zoom * 100)); break;
					case Z_FIT: wcscpy_s(text, L"S\u0131\u011fd\u0131r"); break;
					default: wcscpy_s(text, L"1:1"); break;
				}
				m_ui.DrawTextIn(text, br, b.Id == Z_OUT || b.Id == Z_IN ? m_ui.Font() : m_ui.SmallFont(), b.Id == Z_PERCENT ? Theme::Text : Theme::Dim, 1);
				infoRight = std::min(infoRight, br.X - S(10));
			}
			wchar_t info[128];
			if (m_img.Empty()) info[0] = 0;
			else if (m_hasSel) { RectI b = m_sel.Bounds(); swprintf(info, 128, L"%d \u00d7 %d   se\u00e7im %d \u00d7 %d", m_img.W, m_img.H, b.W, b.H); }
			else swprintf(info, 128, L"%d \u00d7 %d", m_img.W, m_img.H);
			// the hint under the mouse first, then messages, then the current tool
			std::wstring left;
			if (m_hoverStatus >= 0 && m_hoverStatus < (int)m_statusBtns.size()) left = StatusTip(m_statusBtns[m_hoverStatus].Id);
			else if (m_hoverItem >= 0 && m_hoverItem < (int)m_items.size()) {
				int id = m_items[m_hoverItem].Id;
				left = id < T_COUNT ? ToolTip(id) : CommandTip(id);
			}
			if (left.empty()) left = m_status;
			if (left.empty()) left = ToolTip(m_tool);
			m_ui.DrawTextIn(left, Gdiplus::RectF(r.X + S(10), r.Y, std::max(0.0f, infoRight - r.X - S(160)), r.Height), m_ui.SmallFont(), Theme::Dim, 0);
			m_ui.DrawTextIn(info, Gdiplus::RectF(r.X, r.Y, infoRight - r.X, r.Height), m_ui.SmallFont(), Theme::Dim, 2);
		}

		// ---------------------------------------------------------------- panel

		Gdiplus::RectF PanelArea() const {
			return Gdiplus::RectF((float)m_panelRect.left, (float)m_panelRect.top, (float)(m_panelRect.right - m_panelRect.left), (float)(m_panelRect.bottom - m_panelRect.top));
		}

		void RunPanel(Ui::EPass pass, Gdiplus::Graphics* g, int mx, int my) {
			m_ui.Wnd = m_hWnd;
			m_ui.Scale = S(100) / 100.0f;
			m_ui.Begin(pass, g, PanelArea(), mx, my);
			int tab = m_ui.ButtonRow("tabs", { L"Ayarlar", L"Se\u00e7im", L"Yaz\u0131", L"Bul", L"G\u00f6r\u00fcnt\u00fc" },
				m_panel == P_DRAW ? -1 : m_panel);
			if (tab >= 0) SwitchPanel(tab);
			m_ui.Space(4);
			bool bEditShown = false;
			if (m_img.Empty() && m_panel != P_IMAGE) {
				m_ui.Label(L"Hen\u00fcz g\u00f6r\u00fcnt\u00fc yok.", true);
				if (m_ui.Button("open0", L"G\u00f6r\u00fcnt\u00fc a\u00e7...")) OpenFile();
				if (m_ui.Button("paste0", L"Panodan yap\u0131\u015ft\u0131r")) Paste();
			} else {
				switch (m_panel) {
					case P_ADJUST: PanelAdjust(); break;
					case P_SELECTION: PanelSelection(); break;
					case P_TEXT: bEditShown = PanelText(); break;
					case P_FIND: PanelFind(); break;
					case P_IMAGE: PanelImage(); break;
					case P_DRAW: PanelDraw(); break;
				}
			}
			m_ui.End();
			if (pass == Ui::PASS_PAINT && !bEditShown) ShowEdit(false);
			// keep the scroll position valid
			float maxScroll = std::max(0.0f, m_ui.ContentHeight - m_ui.Area.Height);
			if (m_ui.ScrollY > maxScroll) m_ui.ScrollY = maxScroll;
			if (pass != Ui::PASS_PAINT && (m_ui.Changed() || pass == Ui::PASS_UP || pass == Ui::PASS_DOWN)) InvalidateRect(m_hWnd, NULL, FALSE);
		}

		void SwitchPanel(int p) {
			if (p == m_panel) return;
			if (m_panel == P_ADJUST && p != P_ADJUST && !m_adj.IsIdentity()) {
				int r = MessageBoxW(m_hWnd, L"Ayarlar hen\u00fcz uygulanmad\u0131. Uygulans\u0131n m\u0131?", L"Lucid Viewer", MB_YESNOCANCEL | MB_ICONQUESTION);
				if (r == IDCANCEL) return;
				if (r == IDYES) ApplyAdjustments(); else { m_adj = AdjustParams(); m_previewDirty = true; }
			}
			if (m_panel == P_TEXT && p != P_TEXT && m_text.Active) CommitOrCancelPending(true);
			if (p != P_IMAGE && m_xf != XF_NONE) CancelXf();
			m_panel = p;
			m_ui.ScrollY = 0;
			if (p == P_FIND) EnsureRegions();
			InvalidateRect(m_hWnd, NULL, FALSE);
		}

		// sliders with a stable id from their pointer
		bool Sl(const wchar_t* text, float& v, float vmin, float vmax, float vdef = 0, int dec = 0, const wchar_t* unit = L"") {
			char id[32];
			snprintf(id, sizeof(id), "s%p", (void*)&v);
			bool b = m_ui.Slider(id, text, v, vmin, vmax, vdef, dec, unit);
			if (b) { m_previewDirty = true; }
			return b;
		}

		void PanelAdjust() {
			if (m_hasSel) m_ui.Label(L"Ayarlar yaln\u0131zca se\u00e7ili alana uygulan\u0131r.", true);
			int r = m_ui.ButtonRow("adjtop", { L"Otomatik", L"S\u0131f\u0131rla", L"Uygula" });
			if (r == 0) { AutoAdjust(m_previewBase.Empty() ? m_img : m_previewBase, m_adj); m_previewDirty = true; }
			if (r == 1) { m_adj = AdjustParams(); m_previewDirty = true; }
			if (r == 2) ApplyAdjustments();

			m_ui.Section("secLight", L"I\u015f\u0131k", m_secLight);
			if (m_secLight) {
				Sl(L"Pozlama", m_adj.Exposure, -4, 4, 0, 2, L" EV");
				Sl(L"Parlakl\u0131k", m_adj.Brightness, -100, 100);
				Sl(L"Kontrast", m_adj.Contrast, -100, 100);
				Sl(L"Vurgular", m_adj.Highlights, -100, 100);
				Sl(L"G\u00f6lgeler", m_adj.Shadows, -100, 100);
				Sl(L"Beyazlar", m_adj.Whites, -100, 100);
				Sl(L"Siyahlar", m_adj.Blacks, -100, 100);
				Sl(L"Orta tonlar", m_adj.Gamma, -100, 100);
			}
			m_ui.Section("secColor", L"Renk", m_secColor);
			if (m_secColor) {
				Sl(L"S\u0131cakl\u0131k", m_adj.Temperature, -100, 100);
				Sl(L"Renk tonu (ye\u015fil-eflatun)", m_adj.Tint, -100, 100);
				Sl(L"Canl\u0131l\u0131k", m_adj.Vibrance, -100, 100);
				Sl(L"Doygunluk", m_adj.Saturation, -100, 100);
				Sl(L"Ton kayd\u0131rma", m_adj.Hue, -180, 180, 0, 0, L"\u00b0");
			}
			m_ui.Section("secHsl", L"HSL / Renk kar\u0131\u015f\u0131m\u0131", m_secHsl);
			if (m_secHsl) {
				int b = m_ui.ButtonRow("hslband", { L"K\u0131r", L"Tur", L"Sar", L"Ye\u015f", L"Cam", L"Mav", L"Mor", L"Pem" }, m_hslBand);
				if (b >= 0) m_hslBand = b;
				static const wchar_t* names[HSL_COUNT] = { L"K\u0131rm\u0131z\u0131", L"Turuncu", L"Sar\u0131", L"Ye\u015fil", L"Camg\u00f6be\u011fi", L"Mavi", L"Mor", L"Pembe" };
				m_ui.Label(names[m_hslBand], true);
				Sl(L"Ton", m_adj.HslHue[m_hslBand], -100, 100);
				Sl(L"Doygunluk", m_adj.HslSat[m_hslBand], -100, 100);
				Sl(L"Parlakl\u0131k", m_adj.HslLum[m_hslBand], -100, 100);
			}
			m_ui.Section("secCurve", L"E\u011friler", m_secCurve);
			if (m_secCurve) {
				int c = m_ui.ButtonRow("curvech", { L"RGB", L"K", L"Y", L"M" }, m_curveChannel);
				if (c >= 0) m_curveChannel = c;
				CurveWidget();
				m_ui.Label(L"T\u0131klay\u0131n: nokta ekle, s\u00fcr\u00fckleyin: ta\u015f\u0131, \u00e7ift t\u0131k: sil", true);
				if (m_ui.Button("curvereset", L"E\u011friyi s\u0131f\u0131rla")) { CurveRef().clear(); m_previewDirty = true; m_ui.MarkChanged(); }
			}
			m_ui.Section("secLevels", L"Seviyeler", m_secLevels);
			if (m_secLevels) {
				HistogramWidget();
				Sl(L"Giri\u015f siyah", m_adj.LevelInBlack, 0, 254, 0);
				Sl(L"Giri\u015f beyaz", m_adj.LevelInWhite, 1, 255, 255);
				Sl(L"Orta ton (gama)", m_adj.LevelGamma, 0.1f, 3.0f, 1.0f, 2);
				Sl(L"\u00c7\u0131k\u0131\u015f siyah", m_adj.LevelOutBlack, 0, 255, 0);
				Sl(L"\u00c7\u0131k\u0131\u015f beyaz", m_adj.LevelOutWhite, 0, 255, 255);
			}
			m_ui.Section("secBal", L"Renk dengesi", m_secBalance);
			if (m_secBalance) {
				int b = m_ui.ButtonRow("balrange", { L"G\u00f6lgeler", L"Orta tonlar", L"Vurgular" }, m_balRange);
				if (b >= 0) m_balRange = b;
				float* bal = m_balRange == 0 ? m_adj.BalShadows : m_balRange == 1 ? m_adj.BalMidtones : m_adj.BalHighlights;
				Sl(L"Camg\u00f6be\u011fi \u2194 K\u0131rm\u0131z\u0131", bal[0], -100, 100);
				Sl(L"Eflatun \u2194 Ye\u015fil", bal[1], -100, 100);
				Sl(L"Sar\u0131 \u2194 Mavi", bal[2], -100, 100);
			}
			m_ui.Section("secDetail", L"Detay", m_secDetail);
			if (m_secDetail) {
				Sl(L"Netlik (yerel kontrast)", m_adj.Clarity, -100, 100);
				Sl(L"Keskinlik", m_adj.Sharpness, 0, 100);
				Sl(L"Keskinlik yar\u0131\u00e7ap\u0131", m_adj.SharpRadius, 0.5f, 5, 1.0f, 1, L" px");
				Sl(L"G\u00fcr\u00fclt\u00fc azaltma", m_adj.NoiseReduction, 0, 100);
				Sl(L"Pus giderme", m_adj.Dehaze, -100, 100);
				Sl(L"Bulan\u0131kl\u0131k", m_adj.Blur, 0, 100);
			}
			m_ui.Section("secFx", L"Efektler", m_secEffects);
			if (m_secEffects) {
				int e = m_ui.ButtonRow("effect", { L"Yok", L"Siyah-beyaz", L"Sepya", L"Negatif" }, m_adj.Effect);
				if (e >= 0) { m_adj.Effect = e; m_previewDirty = true; m_ui.MarkChanged(); }
				Sl(L"Vinyet", m_adj.Vignette, -100, 100);
				Sl(L"Gren", m_adj.Grain, 0, 100);
				float post = (float)m_adj.Posterize, thr = (float)m_adj.Threshold;
				if (Sl(L"Posterle\u015ftir (seviye)", post, 0, 32, 0)) m_adj.Posterize = (int)post == 1 ? 2 : (int)post;
				if (Sl(L"E\u015fik", thr, 0, 255, 0)) m_adj.Threshold = (int)thr;
				Sl(L"Opakl\u0131k", m_adj.Opacity, 0, 100, 100, 0, L"%");
			}
			m_ui.Space(8);
			if (!m_adj.IsIdentity() && m_ui.Button("apply2", L"Uygula")) ApplyAdjustments();
		}

		std::vector<CurvePoint>& CurveRef() {
			return m_curveChannel == 1 ? m_adj.CurveR : m_curveChannel == 2 ? m_adj.CurveG : m_curveChannel == 3 ? m_adj.CurveB : m_adj.Curve;
		}

		void CurveWidget() {
			Gdiplus::RectF r = m_ui.Reserve(220);
			float side = std::min(r.Width, r.Height);
			Gdiplus::RectF box(r.X + (r.Width - side) / 2, r.Y, side, side);
			std::vector<CurvePoint>& pts = CurveRef();
			auto toScreen = [&](float x, float y) { return Gdiplus::PointF(box.X + x * box.Width, box.Y + (1 - y) * box.Height); };
			if (m_ui.IsPaint()) {
				Gdiplus::Graphics* g = m_ui.G();
				Gdiplus::SolidBrush bg(Theme::Canvas);
				g->FillRectangle(&bg, box);
				EnsureHistogram();
				int ch = m_curveChannel;
				unsigned mx = 1;
				for (unsigned v : m_hist[ch]) mx = std::max(mx, v);
				Gdiplus::SolidBrush hb(Gdiplus::Color(60, 200, 200, 200));
				for (int i = 0; i < 256; i++) {
					float h = std::sqrt((float)m_hist[ch][i] / mx) * box.Height;
					g->FillRectangle(&hb, box.X + i * box.Width / 256, box.Y + box.Height - h, box.Width / 256 + 0.5f, h);
				}
				Gdiplus::Pen grid(Theme::Border, 1);
				for (int i = 1; i < 4; i++) {
					g->DrawLine(&grid, box.X + box.Width * i / 4, box.Y, box.X + box.Width * i / 4, box.Y + box.Height);
					g->DrawLine(&grid, box.X, box.Y + box.Height * i / 4, box.X + box.Width, box.Y + box.Height * i / 4);
				}
				Gdiplus::Color cc = ch == 1 ? Gdiplus::Color(255, 240, 80, 80) : ch == 2 ? Gdiplus::Color(255, 80, 220, 110) : ch == 3 ? Gdiplus::Color(255, 90, 140, 255) : Theme::Text;
				Gdiplus::Pen cp(cc, 2);
				std::vector<Gdiplus::PointF> line;
				for (int i = 0; i <= 64; i++) { float x = i / 64.0f; line.push_back(toScreen(x, pts.size() >= 2 ? EvalCurve(pts, x) : x)); }
				g->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
				g->DrawLines(&cp, line.data(), (INT)line.size());
				Gdiplus::SolidBrush pb(cc);
				for (const CurvePoint& p : pts) { Gdiplus::PointF s = toScreen(p.X, p.Y); g->FillEllipse(&pb, s.X - 5, s.Y - 5, 10.0f, 10.0f); }
				return;
			}
			float mx = (m_ui.MouseX() - box.X) / box.Width, my = 1 - (m_ui.MouseY() - box.Y) / box.Height;
			mx = std::min(1.0f, std::max(0.0f, mx)); my = std::min(1.0f, std::max(0.0f, my));
			auto ensureEnds = [&]() {
				if (pts.size() < 2) { pts.clear(); pts.push_back({ 0, 0 }); pts.push_back({ 1, 1 }); }
			};
			auto nearest = [&]() {
				int best = -1; float bd = 12.0f / box.Width;
				for (int i = 0; i < (int)pts.size(); i++) { float d = std::hypot(pts[i].X - mx, pts[i].Y - my); if (d < bd) { bd = d; best = i; } }
				return best;
			};
			if (m_ui.Pass() == Ui::PASS_DOWN && m_ui.HitReserve(box)) {
				ensureEnds();
				int n = nearest();
				if (n < 0) { pts.push_back({ mx, my }); std::sort(pts.begin(), pts.end(), [](const CurvePoint& a, const CurvePoint& b) { return a.X < b.X; }); n = nearest(); }
				m_curveDrag = n;
				m_ui.SetActive("curve");
				m_previewDirty = true; m_ui.MarkChanged();
			} else if (m_ui.Pass() == Ui::PASS_MOVE && m_ui.IsActive("curve") && m_curveDrag >= 0 && m_curveDrag < (int)pts.size()) {
				float lo = m_curveDrag > 0 ? pts[m_curveDrag - 1].X + 0.01f : 0, hi = m_curveDrag + 1 < (int)pts.size() ? pts[m_curveDrag + 1].X - 0.01f : 1;
				if (m_curveDrag == 0) lo = hi = 0;
				if (m_curveDrag == (int)pts.size() - 1) lo = hi = 1;
				pts[m_curveDrag].X = std::min(hi, std::max(lo, mx));
				pts[m_curveDrag].Y = my;
				m_previewDirty = true; m_ui.MarkChanged();
			} else if (m_ui.Pass() == Ui::PASS_DOUBLE && m_ui.HitReserve(box)) {
				int n = nearest();
				if (n > 0 && n < (int)pts.size() - 1) { pts.erase(pts.begin() + n); m_previewDirty = true; m_ui.MarkChanged(); }
			} else if (m_ui.Pass() == Ui::PASS_UP) {
				m_curveDrag = -1;
			}
		}

		void EnsureHistogram() {
			if (m_histVersion == m_version) return;
			Histogram(m_img, m_hist);
			m_histVersion = m_version;
		}

		void HistogramWidget() {
			Gdiplus::RectF r = m_ui.Reserve(70);
			if (!m_ui.IsPaint()) return;
			EnsureHistogram();
			Gdiplus::Graphics* g = m_ui.G();
			Gdiplus::SolidBrush bg(Theme::Canvas);
			g->FillRectangle(&bg, r);
			unsigned mx = 1;
			for (unsigned v : m_hist[0]) mx = std::max(mx, v);
			Gdiplus::SolidBrush hb(Gdiplus::Color(200, 190, 190, 195));
			for (int i = 0; i < 256; i++) {
				float h = std::sqrt((float)m_hist[0][i] / mx) * r.Height;
				g->FillRectangle(&hb, r.X + i * r.Width / 256, r.Y + r.Height - h, r.Width / 256 + 0.5f, h);
			}
			Gdiplus::Pen mk(Theme::Accent, 2);
			g->DrawLine(&mk, r.X + m_adj.LevelInBlack / 255 * r.Width, r.Y, r.X + m_adj.LevelInBlack / 255 * r.Width, r.Y + r.Height);
			g->DrawLine(&mk, r.X + m_adj.LevelInWhite / 255 * r.Width, r.Y, r.X + m_adj.LevelInWhite / 255 * r.Width, r.Y + r.Height);
		}

		void PanelSelection() {
			if (!m_hasSel) {
				m_ui.Label(L"Bir alan se\u00e7in: \u00fcst \u00e7ubuktan Dikd\u00f6rtgen, Oval veya Serbest arac\u0131yla \u00e7izin. Ak\u0131ll\u0131 se\u00e7im foto\u011fraf, tablo ve \u015femalar\u0131 kendisi bulur.", true);
				int t = m_ui.ButtonRow("seltools", { L"Dikd\u00f6rtgen", L"Oval", L"Serbest", L"Ak\u0131ll\u0131" }, m_tool <= T_SMART ? m_tool : -1);
				if (t >= 0) SetTool(t);
				if (m_ui.Button("selall", L"T\u00fcm\u00fcn\u00fc se\u00e7 (Ctrl+A)")) SelectRect(RectI(0, 0, m_img.W, m_img.H));
				return;
			}
			RectI b = m_sel.Bounds();
			wchar_t buf[96];
			swprintf(buf, 96, L"Se\u00e7im: %d \u00d7 %d piksel", b.W, b.H);
			m_ui.Label(buf, true);
			m_ui.Header(L"Gizle");
			Sl(L"Bulan\u0131kl\u0131k g\u00fcc\u00fc", m_blurAmount, 2, 60, 12);
			if (m_ui.Button("blur", L"Bulan\u0131kla\u015ft\u0131r")) { PushUndo(); BlurImageInMask(m_img, m_sel, std::max(1, (int)(m_blurAmount * std::max(m_img.W, m_img.H) / 1500.0f + 0.5f))); Changed(); }
			Sl(L"Piksel boyutu", m_pixelBlock, 3, 60, 12);
			if (m_ui.Button("pix", L"Pikselle\u015ftir")) { PushUndo(); PixelateInMask(m_img, m_sel, (int)m_pixelBlock); Changed(); }
			m_ui.Header(L"Kes ve sil");
			if (m_ui.Button("erase", L"Sil (arkas\u0131n\u0131 \u00e7evreden doldur)  Del")) EraseSelection();
			if (m_ui.Button("cut", L"Kes (panoya al ve doldur)  Ctrl+X")) Cut();
			if (m_ui.Button("transp", L"Saydam yap")) { PushUndo(); ClearMask(m_img, m_sel); Changed(); }
			m_ui.ColorButton("fillc", L"Dolgu rengi", m_fillColor);
			if (m_ui.Button("fill", L"Renkle doldur")) { PushUndo(); FillMask(m_img, m_sel, m_fillColor); Changed(); }
			m_ui.Header(L"Ayr\u0131 al");
			if (m_ui.Button("copy", L"Kopyala  Ctrl+C")) CopySelectionOrImage();
			if (m_ui.Button("crop", L"Se\u00e7ime k\u0131rp")) CropToSelection();
			if (m_ui.Button("savesel", L"Se\u00e7imi ayr\u0131 kaydet...")) SaveImageAs(SelectedImage());
			m_ui.Header(L"Oku");
			if (m_ui.Button("ocrsel", L"Yaz\u0131y\u0131 kopyala (OCR)")) CopyText();
			if (m_ui.Button("qrsel", L"QR kod ve linkleri oku")) FindQrAndLinks();
			m_ui.Space(4);
			int r = m_ui.ButtonRow("selmisc", { L"Ters \u00e7evir", L"Se\u00e7imi kald\u0131r" });
			if (r == 0) InvertSelection();
			if (r == 1) ClearSelection();
		}

		void PanelDraw() {
			m_ui.Header(L"\u00c7izim");
			m_ui.ColorButton("dcolor", L"Renk", m_drawColor);
			Sl(L"Kal\u0131nl\u0131k", m_drawWidth, 1, 40, 4, 0, L" px");
			if (m_tool == T_BOX || m_tool == T_OVAL) m_ui.Toggle("dfill", L"Dolgulu", m_drawFill);
			m_ui.Label(L"Resmin \u00fczerine s\u00fcr\u00fckleyerek \u00e7izin. Shift: kare / daire. Geri almak i\u00e7in Ctrl+Z.", true);
		}

		bool PanelText() {
			if (!m_text.Active) {
				m_ui.Label(L"Yaz\u0131 ekle: resimde bir yere t\u0131klay\u0131n ve yaz\u0131n.", true);
				m_ui.Label(L"Yaz\u0131y\u0131 de\u011fi\u015ftir: fotodaki bir yaz\u0131 sat\u0131r\u0131n\u0131n \u00fczerine dikd\u00f6rtgen \u00e7izin. Yaz\u0131 tan\u0131n\u0131r, en yak\u0131n yaz\u0131 tipi, boyut ve renk bulunur; yaz\u0131y\u0131 d\u00fczenleyin ya da silin.", true);
				int t = m_ui.ButtonRow("texttools", { L"Yaz\u0131 ekle", L"Yaz\u0131y\u0131 de\u011fi\u015ftir" }, m_tool == T_TEXT ? 0 : m_tool == T_REPLACE ? 1 : -1);
				if (t == 0) SetTool(T_TEXT);
				if (t == 1) SetTool(T_REPLACE);
				return false;
			}
			m_ui.Header(m_text.Replace ? L"Yaz\u0131y\u0131 de\u011fi\u015ftir" : L"Yeni yaz\u0131");
			Gdiplus::RectF er = m_ui.Reserve(86);
			if (m_ui.IsPaint()) PlaceEdit(er);
			// font
			std::wstring fontLabel = L"Yaz\u0131 tipi: " + m_text.Style.Font;
			if (m_ui.Button("font", fontLabel)) ChooseFontDialog();
			if (Sl(L"Boyut", m_text.Style.SizePx, 4, 300, 24, 1, L" px")) {}
			int st = m_ui.ButtonRow("tstyle", { L"Kal\u0131n", L"\u0130talik", L"Alt\u0131 \u00e7izili", L"\u00dcst\u00fc \u00e7izili" });
			if (st == 0) m_text.Style.Bold = !m_text.Style.Bold;
			if (st == 1) m_text.Style.Italic = !m_text.Style.Italic;
			if (st == 2) m_text.Style.Underline = !m_text.Style.Underline;
			if (st == 3) m_text.Style.Strikeout = !m_text.Style.Strikeout;
			{
				// the same label in every pass: the layout must not change between painting and clicking
				std::wstring flags;
				if (m_text.Style.Bold) flags += L"kal\u0131n  ";
				if (m_text.Style.Italic) flags += L"italik  ";
				if (m_text.Style.Underline) flags += L"alt\u0131 \u00e7izili  ";
				if (m_text.Style.Strikeout) flags += L"\u00fcst\u00fc \u00e7izili";
				m_ui.Label(flags.empty() ? std::wstring(L"Stil: normal") : L"Stil: " + flags, true);
			}
			m_ui.ColorButton("tcolor", L"Yaz\u0131 rengi", m_text.Style.Color);
			bool outline = ChA(m_text.Style.Outline) != 0, shadow = m_text.Style.Shadow, back = ChA(m_text.Style.Background) != 0;
			if (m_ui.Toggle("toutline", L"Kenar \u00e7izgisi", outline)) m_text.Style.Outline = outline ? (Luma(m_text.Style.Color) > 128 ? 0xFF000000 : 0xFFFFFFFF) : 0;
			if (outline) m_ui.ColorButton("toutc", L"Kenar rengi", m_text.Style.Outline);
			if (m_ui.Toggle("tshadow", L"G\u00f6lge", shadow)) m_text.Style.Shadow = shadow;
			if (m_ui.Toggle("tback", L"Arka plan kutusu", back)) m_text.Style.Background = back ? (Luma(m_text.Style.Color) > 128 ? 0xC0000000 : 0xE0FFFFFF) : 0;
			if (back) m_ui.ColorButton("tbackc", L"Kutu rengi", m_text.Style.Background);
			if (m_text.Replace) {
				m_ui.Header(L"Fotodaki yaz\u0131 tipine en yak\u0131nlar");
				if (m_text.Matches.empty()) m_ui.Label(L"Yaz\u0131 tipi bulunamad\u0131 (\u00f6nce metni yaz\u0131n, sonra \"Yeniden e\u015fle\u015ftir\").", true);
				for (int i = 0; i < (int)m_text.Matches.size(); i++) {
					const FontMatch& fm = m_text.Matches[i];
					wchar_t det[96];
					swprintf(det, 96, L"%.0f px%ls%ls  \u2022  benzerlik %%%d", fm.Style.SizePx, fm.Style.Bold ? L", kal\u0131n" : L"", fm.Style.Italic ? L", italik" : L"", (int)(fm.Score * 100));
					char id[16];
					snprintf(id, sizeof(id), "match%d", i);
					if (m_ui.ListItem(id, fm.Style.Font, det, i == m_text.MatchSel)) ApplyMatch(i);
				}
				int r = m_ui.ButtonRow("rematch", { L"Yeniden e\u015fle\u015ftir", L"T\u00fcm fontlarda ara" });
				if (r >= 0) Rematch(r == 1);
				if (m_ui.Toggle("eraseonly", L"Sadece sil (yeni yaz\u0131 yok)", m_text.EraseOnly)) {}
			} else {
				if (m_ui.Button("pickstyle", L"Fotodaki bir yaz\u0131n\u0131n stilini al...")) { m_tool = T_REPLACE; m_pickStyleOnly = true; Status(L"Stilini almak istedi\u011finiz yaz\u0131n\u0131n \u00fczerine dikd\u00f6rtgen \u00e7izin."); }
			}
			m_ui.Space(6);
			int a = m_ui.ButtonRow("textok", { L"Uygula  Ctrl+Enter", L"\u0130ptal  Esc" });
			if (a == 0) CommitOrCancelPending(true);
			if (a == 1) CommitOrCancelPending(false);
			m_ui.Label(L"Yaz\u0131y\u0131 resimde s\u00fcr\u00fckleyerek ta\u015f\u0131yabilirsiniz.", true);
			return true;
		}
		bool m_pickStyleOnly = false;

		void PanelFind() {
			m_ui.Header(L"Ak\u0131ll\u0131 se\u00e7im");
			EnsureRegions();
			if (m_regions.empty()) m_ui.Label(L"Ayr\u0131 bir foto\u011fraf, tablo veya \u015fema bulunamad\u0131.", true);
			else m_ui.Label(L"Listeden veya resimden se\u00e7in. Se\u00e7ilen par\u00e7a kopyalan\u0131p kaydedilebilir.", true);
			for (int i = 0; i < (int)m_regions.size() && i < 40; i++) {
				const Region& r = m_regions[i];
				wchar_t det[64];
				swprintf(det, 64, L"%d \u00d7 %d", r.Rect.W, r.Rect.H);
				char id[16];
				snprintf(id, sizeof(id), "reg%d", i);
				if (m_ui.ListItem(id, RegionKindName(r.Kind), det, i == m_regionSel, KindColor(r.Kind))) { m_regionSel = i; SelectRect(r.Rect); m_regionSel = i; }
			}
			if (m_regionSel >= 0 && m_regionSel < (int)m_regions.size()) {
				int r = m_ui.ButtonRow("regact", { L"Kopyala", L"Kaydet...", L"K\u0131rp" });
				if (r == 0) CopySelectionOrImage();
				if (r == 1) SaveImageAs(SelectedImage());
				if (r == 2) CropToSelection();
			}
			if (!m_regions.empty() && m_ui.Button("saveall", L"Hepsini ayr\u0131 dosyalara kaydet")) SaveAllRegions();
			m_ui.Separator();
			m_ui.Header(L"QR kod, link ve yaz\u0131");
			int a = m_ui.ButtonRow("findact", { L"QR ve linkleri bul", L"T\u00fcm yaz\u0131y\u0131 kopyala" });
			if (a == 0) FindQrAndLinks();
			if (a == 1) CopyText();
			for (int i = 0; i < (int)m_found.size(); i++) {
				char id[16];
				snprintf(id, sizeof(id), "found%d", i);
				if (m_ui.ListItem(id, m_found[i].Text, m_found[i].Kind + L"  \u2022  kopyalamak i\u00e7in t\u0131klay\u0131n", false)) {
					CopyTextToClipboard(m_hWnd, m_found[i].Text);
					Status(L"Kopyaland\u0131: " + m_found[i].Text);
				}
			}
			if (!m_ocrText.empty()) {
				m_ui.Label(L"Tan\u0131nan yaz\u0131 (panoya kopyaland\u0131):", true);
				m_ui.Label(m_ocrText.size() > 1500 ? m_ocrText.substr(0, 1500) + L"\u2026" : m_ocrText);
			}
		}

		// ---------------------------------------------------------------- crop and transform

		void StartXf(int mode) {
			if (m_img.Empty()) return;
			CommitOrCancelPending(true);
			if (!m_adj.IsIdentity()) ApplyAdjustments();
			ClearSelection();
			m_xf = mode;
			m_xfDrag = -1;
			if (mode == XF_POLY) m_xfPts = DefaultPolygon(m_img.W, m_img.H, m_xfCorners);
			if (mode == XF_PERSP) {
				float ix = m_img.W * 0.12f, iy = m_img.H * 0.12f;
				m_xfPts = { { ix, iy }, { m_img.W - ix, iy }, { m_img.W - ix, m_img.H - iy }, { ix, m_img.H - iy } };
			}
			if (mode == XF_WARP) { m_warp = WarpParams(); m_warpDirty = true; }
			m_fit = true;
			Status(mode == XF_WARP ? L"Kayd\u0131r\u0131c\u0131larla b\u00fck\u00fcn ve e\u011fin; Enter uygular, Esc vazge\u00e7er." :
				L"K\u00f6\u015feleri s\u00fcr\u00fckleyin, i\u00e7ini s\u00fcr\u00fckleyerek t\u00fcm\u00fcn\u00fc ta\u015f\u0131y\u0131n; Enter uygular, Esc vazge\u00e7er.");
			InvalidateRect(m_hWnd, NULL, FALSE);
		}

		void CancelXf() {
			m_xf = XF_NONE;
			m_xfDrag = -1;
			m_warp = WarpParams();
			m_warpPreview = Image();
			Status(L"");
			InvalidateRect(m_hWnd, NULL, FALSE);
		}

		void ApplyXf() {
			if (m_xf == XF_NONE || m_img.Empty()) return;
			Image result;
			HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
			if (m_xf == XF_POLY) {
				uint32_t fill = m_xfFill == 1 ? 0xFFFFFFFF : m_xfFill == 2 ? 0xFF000000 : 0;
				result = PolygonCrop(m_img, m_xfPts, fill);
			} else if (m_xf == XF_PERSP && m_xfPts.size() == 4) {
				PointF2 q[4] = { m_xfPts[0], m_xfPts[1], m_xfPts[2], m_xfPts[3] };
				result = PerspectiveCrop(m_img, q);
			} else if (m_xf == XF_WARP) {
				if (m_warp.IsIdentity()) { CancelXf(); SetCursor(old); return; }
				result = ApplyWarp(m_img, m_warp);
			}
			SetCursor(old);
			if (result.Empty()) { Status(L"Bu k\u00f6\u015felerle bir g\u00f6r\u00fcnt\u00fc olu\u015fmuyor."); return; }
			PushUndo();
			m_img = std::move(result);
			int mode = m_xf;
			CancelXf();
			m_fit = true;
			Changed();
			Status(mode == XF_WARP ? L"D\u00f6n\u00fc\u015f\u00fcm uyguland\u0131." : L"K\u0131rp\u0131ld\u0131. Saydam alanlar PNG ile korunur.");
		}

		void PanelTransform() {
			m_ui.Header(L"K\u0131rp ve d\u00f6n\u00fc\u015ft\u00fcr");
			int mode = m_ui.ButtonRow("xfmode", { L"K\u00f6\u015feli k\u0131rp", L"Perspektif", L"B\u00fck / e\u011f" }, m_xf - 1);
			if (mode >= 0) {
				if (m_xf == mode + 1) CancelXf(); else StartXf(mode + 1);
			}
			if (m_xf == XF_POLY) {
				int n = m_xfCorners;
				if (m_ui.SliderInt("xfcorners", L"K\u00f6\u015fe say\u0131s\u0131", n, 3, 12, 4) && n != m_xfCorners) {
					m_xfCorners = n;
					m_xfPts = DefaultPolygon(m_img.W, m_img.H, n);
					InvalidateRect(m_hWnd, &m_canvas, FALSE);
				}
				m_ui.Label(L"K\u00f6\u015feleri resmin \u00fczerinde s\u00fcr\u00fckleyin. D\u0131\u015f\u0131:", true);
				int f = m_ui.ButtonRow("xffill", { L"Saydam", L"Beyaz", L"Siyah" }, m_xfFill);
				if (f >= 0) m_xfFill = f;
			} else if (m_xf == XF_PERSP) {
				m_ui.Label(L"D\u00f6rt k\u00f6\u015feyi belgenin, tablonun ya da ekran\u0131n k\u00f6\u015felerine ta\u015f\u0131y\u0131n (sol \u00fcst, sa\u011f \u00fcst, sa\u011f alt, sol alt). Uygulay\u0131nca d\u00fcz bir dikd\u00f6rtgen olur.", true);
			} else if (m_xf == XF_WARP) {
				bool c = false;
				c |= Sl(L"Dikey perspektif", m_warp.Vertical, -100, 100, 0);
				c |= Sl(L"Yatay perspektif", m_warp.Horizontal, -100, 100, 0);
				c |= Sl(L"D\u00f6nd\u00fcr", m_warp.Angle, -45, 45, 0, 1, L"\u00b0");
				c |= Sl(L"Yatay e\u011fme", m_warp.ShearX, -100, 100, 0);
				c |= Sl(L"Dikey e\u011fme", m_warp.ShearY, -100, 100, 0);
				c |= Sl(L"Yatay b\u00fckme", m_warp.BendX, -100, 100, 0);
				c |= Sl(L"Dikey b\u00fckme", m_warp.BendY, -100, 100, 0);
				c |= Sl(L"\u00d6l\u00e7ek", m_warp.Scale, 50, 200, 100, 0, L"%");
				if (c) { m_warpDirty = true; InvalidateRect(m_hWnd, &m_canvas, FALSE); }
				if (m_ui.Button("xfreset", L"S\u0131f\u0131rla", false, !m_warp.IsIdentity())) { m_warp = WarpParams(); m_warpDirty = true; InvalidateRect(m_hWnd, NULL, FALSE); }
			}
			if (m_xf != XF_NONE) {
				int a = m_ui.ButtonRow("xfapply", { L"Uygula (Enter)", L"Vazge\u00e7 (Esc)" });
				if (a == 0) ApplyXf();
				if (a == 1) CancelXf();
			}
		}

		void DrawTransformOverlay(Gdiplus::Graphics& g) {
			if ((m_xf != XF_POLY && m_xf != XF_PERSP) || m_xfPts.size() < 3 || m_img.Empty()) return;
			Gdiplus::RectF canvas((float)m_canvas.left, (float)m_canvas.top, (float)(m_canvas.right - m_canvas.left), (float)(m_canvas.bottom - m_canvas.top));
			g.SetClip(canvas);
			g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
			std::vector<Gdiplus::PointF> sp;
			for (const PointF2& p : m_xfPts) sp.push_back(ImageToScreen(p.first, p.second));
			// the part that is cut away is darkened
			Gdiplus::PointF o = ImageToScreen(0, 0), e = ImageToScreen((float)m_img.W, (float)m_img.H);
			Gdiplus::Region outside(Gdiplus::RectF(o.X, o.Y, e.X - o.X, e.Y - o.Y));
			Gdiplus::GraphicsPath poly;
			poly.AddPolygon(sp.data(), (INT)sp.size());
			outside.Exclude(&poly);
			Gdiplus::SolidBrush shade(Gdiplus::Color(150, 0, 0, 0));
			g.FillRegion(&shade, &outside);
			if (m_xf == XF_PERSP && sp.size() == 4) {
				// thirds of the future rectangle help to line up the edges
				Gdiplus::Pen grid(Gdiplus::Color(110, 255, 255, 255), 1);
				for (int k = 1; k < 3; k++) {
					float t = k / 3.0f;
					auto lerp = [](Gdiplus::PointF a, Gdiplus::PointF b, float t) { return Gdiplus::PointF(a.X + (b.X - a.X) * t, a.Y + (b.Y - a.Y) * t); };
					g.DrawLine(&grid, lerp(sp[0], sp[1], t), lerp(sp[3], sp[2], t));
					g.DrawLine(&grid, lerp(sp[0], sp[3], t), lerp(sp[1], sp[2], t));
				}
			}
			Gdiplus::Pen dark(Gdiplus::Color(200, 0, 0, 0), 3), line(Theme::Accent, 1.5f);
			g.DrawPolygon(&dark, sp.data(), (INT)sp.size());
			g.DrawPolygon(&line, sp.data(), (INT)sp.size());
			float r = (float)S(6);
			Gdiplus::SolidBrush fill(Theme::Accent);
			Gdiplus::Pen ring(Gdiplus::Color(255, 255, 255, 255), 2);
			for (size_t i = 0; i < sp.size(); i++) {
				float rr = (int)i == m_xfDrag ? r * 1.3f : r;
				g.FillEllipse(&fill, sp[i].X - rr, sp[i].Y - rr, 2 * rr, 2 * rr);
				g.DrawEllipse(&ring, sp[i].X - rr, sp[i].Y - rr, 2 * rr, 2 * rr);
			}
			g.ResetClip();
		}

		void PanelImage() {
			m_ui.Header(L"Dosya");
			int f = m_ui.ButtonRow("file", { L"A\u00e7...", L"Yap\u0131\u015ft\u0131r", L"Kaydet", L"Farkl\u0131..." });
			if (f == 0) OpenFile();
			if (f == 1) Paste();
			if (f == 2) Save(false);
			if (f == 3) Save(true);
			if (!m_img.Empty()) {
				if (m_ui.Button("copyall", L"T\u00fcm g\u00f6r\u00fcnt\u00fcy\u00fc kopyala")) { CommitOrCancelPending(true); CopyImageToClipboard(m_hWnd, m_img); Status(L"G\u00f6r\u00fcnt\u00fc panoya kopyaland\u0131."); }
				if (g_host.OpenInViewer && m_ui.Button("viewer", L"G\u00f6r\u00fcnt\u00fcleyicide a\u00e7")) OpenInViewer();
				m_ui.Header(L"D\u00f6nd\u00fcr ve \u00e7evir");
				int r = m_ui.ButtonRow("rot", { L"\u21ba Sola", L"\u21bb Sa\u011fa", L"\u2194 Yatay", L"\u2195 Dikey" });
				if (r >= 0) {
					CommitOrCancelPending(true);
					PushUndo();
					m_img = r == 0 ? Rotate90(m_img, false) : r == 1 ? Rotate90(m_img, true) : Flip(m_img, r == 2);
					ClearSelection(); m_fit = true; Changed();
				}
				PanelTransform();
				m_ui.Header(L"Boyut");
				Sl(L"Yeni boyut", m_resizePercent, 5, 400, 100, 0, L"%");
				wchar_t buf[64];
				int nw = std::max(1, (int)std::lround(m_img.W * m_resizePercent / 100)), nh = std::max(1, (int)std::lround(m_img.H * m_resizePercent / 100));
				swprintf(buf, 64, L"%d \u00d7 %d  \u2192  %d \u00d7 %d", m_img.W, m_img.H, nw, nh);
				m_ui.Label(buf, true);
				if (m_ui.Button("resize", L"Boyutland\u0131r", false, m_resizePercent != 100)) {
					CommitOrCancelPending(true);
					PushUndo(); m_img = Scale(m_img, nw, nh); m_resizePercent = 100; ClearSelection(); m_fit = true; Changed();
				}
				if (m_hasSel && m_ui.Button("crop2", L"Se\u00e7ime k\u0131rp")) CropToSelection();
			}
		}

		// ---------------------------------------------------------------- text editing

		void ShowEdit(bool bShow) {
			if (!m_hEdit) return;
			if (bShow != (IsWindowVisible(m_hEdit) != FALSE)) ShowWindow(m_hEdit, bShow ? SW_SHOW : SW_HIDE);
		}

		void PlaceEdit(const Gdiplus::RectF& r) {
			if (!m_hEdit) return;
			RECT cur;
			GetWindowRect(m_hEdit, &cur);
			MapWindowPoints(NULL, m_hWnd, (POINT*)&cur, 2);
			int x = (int)r.X, y = (int)r.Y, w = (int)r.Width, h = (int)r.Height;
			// hidden when scrolled out of the panel
			bool visible = r.Y >= m_panelRect.top && r.Y + r.Height <= m_panelRect.bottom;
			if (cur.left != x || cur.top != y || cur.right - cur.left != w || cur.bottom - cur.top != h) MoveWindow(m_hEdit, x, y, w, h, TRUE);
			ShowEdit(visible);
		}

		void SetEditText(const std::wstring& t) {
			if (!m_hEdit) return;
			m_updatingEdit = true;
			std::wstring crlf;
			for (wchar_t c : t) { if (c == L'\n' && (crlf.empty() || crlf.back() != L'\r')) crlf += L'\r'; crlf += c; }
			SetWindowTextW(m_hEdit, crlf.c_str());
			m_updatingEdit = false;
		}

		void OnEditChange() {
			if (m_updatingEdit || !m_hEdit) return;
			int n = GetWindowTextLengthW(m_hEdit);
			std::wstring t(n + 1, 0);
			GetWindowTextW(m_hEdit, &t[0], n + 1);
			t.resize(n);
			std::wstring lf;
			for (wchar_t c : t) if (c != L'\r') lf += c;
			m_text.Text = lf;
			InvalidateRect(m_hWnd, NULL, FALSE);
		}

		void StartText(float x, float y) {
			CommitOrCancelPending(true);
			m_text = PendingText();
			m_text.Active = true;
			m_text.Style = m_lastStyle;
			if (m_lastStyle.SizePx <= 0) m_text.Style.SizePx = 24;
			m_text.X = x; m_text.Y = y;
			m_panel = P_TEXT;
			SetEditText(L"");
			InvalidateRect(m_hWnd, NULL, FALSE);
			UpdateWindow(m_hWnd);
			if (m_hEdit) { ShowEdit(true); SetFocus(m_hEdit); }
		}

		void StartReplace(const RectI& r) {
			HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
			TextAnalysis a = AnalyzeText(m_img, r);
			if (!a.Valid()) {
				SetCursor(old);
				Status(L"Se\u00e7ilen alanda yaz\u0131 bulunamad\u0131. Yaz\u0131 sat\u0131r\u0131n\u0131n biraz d\u0131\u015f\u0131ndan \u00e7izin.");
				return;
			}
			std::wstring text, err;
			RecognizeText(Crop(m_img, r), text, nullptr, err);
			// one line of the recognized text
			for (wchar_t& c : text) if (c == L'\r' || c == L'\n') c = L' ';
			text = Trim(text);
			std::vector<FontMatch> matches = MatchFont(a, text.empty() ? std::wstring(L"Aa") : text, false, 6);
			SetCursor(old);
			if (m_pickStyleOnly) {
				m_pickStyleOnly = false;
				m_tool = T_TEXT;
				if (!matches.empty()) {
					m_text.Style.Font = matches[0].Style.Font; m_text.Style.Bold = matches[0].Style.Bold; m_text.Style.Italic = matches[0].Style.Italic;
					m_text.Style.SizePx = matches[0].Style.SizePx; m_text.Style.Color = a.TextColor;
					Status(L"Stil al\u0131nd\u0131: " + matches[0].Style.Font);
				}
				InvalidateRect(m_hWnd, NULL, FALSE);
				return;
			}
			CommitOrCancelPending(true);
			m_text = PendingText();
			m_text.Active = true;
			m_text.Replace = true;
			m_text.A = a;
			m_text.Matches = matches;
			m_text.Text = text;
			m_text.Style.Color = a.TextColor;
			if (!matches.empty()) { m_text.Style = matches[0].Style; m_text.X = matches[0].OriginX; m_text.Y = matches[0].OriginY; }
			else { m_text.X = (float)a.InkBounds.X; m_text.Y = (float)a.InkBounds.Y; m_text.Style.SizePx = a.InkBounds.H * 1.35f; }
			m_panel = P_TEXT;
			SetEditText(text);
			if (text.empty()) Status(err.empty() ? L"Yaz\u0131 tan\u0131namad\u0131: metni kutuya yaz\u0131n, sonra \"Yeniden e\u015fle\u015ftir\"e bas\u0131n." : err);
			else Status(L"Yaz\u0131 tipi: " + m_text.Style.Font + L". Metni d\u00fczenleyin ve Uygula'ya bas\u0131n.");
			InvalidateRect(m_hWnd, NULL, FALSE);
			UpdateWindow(m_hWnd);
			if (m_hEdit) { ShowEdit(true); SetFocus(m_hEdit); SendMessageW(m_hEdit, EM_SETSEL, 0, -1); }
		}

		void ApplyMatch(int i) {
			if (i < 0 || i >= (int)m_text.Matches.size()) return;
			m_text.MatchSel = i;
			uint32_t color = m_text.Style.Color;
			m_text.Style = m_text.Matches[i].Style;
			m_text.Style.Color = color;
			m_text.X = m_text.Matches[i].OriginX;
			m_text.Y = m_text.Matches[i].OriginY;
			InvalidateRect(m_hWnd, NULL, FALSE);
		}

		void Rematch(bool bAll) {
			HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
			// the original text: the recognized text, or what is typed when nothing was recognized
			std::wstring t = Trim(m_text.Text);
			m_text.Matches = MatchFont(m_text.A, t.empty() ? std::wstring(L"Aa") : t, bAll, 8);
			SetCursor(old);
			if (!m_text.Matches.empty()) ApplyMatch(0);
		}

		void ChooseFontDialog() {
			LOGFONTW lf = {};
			wcsncpy(lf.lfFaceName, m_text.Style.Font.c_str(), LF_FACESIZE - 1);
			lf.lfHeight = -(LONG)std::lround(m_text.Style.SizePx);
			lf.lfWeight = m_text.Style.Bold ? FW_BOLD : FW_NORMAL;
			lf.lfItalic = m_text.Style.Italic;
			lf.lfUnderline = m_text.Style.Underline;
			lf.lfStrikeOut = m_text.Style.Strikeout;
			CHOOSEFONTW cf = {};
			cf.lStructSize = sizeof(cf);
			cf.hwndOwner = m_hWnd;
			cf.lpLogFont = &lf;
			cf.rgbColors = RGB(ChR(m_text.Style.Color), ChG(m_text.Style.Color), ChB(m_text.Style.Color));
			cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_EFFECTS | CF_NOVERTFONTS;
			if (ChooseFontW(&cf)) {
				m_text.Style.Font = lf.lfFaceName;
				m_text.Style.SizePx = (float)std::abs(lf.lfHeight);
				m_text.Style.Bold = lf.lfWeight >= FW_SEMIBOLD;
				m_text.Style.Italic = lf.lfItalic != 0;
				m_text.Style.Underline = lf.lfUnderline != 0;
				m_text.Style.Strikeout = lf.lfStrikeOut != 0;
				m_text.Style.Color = MakePx(GetRValue(cf.rgbColors), GetGValue(cf.rgbColors), GetBValue(cf.rgbColors));
				InvalidateRect(m_hWnd, NULL, FALSE);
			}
		}

		// bCommit: puts pending text and adjustments into the image, else discards them
		void CommitOrCancelPending(bool bCommit) {
			if (m_text.Active) {
				bool hasContent = m_text.Replace || !Trim(m_text.Text).empty();
				if (bCommit && hasContent) {
					PushUndo();
					if (m_text.Replace) EraseText(m_img, m_text.A);
					if (!m_text.EraseOnly && !Trim(m_text.Text).empty()) DrawText(m_img, m_text.Text, m_text.Style, m_text.X, m_text.Y);
					m_lastStyle = m_text.Style;
					m_lastStyle.Background = m_text.Style.Background;
				}
				m_text = PendingText();
				m_textPreview = Image();
				m_textPreviewKey = -1;
				ShowEdit(false);
				SetFocus(m_hWnd);
				Changed();
			}
		}

		// ---------------------------------------------------------------- operations

		void SetTool(int t) {
			if (m_xf != XF_NONE) CancelXf();
			if (t != T_TEXT && t != T_REPLACE) CommitOrCancelPending(true);
			m_tool = t;
			m_pickStyleOnly = false;
			if (t == T_SMART) { EnsureRegions(); if (m_panel != P_FIND) SwitchPanel(P_FIND); }
			else if (t == T_PEN || t == T_ARROW || t == T_BOX || t == T_OVAL) SwitchPanel(P_DRAW);
			else if (t == T_TEXT || t == T_REPLACE) SwitchPanel(P_TEXT);
			else if (m_panel == P_DRAW || m_panel == P_TEXT) SwitchPanel(P_SELECTION);
			Status(L"");
			InvalidateRect(m_hWnd, NULL, FALSE);
		}

		void EnsureRegions() {
			if (m_img.Empty() || m_regionsVersion == m_version) return;
			HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
			m_regions = FindRegions(m_img);
			m_regionsVersion = m_version;
			m_regionSel = m_regionHover = -1;
			SetCursor(old);
		}

		void ApplyAdjustments() {
			if (m_adj.IsIdentity()) return;
			HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
			PushUndo();
			m_img = ApplyAdjust(m_img, m_adj, 0, m_hasSel ? &m_sel : nullptr);
			m_adj = AdjustParams();
			SetCursor(old);
			Changed();
			Status(L"Ayarlar uyguland\u0131.");
		}

		void EraseSelection() {
			if (!m_hasSel) return;
			HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
			PushUndo();
			Inpaint(m_img, m_sel);
			SetCursor(old);
			Changed();
		}

		void CopySelectionOrImage() {
			CommitOrCancelPending(true);
			if (m_img.Empty()) return;
			Image img = SelectedImage();
			if (CopyImageToClipboard(m_hWnd, img)) Status(m_hasSel ? L"Se\u00e7im panoya kopyaland\u0131." : L"G\u00f6r\u00fcnt\u00fc panoya kopyaland\u0131.");
		}

		void Cut() {
			if (!m_hasSel) return;
			CopySelectionOrImage();
			EraseSelection();
			Status(L"Kesildi: panoya al\u0131nd\u0131 ve yeri dolduruldu.");
		}

		void CropToSelection() {
			if (!m_hasSel) return;
			CommitOrCancelPending(true);
			PushUndo();
			m_img = SelectedImage();
			ClearSelection();
			m_fit = true;
			Changed();
		}

		void InvertSelection() {
			if (!m_hasSel) return;
			Mask inv = m_sel;
			for (uint8_t& v : inv.M) v = 255 - v;
			std::vector<std::pair<float, float>> outline = m_selOutline;
			SetSelection(inv, outline);
			Status(L"Se\u00e7im ters \u00e7evrildi (\u00e7izgi i\u00e7 s\u0131n\u0131r\u0131 g\u00f6sterir).");
		}

		void CopyText() {
			CommitOrCancelPending(true);
			HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
			std::wstring text, err;
			bool ok = RecognizeText(SelectedImage(), text, nullptr, err);
			SetCursor(old);
			if (!ok) { Status(err.empty() ? L"Yaz\u0131 tan\u0131namad\u0131." : err); return; }
			if (text.empty()) { Status(L"Yaz\u0131 bulunamad\u0131."); return; }
			CopyTextToClipboard(m_hWnd, text);
			m_ocrText = text;
			if (m_panel != P_FIND) SwitchPanel(P_FIND);
			Status(L"Yaz\u0131 panoya kopyaland\u0131.");
		}

		void FindQrAndLinks() {
			CommitOrCancelPending(true);
			HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
			m_found.clear();
			RectI base = m_hasSel ? m_sel.Bounds() : RectI(0, 0, m_img.W, m_img.H);
			Image part = Crop(m_img, base);
			for (QrCode& q : ScanQr(part)) {
				q.Rect.X += base.X; q.Rect.Y += base.Y;
				m_found.push_back({ IsWebAddress(q.Text) ? L"QR kod (link)" : L"QR kod", q.Text, q.Rect });
			}
			std::wstring text, err;
			if (RecognizeText(part, text, nullptr, err)) {
				for (const std::wstring& l : FindLinks(text)) {
					bool dup = false;
					for (const FoundItem& f : m_found) if (f.Text == l) dup = true;
					if (!dup) m_found.push_back({ l.find(L'@') != std::wstring::npos && !IsWebAddress(l) ? L"E-posta" : L"Link", l, RectI() });
				}
			}
			SetCursor(old);
			if (m_panel != P_FIND) SwitchPanel(P_FIND);
			if (m_found.empty()) Status(g_host.Ocr ? L"QR kod veya link bulunamad\u0131." : L"QR kod bulunamad\u0131 (link aramak i\u00e7in OCR gerekiyor).");
			else if (m_found.size() == 1) { CopyTextToClipboard(m_hWnd, m_found[0].Text); Status(L"Bulundu ve kopyaland\u0131: " + m_found[0].Text); }
			else Status(std::to_wstring(m_found.size()) + L" sonu\u00e7 bulundu. Kopyalamak i\u00e7in t\u0131klay\u0131n.");
			InvalidateRect(m_hWnd, NULL, FALSE);
		}

		std::wstring SaveFolder() const { return g_host.SaveFolder.empty() ? DefaultSaveFolder() : g_host.SaveFolder; }

		bool SaveImageAs(const Image& img) {
			std::wstring path = AskSaveImagePath(m_hWnd, TimestampName(L"Lucid Viewer", L"png"), SaveFolder());
			if (path.empty()) return false;
			if (!SaveImageFile(path, img)) { MessageBoxW(m_hWnd, L"Dosya kaydedilemedi.", L"Lucid Viewer", MB_ICONERROR); return false; }
			Status(L"Kaydedildi: " + path);
			return true;
		}

		bool Save(bool bAs) {
			CommitOrCancelPending(true);
			if (!m_adj.IsIdentity()) ApplyAdjustments();
			if (m_img.Empty()) return false;
			std::wstring path = m_path;
			if (bAs || path.empty()) {
				path = AskSaveImagePath(m_hWnd, m_path.empty() ? TimestampName(L"Lucid Viewer", L"png") : m_path, SaveFolder());
				if (path.empty()) return false;
			}
			if (!SaveImageFile(path, m_img)) { MessageBoxW(m_hWnd, L"Dosya kaydedilemedi.", L"Lucid Viewer", MB_ICONERROR); return false; }
			m_path = path;
			m_dirty = false;
			Status(L"Kaydedildi: " + path);
			return true;
		}

		void SaveAllRegions() {
			std::wstring folder = SaveFolder();
			int n = 0;
			for (const Region& r : m_regions) {
				std::wstring name = folder + L"\\" + TimestampName(RegionKindName(r.Kind), L"png");
				name.insert(name.size() - 4, L" " + std::to_wstring(++n));
				SaveImageFile(name, Crop(m_img, r.Rect));
			}
			Status(std::to_wstring(n) + L" par\u00e7a kaydedildi: " + folder);
		}

		void OpenFile() {
			std::vector<std::wstring> files = AskOpenImagePaths(m_hWnd, false);
			if (!files.empty()) OpenPath(files[0]);
		}

		void OpenPath(const std::wstring& path) {
			if (!AskSaveChanges()) return;
			Image img;
			if (!LoadImageFile(path, img)) { MessageBoxW(m_hWnd, L"G\u00f6r\u00fcnt\u00fc a\u00e7\u0131lamad\u0131.", L"Lucid Viewer", MB_ICONERROR); return; }
			SetImage(img, true);
			m_path = path;
			UpdateTitle();
		}

		void Paste() {
			Image img;
			if (!PasteImageFromClipboard(m_hWnd, img)) { Status(L"Panoda g\u00f6r\u00fcnt\u00fc yok."); return; }
			if (!AskSaveChanges()) return;
			SetImage(img, true);
			UpdateTitle();
		}

		void OpenInViewer() {
			if (!Save(m_path.empty())) return;
			if (g_host.OpenInViewer) g_host.OpenInViewer(m_path);
		}

		bool AskSaveChanges() {
			if (!m_dirty && m_adj.IsIdentity() && !m_text.Active) return true;
			int r = MessageBoxW(m_hWnd, L"De\u011fi\u015fiklikler kaydedilsin mi?", L"Lucid Viewer", MB_YESNOCANCEL | MB_ICONQUESTION);
			if (r == IDCANCEL) return false;
			if (r == IDYES) return Save(false);
			return true;
		}

		void UpdateTitle() {
			std::wstring t = L"Lucid Viewer \u2013 D\u00fczenleyici";
			if (!m_path.empty()) { size_t s = m_path.find_last_of(L"\\/"); t += L" \u2013 " + m_path.substr(s == std::wstring::npos ? 0 : s + 1); }
			else if (!m_title.empty()) t += L" \u2013 " + m_title;
			SetWindowTextW(m_hWnd, t.c_str());
		}

		// ---------------------------------------------------------------- mouse

		void OnMouseDown(int x, int y, bool bMiddle) {
			SetFocus(m_hWnd);
			if (y >= m_statusRect.top) {
				BuildStatusButtons();
				for (const StatusButton& b : m_statusBtns) if (PtInRect(&b.R, POINT{ x, y })) { StatusCommand(b.Id); break; }
				return;
			}
			if (y < m_toolbar.bottom) {
				for (int i = 0; i < (int)m_items.size(); i++) if (PtInRect(&m_items[i].R, POINT{ x, y }) && m_items[i].Enabled) { m_pressedItem = i; return; }
				return;
			}
			if (x >= m_panelRect.left && y >= m_panelRect.top && y < m_panelRect.bottom) {
				SetCapture(m_hWnd);
				RunPanel(Ui::PASS_DOWN, nullptr, x, y);
				return;
			}
			if (!InCanvas(x, y) || m_img.Empty()) return;
			SetCapture(m_hWnd);
			m_downScreen = { x, y };
			ScreenToImage(x, y, m_downX, m_downY);
			m_curX = m_downX; m_curY = m_downY;
			if (bMiddle || m_spaceDown) {
				m_panning = true; m_panStartX = m_panX; m_panStartY = m_panY;
				return;
			}
			if (m_xf == XF_WARP) return;
			if (m_xf == XF_POLY || m_xf == XF_PERSP) {
				// nearest corner within reach, else inside the polygon moves all corners
				m_xfDrag = -1;
				float best = (float)S(14) * S(14);
				for (int i = 0; i < (int)m_xfPts.size(); i++) {
					Gdiplus::PointF sp = ImageToScreen(m_xfPts[i].first, m_xfPts[i].second);
					float d = (sp.X - x) * (sp.X - x) + (sp.Y - y) * (sp.Y - y);
					if (d < best) { best = d; m_xfDrag = i; }
				}
				if (m_xfDrag < 0 && PolygonMask(m_img.W, m_img.H, m_xfPts).At(std::max(0, std::min(m_img.W - 1, (int)m_downX)), std::max(0, std::min(m_img.H - 1, (int)m_downY))) > 127) {
					m_xfDrag = -2; m_xfGrabX = m_downX; m_xfGrabY = m_downY;
				}
				return;
			}
			if (m_text.Active && (m_tool == T_TEXT || m_tool == T_REPLACE) && !m_pickStyleOnly) {
				RectI b = m_text.Box.Inflate(6);
				if (b.Contains((int)m_downX, (int)m_downY)) {
					m_movingText = true; m_textGrabX = m_downX - m_text.X; m_textGrabY = m_downY - m_text.Y;
					return;
				}
				if (m_tool == T_TEXT) { m_text.X = m_downX; m_text.Y = m_downY; InvalidateRect(m_hWnd, NULL, FALSE); return; }
			}
			if (m_tool == T_TEXT) { StartText(m_downX, m_downY); return; }
			if (m_tool == T_SMART) {
				EnsureRegions();
				int i = RegionAt(m_regions, (int)m_downX, (int)m_downY);
				if (i >= 0) { SelectRect(m_regions[i].Rect); m_regionSel = i; }
				else ClearSelection();
				return;
			}
			m_dragging = true;
			m_stroke.clear();
			m_stroke.push_back({ m_downX, m_downY });
		}

		void OnMouseMove(int x, int y, bool bButton) {
			if (m_pressedItem < 0 && GetCapture() != m_hWnd) {
				int hover = -1;
				if (y < m_toolbar.bottom) for (int i = 0; i < (int)m_items.size(); i++) if (PtInRect(&m_items[i].R, POINT{ x, y })) hover = i;
				if (hover != m_hoverItem) { m_hoverItem = hover; InvalidateRect(m_hWnd, &m_toolbar, FALSE); InvalidateRect(m_hWnd, &m_statusRect, FALSE); }
				int hoverStatus = -1;
				if (y >= m_statusRect.top) for (int i = 0; i < (int)m_statusBtns.size(); i++) if (PtInRect(&m_statusBtns[i].R, POINT{ x, y })) hoverStatus = i;
				if (hoverStatus != m_hoverStatus) { m_hoverStatus = hoverStatus; InvalidateRect(m_hWnd, &m_statusRect, FALSE); }
			}
			if (m_ui.HasActive() && bButton) { RunPanel(Ui::PASS_MOVE, nullptr, x, y); return; }
			if (m_xfDrag != -1 && bButton) {
				float ix, iy;
				ScreenToImage(x, y, ix, iy);
				if (m_xfDrag >= 0) {
					m_xfPts[m_xfDrag] = { std::max(0.0f, std::min((float)m_img.W, ix)), std::max(0.0f, std::min((float)m_img.H, iy)) };
				} else {
					// move all corners, the polygon stays inside the image
					float dx = ix - m_xfGrabX, dy = iy - m_xfGrabY;
					for (const PointF2& p : m_xfPts) {
						dx = std::max(dx, -p.first); dx = std::min(dx, m_img.W - p.first);
						dy = std::max(dy, -p.second); dy = std::min(dy, m_img.H - p.second);
					}
					for (PointF2& p : m_xfPts) { p.first += dx; p.second += dy; }
					m_xfGrabX += dx; m_xfGrabY += dy;
				}
				InvalidateRect(m_hWnd, &m_canvas, FALSE);
				return;
			}
			if (m_panning) {
				m_panX = m_panStartX + (x - m_downScreen.x);
				m_panY = m_panStartY + (y - m_downScreen.y);
				m_fit = false;
				InvalidateRect(m_hWnd, &m_canvas, FALSE);
				return;
			}
			float ix, iy;
			ScreenToImage(x, y, ix, iy);
			if (m_movingText) {
				m_text.X = ix - m_textGrabX; m_text.Y = iy - m_textGrabY;
				InvalidateRect(m_hWnd, &m_canvas, FALSE);
				return;
			}
			if (m_dragging) {
				m_curX = std::min((float)m_img.W, std::max(0.0f, ix));
				m_curY = std::min((float)m_img.H, std::max(0.0f, iy));
				if (m_tool == T_LASSO || m_tool == T_PEN) {
					auto& last = m_stroke.back();
					if (std::hypot(last.first - m_curX, last.second - m_curY) * m_zoom >= 2) m_stroke.push_back({ m_curX, m_curY });
				}
				InvalidateRect(m_hWnd, &m_canvas, FALSE);
				return;
			}
			if (m_tool == T_SMART && InCanvas(x, y)) {
				int h = RegionAt(m_regions, (int)ix, (int)iy);
				if (h != m_regionHover) { m_regionHover = h; InvalidateRect(m_hWnd, &m_canvas, FALSE); }
			}
		}

		void OnMouseUp(int x, int y) {
			ReleaseCapture();
			if (m_pressedItem >= 0) {
				int i = m_pressedItem;
				m_pressedItem = -1;
				if (i < (int)m_items.size() && PtInRect(&m_items[i].R, POINT{ x, y })) OnCommand(m_items[i].Id);
				return;
			}
			if (m_ui.HasActive()) { RunPanel(Ui::PASS_UP, nullptr, x, y); return; }
			if (m_panning) { m_panning = false; return; }
			if (m_xfDrag != -1) { m_xfDrag = -1; return; }
			if (m_movingText) { m_movingText = false; return; }
			if (!m_dragging) return;
			m_dragging = false;
			bool bClick = std::abs(x - m_downScreen.x) < 3 && std::abs(y - m_downScreen.y) < 3;
			{
				// the release point belongs to the stroke (mouse moves may have been merged by Windows)
				float ix, iy;
				ScreenToImage(x, y, ix, iy);
				ix = std::min((float)m_img.W, std::max(0.0f, ix)); iy = std::min((float)m_img.H, std::max(0.0f, iy));
				if (m_stroke.empty() || m_stroke.back().first != ix || m_stroke.back().second != iy) m_stroke.push_back({ ix, iy });
			}
			RectI r = ShapeRect().Intersect(RectI(0, 0, m_img.W, m_img.H));
			switch (m_tool) {
				case T_RECT:
					if (bClick || r.Empty()) ClearSelection(); else SetSelection(RectMask(m_img.W, m_img.H, r), RectOutline(r));
					break;
				case T_ELLIPSE:
					if (bClick || r.Empty()) ClearSelection(); else SetSelection(EllipseMask(m_img.W, m_img.H, ShapeRect()), EllipseOutline(ShapeRect()));
					break;
				case T_LASSO:
					if (bClick || m_stroke.size() < 3) ClearSelection();
					else SetSelection(PolygonMask(m_img.W, m_img.H, m_stroke), m_stroke);
					break;
				case T_PEN: case T_ARROW: case T_BOX: case T_OVAL:
					if (!bClick || m_tool == T_PEN) CommitShape();
					break;
				case T_REPLACE:
					if (!bClick && r.W > 4 && r.H > 4) StartReplace(r);
					break;
			}
			m_stroke.clear();
			InvalidateRect(m_hWnd, NULL, FALSE);
		}

		void OnCommand(int id) {
			if (id < T_COUNT) { SetTool(id); return; }
			switch (id) {
				case CMD_UNDO:
					if (m_text.Active) CommitOrCancelPending(false);
					else if (!m_adj.IsIdentity()) { m_adj = AdjustParams(); m_previewDirty = true; InvalidateRect(m_hWnd, NULL, FALSE); }
					else Undo();
					break;
				case CMD_REDO: Redo(); break;
				case CMD_COPY: CopySelectionOrImage(); break;
				case CMD_SAVE: Save(false); break;
				case CMD_OPEN: OpenFile(); break;
				case CMD_PASTE: Paste(); break;
				case CMD_CROP: if (m_xf == XF_POLY || m_xf == XF_PERSP) CancelXf(); else { SwitchPanel(P_IMAGE); StartXf(XF_POLY); } break;
				case CMD_WARP: if (m_xf == XF_WARP) CancelXf(); else { SwitchPanel(P_IMAGE); StartXf(XF_WARP); } break;
			}
		}

		bool OnKey(WPARAM vk) {
			bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
			bool inEdit = GetFocus() == m_hEdit && m_hEdit;
			if (vk == VK_ESCAPE && m_xf != XF_NONE) { CancelXf(); return true; }
			if (vk == VK_RETURN && !ctrl && m_xf != XF_NONE && !inEdit) { ApplyXf(); return true; }
			if (vk == VK_ESCAPE) {
				if (m_text.Active) CommitOrCancelPending(false);
				else if (m_dragging) { m_dragging = false; ReleaseCapture(); }
				else if (m_hasSel) ClearSelection();
				InvalidateRect(m_hWnd, NULL, FALSE);
				return true;
			}
			if (vk == VK_RETURN && ctrl && m_text.Active) { CommitOrCancelPending(true); return true; }
			if (inEdit) return false;
			if (ctrl) {
				switch (vk) {
					case 'Z': OnCommand(CMD_UNDO); return true;
					case 'Y': Redo(); return true;
					case 'C': if (shift) CopyText(); else CopySelectionOrImage(); return true;
					case 'X': Cut(); return true;
					case 'V': Paste(); return true;
					case 'S': Save(shift); return true;
					case 'O': OpenFile(); return true;
					case 'A': if (!m_img.Empty()) SelectRect(RectI(0, 0, m_img.W, m_img.H)); return true;
					case 'D': ClearSelection(); return true;
					case '0': m_fit = true; InvalidateRect(m_hWnd, NULL, FALSE); return true;
					case '1': SetZoom100(); return true;
					case VK_OEM_PLUS: case VK_ADD: ZoomAt(1.25f, (m_canvas.left + m_canvas.right) / 2, (m_canvas.top + m_canvas.bottom) / 2); return true;
					case VK_OEM_MINUS: case VK_SUBTRACT: ZoomAt(0.8f, (m_canvas.left + m_canvas.right) / 2, (m_canvas.top + m_canvas.bottom) / 2); return true;
				}
				return false;
			}
			if (vk == VK_DELETE) { EraseSelection(); return true; }
			if (vk == VK_SPACE) { m_spaceDown = true; return true; }
			// single letter tools
			static const struct { WPARAM Key; int Tool; } keys[] = { { 'M', T_RECT }, { 'E', T_ELLIPSE }, { 'L', T_LASSO }, { 'W', T_SMART },
				{ 'P', T_PEN }, { 'A', T_ARROW }, { 'R', T_BOX }, { 'O', T_OVAL }, { 'T', T_TEXT }, { 'D', T_REPLACE } };
			for (auto& k : keys) if (vk == k.Key) { SetTool(k.Tool); return true; }
			if (vk == 'C') { OnCommand(CMD_CROP); return true; }
			if (vk == 'B') { OnCommand(CMD_WARP); return true; }
			return false;
		}

		// ---------------------------------------------------------------- window

		void Paint() {
			RefreshTheme();
			PAINTSTRUCT ps;
			HDC hdc = BeginPaint(m_hWnd, &ps);
			RECT rc;
			GetClientRect(m_hWnd, &rc);
			int w = std::max(1L, rc.right), h = std::max(1L, rc.bottom);
			if (!m_backBuffer || (int)m_backBuffer->GetWidth() != w || (int)m_backBuffer->GetHeight() != h) {
				delete m_backBuffer;
				m_backBuffer = new Gdiplus::Bitmap(w, h, PixelFormat32bppPARGB);
			}
			{
				Gdiplus::Graphics g(m_backBuffer);
				g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
				m_ui.Wnd = m_hWnd;
				m_ui.Scale = S(100) / 100.0f;
				// fonts of the ui are needed by the toolbar and canvas text
				m_ui.Begin(Ui::PASS_PAINT, &g, Gdiplus::RectF(0, 0, 0, 0), 0, 0);
				m_ui.End();
				DrawCanvas(g);
				DrawTransformOverlay(g);
				DrawToolbar(g);
				DrawStatus(g);
				POINT pt;
				GetCursorPos(&pt);
				ScreenToClient(m_hWnd, &pt);
				RunPanel(Ui::PASS_PAINT, &g, pt.x, pt.y);
			}
			Gdiplus::Graphics screen(hdc);
			screen.DrawImage(m_backBuffer, 0, 0);
			EndPaint(m_hWnd, &ps);
		}

		static LRESULT CALLBACK EditProc(HWND hWnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR ref) {
			Editor* e = (Editor*)ref;
			if (msg == WM_KEYDOWN && (wp == VK_ESCAPE || (wp == VK_RETURN && GetKeyState(VK_CONTROL) < 0))) { e->OnKey(wp); return 0; }
			if (msg == WM_CHAR && (wp == 27 || wp == 10)) return 0; // no beep for Esc and Ctrl+Enter
			if (msg == WM_KEYDOWN && wp == 'A' && GetKeyState(VK_CONTROL) < 0) { SendMessageW(hWnd, EM_SETSEL, 0, -1); return 0; }
			return DefSubclassProc(hWnd, msg, wp, lp);
		}

		LRESULT WndProc(UINT msg, WPARAM wp, LPARAM lp) {
			switch (msg) {
				case WM_CREATE: {
					RegisterThemedWindow(m_hWnd, true);
					Layout();
					m_hEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL,
						0, 0, 10, 10, m_hWnd, (HMENU)1001, GetModuleHandleW(NULL), NULL);
					m_hEditFont = CreateFontW(-S(16), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
					SendMessageW(m_hEdit, WM_SETFONT, (WPARAM)m_hEditFont, FALSE);
					SetWindowSubclass(m_hEdit, EditProc, 1, (DWORD_PTR)this);
					SetTimer(m_hWnd, 1, 160, NULL);
					DragAcceptFiles(m_hWnd, TRUE);
					return 0;
				}
				case WM_SIZE:
					Layout();
					if (m_fit) FitView();
					InvalidateRect(m_hWnd, NULL, FALSE);
					return 0;
				case WM_GETMINMAXINFO: {
					MINMAXINFO* mm = (MINMAXINFO*)lp;
					mm->ptMinTrackSize = { S(900), S(560) };
					return 0;
				}
				case WM_ERASEBKGND: return 1;
				case WM_PAINT: Paint(); return 0;
				case WM_TIMER:
					if (m_hasSel) { m_antsPhase = (m_antsPhase + 1) % 8; InvalidateRect(m_hWnd, &m_canvas, FALSE); }
					return 0;
				case WM_CTLCOLOREDIT: {
					// the text box follows the theme (dark / light, background tone)
					HDC dc = (HDC)wp;
					COLORREF back = RGB(Theme::Canvas.GetR(), Theme::Canvas.GetG(), Theme::Canvas.GetB());
					if (back != m_editBack || !m_hEditBrush) {
						if (m_hEditBrush) DeleteObject(m_hEditBrush);
						m_hEditBrush = CreateSolidBrush(back);
						m_editBack = back;
					}
					SetTextColor(dc, RGB(Theme::Text.GetR(), Theme::Text.GetG(), Theme::Text.GetB()));
					SetBkColor(dc, back);
					return (LRESULT)m_hEditBrush;
				}
				case WM_COMMAND:
					if (LOWORD(wp) == 1001 && HIWORD(wp) == EN_CHANGE) OnEditChange();
					return 0;
				case WM_LBUTTONDOWN: OnMouseDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), false); return 0;
				case WM_MBUTTONDOWN: OnMouseDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), true); return 0;
				case WM_LBUTTONDBLCLK: {
					int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
					if (x >= m_panelRect.left && y >= m_panelRect.top) { RunPanel(Ui::PASS_DOUBLE, nullptr, x, y); return 0; }
					if (InCanvas(x, y) && m_tool != T_TEXT) { m_fit = !m_fit; if (!m_fit) SetZoom100(); InvalidateRect(m_hWnd, NULL, FALSE); return 0; }
					OnMouseDown(x, y, false);
					return 0;
				}
				case WM_MOUSEMOVE: OnMouseMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), (wp & (MK_LBUTTON | MK_MBUTTON)) != 0); return 0;
				case WM_LBUTTONUP: case WM_MBUTTONUP: OnMouseUp(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); return 0;
				case WM_MOUSEWHEEL: {
					POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
					ScreenToClient(m_hWnd, &pt);
					int delta = GET_WHEEL_DELTA_WPARAM(wp);
					if (pt.x >= m_panelRect.left && pt.y >= m_panelRect.top) {
						m_ui.ScrollY = std::max(0.0f, std::min(std::max(0.0f, m_ui.ContentHeight - m_ui.Area.Height), m_ui.ScrollY - delta * S(60) / 120.0f));
						InvalidateRect(m_hWnd, NULL, FALSE);
					} else if (InCanvas(pt.x, pt.y) && !m_img.Empty()) {
						ZoomAt(delta > 0 ? 1.2f : 1 / 1.2f, pt.x, pt.y);
					}
					return 0;
				}
				case WM_SETCURSOR:
					if (LOWORD(lp) == HTCLIENT) {
						POINT pt; GetCursorPos(&pt); ScreenToClient(m_hWnd, &pt);
						if (InCanvas(pt.x, pt.y) && !m_img.Empty()) {
							LPCWSTR cur = (m_spaceDown || m_panning) ? IDC_SIZEALL : (m_tool == T_TEXT ? IDC_IBEAM : (m_tool == T_SMART ? IDC_HAND : IDC_CROSS));
							if (m_text.Active && !m_pickStyleOnly) { float ix, iy; ScreenToImage(pt.x, pt.y, ix, iy); if (m_text.Box.Inflate(6).Contains((int)ix, (int)iy)) cur = IDC_SIZEALL; }
							SetCursor(LoadCursor(NULL, cur));
							return TRUE;
						}
					}
					break;
				case WM_KEYDOWN:
					if (OnKey(wp)) return 0;
					break;
				case WM_KEYUP:
					if (wp == VK_SPACE) m_spaceDown = false;
					return 0;
				case WM_DROPFILES: {
					HDROP drop = (HDROP)wp;
					wchar_t file[MAX_PATH * 2];
					if (DragQueryFileW(drop, 0, file, MAX_PATH * 2)) OpenPath(file);
					DragFinish(drop);
					return 0;
				}
				case WM_CLOSE:
					if (!AskSaveChanges()) return 0;
					DestroyWindow(m_hWnd);
					return 0;
				case WM_DESTROY:
					RegisterThemedWindow(m_hWnd, false);
					KillTimer(m_hWnd, 1);
					m_bClosed = true;
					return 0;
			}
			return DefWindowProcW(m_hWnd, msg, wp, lp);
		}

		static LRESULT CALLBACK StaticProc(HWND hWnd, UINT msg, WPARAM wp, LPARAM lp) {
			Editor* e = (Editor*)GetWindowLongPtrW(hWnd, GWLP_USERDATA);
			if (msg == WM_NCCREATE) {
				e = (Editor*)((CREATESTRUCTW*)lp)->lpCreateParams;
				SetWindowLongPtrW(hWnd, GWLP_USERDATA, (LONG_PTR)e);
				e->m_hWnd = hWnd;
			}
			return e ? e->WndProc(msg, wp, lp) : DefWindowProcW(hWnd, msg, wp, lp);
		}

		void Run(HWND hOwner) {
			EnsureGdiplus();
			INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_STANDARD_CLASSES };
			InitCommonControlsEx(&icc);
			WNDCLASSEXW wc = { sizeof(wc) };
			wc.style = CS_DBLCLKS;
			wc.lpfnWndProc = StaticProc;
			wc.hInstance = GetModuleHandleW(NULL);
			wc.hCursor = LoadCursor(NULL, IDC_ARROW);
			wc.hIcon = LoadIcon(GetModuleHandleW(NULL), MAKEINTRESOURCE(1));
			if (!wc.hIcon) wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
			wc.lpszClassName = L"LucidViewerEditor";
			RegisterClassExW(&wc);
			// 80 % of the work area of the monitor of the owner (or the cursor)
			MONITORINFO mi = { sizeof(mi) };
			POINT pt; GetCursorPos(&pt);
			GetMonitorInfoW(hOwner ? MonitorFromWindow(hOwner, MONITOR_DEFAULTTONEAREST) : MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi);
			RECT wa = mi.rcWork;
			int w = (wa.right - wa.left) * 85 / 100, h = (wa.bottom - wa.top) * 85 / 100;
			HWND hWnd = CreateWindowExW(0, wc.lpszClassName, L"Lucid Viewer", WS_OVERLAPPEDWINDOW, wa.left + (wa.right - wa.left - w) / 2, wa.top + (wa.bottom - wa.top - h) / 2,
				w, h, NULL, NULL, wc.hInstance, this);
			if (!hWnd) return;
			UpdateTitle();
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

	void RunEditor(HWND hOwner, const uint32_t* bgra, int width, int height, const std::wstring& title) {
		std::unique_ptr<Editor> e(new Editor());
		if (bgra && width > 0 && height > 0) {
			Image img(width, height, 0);
			memcpy(img.Px.data(), bgra, (size_t)width * height * 4);
			e->m_img = img;
			e->m_dirty = true; // a capture is not saved yet
		}
		e->m_title = title;
		e->Run(hOwner);
	}

	void RunEditorFile(HWND hOwner, const std::wstring& path) {
		std::unique_ptr<Editor> e(new Editor());
		Image img;
		if (LoadImageFile(path, img)) { e->m_img = img; e->m_path = path; }
		e->Run(hOwner);
	}

	void RunEditorEmpty(HWND hOwner) {
		std::unique_ptr<Editor> e(new Editor());
		e->Run(hOwner);
	}
}

namespace Studio {
	void RunEditorWithImage(HWND hOwner, const Image& img, const std::wstring& title) {
		std::unique_ptr<Editor> e(new Editor());
		e->m_img = img;
		e->m_dirty = true;
		e->m_title = title;
		e->Run(hOwner);
	}
}
