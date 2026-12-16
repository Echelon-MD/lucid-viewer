// Lucid Viewer Studio: immediate mode side panel UI
#include "StudioUi.h"
#include "Studio.h"
#include "../ThemePresets.h"
#include <cwchar>
#include <set>
#include <mutex>

namespace Studio {

	const Host& GetHost();

	// ---------------------------------------------------------------- theme

	static Gdiplus::Color ToColor(uint32_t rgb) { return Gdiplus::Color(255, (BYTE)(rgb >> 16), (BYTE)(rgb >> 8), (BYTE)rgb); }
	static ThemePresets::Rgb ToRgb(uint32_t rgb) { return ThemePresets::Rgb{ (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb }; }
	static Gdiplus::Color ToColor(ThemePresets::Rgb c) { return Gdiplus::Color(255, c.R, c.G, c.B); }

	void RefreshTheme() {
		ThemeColors c;  // defaults: the dark theme with the blue accent
		const Host& host = GetHost();
		if (host.Theme) host.Theme(c);
		using ThemePresets::Mix;
		ThemePresets::Rgb window = ToRgb(c.Window), surface = ToRgb(c.Surface), control = ToRgb(c.Control), accent = ToRgb(c.Accent);
		Theme::Dark = c.Dark;
		Theme::Back = ToColor(window);
		Theme::Panel = ToColor(window);
		Theme::Toolbar = ToColor(window);
		// the image is shown on a calm background: the darkest surface, on the light theme a light gray
		Theme::Canvas = c.Dark ? ToColor(surface) : ToColor(Mix(window, ToRgb(c.Text), 0.10f));
		// on the light theme the controls are white like the background: a light gray keeps them visible
		Theme::Item = c.Dark ? ToColor(control) : ToColor(Mix(window, ToRgb(c.Text), 0.08f));
		Theme::ItemHot = c.Dark ? ToColor(c.ControlHot) : ToColor(Mix(window, ToRgb(c.Text), 0.15f));
		ThemePresets::Rgb on = Mix(c.Dark ? control : window, accent, c.Dark ? 0.62f : 0.88f);
		Theme::ItemOn = ToColor(on);
		Theme::ItemOnText = ToColor(ThemePresets::TextOn(on));
		Theme::Accent = ToColor(accent);
		Theme::Text = ToColor(c.Text);
		Theme::Dim = ToColor(c.SubText);
		Theme::Border = ToColor(c.Border);
		Theme::Danger = ToColor(c.Danger);
	}

	static std::mutex s_windowsLock;
	static std::set<HWND> s_windows;

	// title bar in the colors of the theme: dark mode (Windows 10 20H1+), caption color (Windows 11)
	static void ApplyTitleBar(HWND hWnd) {
		typedef HRESULT(WINAPI* SetAttribute)(HWND, DWORD, LPCVOID, DWORD);
		static SetAttribute setAttribute = []() -> SetAttribute {
			HMODULE h = ::LoadLibraryExW(L"dwmapi.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
			return h ? (SetAttribute)::GetProcAddress(h, "DwmSetWindowAttribute") : nullptr;
		}();
		if (!setAttribute) return;
		BOOL dark = Theme::Dark ? TRUE : FALSE;
		setAttribute(hWnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
		COLORREF caption = RGB(Theme::Toolbar.GetR(), Theme::Toolbar.GetG(), Theme::Toolbar.GetB());
		COLORREF text = RGB(Theme::Text.GetR(), Theme::Text.GetG(), Theme::Text.GetB());
		setAttribute(hWnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof(caption));
		setAttribute(hWnd, 36 /* DWMWA_TEXT_COLOR */, &text, sizeof(text));
	}

	void RegisterThemedWindow(HWND hWnd, bool bAdd) {
		if (bAdd) { RefreshTheme(); ApplyTitleBar(hWnd); }
		std::lock_guard<std::mutex> guard(s_windowsLock);
		if (bAdd) s_windows.insert(hWnd); else s_windows.erase(hWnd);
	}

	void NotifyThemeChanged() {
		RefreshTheme();
		std::lock_guard<std::mutex> guard(s_windowsLock);
		for (HWND h : s_windows) {
			if (!IsWindow(h)) continue;
			ApplyTitleBar(h);
			::RedrawWindow(h, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
		}
	}

	void AddRoundRect(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& r, float radius) {
		float d = std::min(radius * 2, std::min(r.Width, r.Height));
		if (d <= 0.5f) { path.AddRectangle(r); return; }
		path.AddArc(r.X, r.Y, d, d, 180, 90);
		path.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
		path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
		path.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
		path.CloseFigure();
	}

	Ui::~Ui() {
		delete m_font; delete m_small; delete m_bold;
		delete m_measure; delete m_measureBmp;
	}

	void Ui::Begin(EPass pass, Gdiplus::Graphics* g, const Gdiplus::RectF& area, int mouseX, int mouseY) {
		m_pass = pass;
		if (!g) {
			if (!m_measure) { m_measureBmp = new Gdiplus::Bitmap(4, 4, PixelFormat32bppARGB); m_measure = new Gdiplus::Graphics(m_measureBmp); }
			g = m_measure;
		}
		g->SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
		m_g = g;
		Area = area;
		m_mx = mouseX; m_my = mouseY;
		m_changed = false;
		if (m_fontScale != Scale || !m_font) {
			delete m_font; delete m_small; delete m_bold;
			Gdiplus::FontFamily fam(L"Segoe UI");
			Gdiplus::FontFamily* pFam = fam.GetLastStatus() == Gdiplus::Ok ? fam.Clone() : Gdiplus::FontFamily::GenericSansSerif()->Clone();
			m_font = new Gdiplus::Font(pFam, S(13), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
			m_small = new Gdiplus::Font(pFam, S(11.5f), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
			m_bold = new Gdiplus::Font(pFam, S(13.5f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
			delete pFam;
			m_fontScale = Scale;
		}
		m_y = Area.Y - ScrollY + S(8);
		if (IsPaint()) {
			Gdiplus::SolidBrush b(Theme::Panel);
			m_g->FillRectangle(&b, Area);
			m_g->SetClip(Area);
		}
	}

	void Ui::End() {
		ContentHeight = m_y + ScrollY - Area.Y + S(12);
		if (IsPaint()) m_g->ResetClip();
		if (m_pass == PASS_UP) ClearActive();
	}

	Gdiplus::RectF Ui::Next(float h) {
		Gdiplus::RectF r(Area.X + S(10), m_y, Area.Width - S(20), S(h));
		m_y += S(h) + S(4);
		return r;
	}

	bool Ui::Hover(const Gdiplus::RectF& r) const {
		return m_mx >= r.X && m_mx < r.X + r.Width && m_my >= r.Y && m_my < r.Y + r.Height &&
			m_my >= Area.Y && m_my < Area.Y + Area.Height && m_mx >= Area.X && m_mx < Area.X + Area.Width;
	}

	void Ui::Fill(const Gdiplus::RectF& r, const Gdiplus::Color& c, float radius) {
		Gdiplus::GraphicsPath p;
		AddRoundRect(p, r, S(radius));
		Gdiplus::SolidBrush b(c);
		m_g->FillPath(&b, &p);
	}

	void Ui::DrawTextIn(const std::wstring& text, const Gdiplus::RectF& r, Gdiplus::Font* f, const Gdiplus::Color& c, int align, bool bVCenter) {
		if (!IsPaint()) return;
		Gdiplus::StringFormat fmt;
		fmt.SetAlignment(align == 0 ? Gdiplus::StringAlignmentNear : align == 1 ? Gdiplus::StringAlignmentCenter : Gdiplus::StringAlignmentFar);
		fmt.SetLineAlignment(bVCenter ? Gdiplus::StringAlignmentCenter : Gdiplus::StringAlignmentNear);
		fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
		if (bVCenter) fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
		Gdiplus::SolidBrush b(c);
		m_g->SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
		m_g->DrawString(text.c_str(), -1, f, r, &fmt, &b);
	}

	void Ui::Header(const std::wstring& text) {
		Gdiplus::RectF r = Next(26);
		if (IsPaint()) DrawTextIn(text, r, m_bold, Theme::Text);
	}

	void Ui::Label(const std::wstring& text, bool bDim, float size) {
		// wraps: height from the measured text
		Gdiplus::RectF box;
		m_g->MeasureString(text.c_str(), -1, size > 0 ? m_font : (bDim ? m_small : m_font), Gdiplus::RectF(0, 0, Area.Width - S(20), 10000), &box);
		float h = box.Height / Scale + 2;
		Gdiplus::RectF r = Next(h);
		if (IsPaint()) DrawTextIn(text, r, bDim ? m_small : m_font, bDim ? Theme::Dim : Theme::Text, 0, false);
	}

	void Ui::Space(float h) { m_y += S(h); }

	void Ui::Separator() {
		Gdiplus::RectF r = Next(1);
		if (IsPaint()) { Gdiplus::SolidBrush b(Theme::Border); m_g->FillRectangle(&b, r.X, r.Y, r.Width, std::max(1.0f, S(1))); }
	}

	bool Ui::Button(const char* id, const std::wstring& text, bool bOn, bool bEnabled, float width) {
		Gdiplus::RectF r = Next(30);
		if (width > 0) r.Width = S(width);
		bool hover = bEnabled && Hover(r);
		if (IsPaint()) {
			Fill(r, bOn ? Theme::ItemOn : (hover ? Theme::ItemHot : Theme::Item));
			DrawTextIn(text, r, m_font, !bEnabled ? Theme::Dim : (bOn ? Theme::ItemOnText : Theme::Text), 1);
			return false;
		}
		if (!bEnabled) return false;
		if (m_pass == PASS_DOWN && hover) SetActive(id);
		if (m_pass == PASS_UP && IsActive(id) && hover) { ClearActive(); return true; }
		return false;
	}

	int Ui::ButtonRow(const char* id, const std::vector<std::wstring>& texts, int nOn) {
		int n = (int)texts.size();
		if (n == 0) return -1;
		// one row when every text fits, else two rows: no cut texts on a narrow panel
		float gap = S(4), full = Area.Width - S(20);
		int perRow = n;
		for (const std::wstring& t : texts) {
			Gdiplus::RectF box;
			m_g->MeasureString(t.c_str(), -1, m_small, Gdiplus::PointF(0, 0), &box);
			if (box.Width - S(2) > (full - gap * (n - 1)) / n) { perRow = (n + 1) / 2; break; }
		}
		int clicked = -1;
		for (int first = 0; first < n; first += perRow) {
			int count = std::min(perRow, n - first);
			Gdiplus::RectF row = Next(30);
			float w = (row.Width - gap * (count - 1)) / count;
			for (int k = 0; k < count; k++) {
				int i = first + k;
				Gdiplus::RectF r(row.X + k * (w + gap), row.Y, w, row.Height);
				std::string bid = std::string(id) + "#" + std::to_string(i);
				bool hover = Hover(r);
				if (IsPaint()) {
					Fill(r, i == nOn ? Theme::ItemOn : (hover ? Theme::ItemHot : Theme::Item));
					DrawTextIn(texts[i], r, m_small, i == nOn ? Theme::ItemOnText : Theme::Text, 1);
				} else if (m_pass == PASS_DOWN && hover) {
					SetActive(bid.c_str());
				} else if (m_pass == PASS_UP && IsActive(bid.c_str()) && hover) {
					clicked = i;
				}
			}
		}
		return clicked;
	}

	bool Ui::Toggle(const char* id, const std::wstring& text, bool& value) {
		Gdiplus::RectF r = Next(26);
		bool hover = Hover(r);
		if (IsPaint()) {
			DrawTextIn(text, Gdiplus::RectF(r.X, r.Y, r.Width - S(44), r.Height), m_font, Theme::Text);
			Gdiplus::RectF sw(r.X + r.Width - S(38), r.Y + S(5), S(36), S(16));
			Fill(sw, value ? Theme::ItemOn : Theme::Item, 8);
			Gdiplus::SolidBrush k(value ? Theme::ItemOnText : Theme::Text);
			float kx = value ? sw.X + sw.Width - S(14) : sw.X + S(2);
			m_g->FillEllipse(&k, kx, sw.Y + S(2), S(12), S(12));
			return false;
		}
		if (m_pass == PASS_DOWN && hover) SetActive(id);
		if (m_pass == PASS_UP && IsActive(id) && hover) { value = !value; MarkChanged(); return true; }
		return false;
	}

	bool Ui::Slider(const char* id, const std::wstring& text, float& value, float vmin, float vmax, float vdefault, int decimals, const wchar_t* unit) {
		Gdiplus::RectF r = Next(36);
		Gdiplus::RectF track(r.X + S(2), r.Y + S(24), r.Width - S(4), S(4));
		bool hover = Hover(r);
		if (IsPaint()) {
			wchar_t buf[64];
			swprintf(buf, 64, L"%.*f%ls", decimals, value, unit ? unit : L"");
			bool bDefault = std::fabs(value - vdefault) < 1e-4f;
			DrawTextIn(text, Gdiplus::RectF(r.X, r.Y, r.Width * 0.7f, S(20)), m_font, Theme::Text);
			DrawTextIn(buf, Gdiplus::RectF(r.X + r.Width * 0.5f, r.Y, r.Width * 0.5f, S(20)), m_font, bDefault ? Theme::Dim : Theme::Accent, 2);
			Fill(track, Theme::Item, 2);
			float t = (value - vmin) / (vmax - vmin);
			float zero = (std::min(std::max(vdefault, vmin), vmax) - vmin) / (vmax - vmin);
			float a = std::min(t, zero), b = std::max(t, zero);
			Fill(Gdiplus::RectF(track.X + track.Width * a, track.Y, track.Width * (b - a), track.Height), Theme::Accent, 2);
			Gdiplus::SolidBrush k(hover || IsActive(id) ? (Theme::Dark ? Gdiplus::Color(255, 255, 255, 255) : Theme::Accent) : Theme::Text);
			m_g->FillEllipse(&k, track.X + track.Width * t - S(6), track.Y - S(4), S(12), S(12));
			return false;
		}
		auto setFromMouse = [&]() {
			float t = std::min(1.0f, std::max(0.0f, (m_mx - track.X) / track.Width));
			float v = vmin + t * (vmax - vmin);
			float step = std::pow(10.0f, (float)-decimals);
			v = std::round(v / step) * step;
			// snap to the default value near it
			if (std::fabs(v - vdefault) < (vmax - vmin) * 0.012f) v = vdefault;
			if (v != value) { value = v; MarkChanged(); return true; }
			return false;
		};
		if (m_pass == PASS_DOUBLE && hover) { if (value != vdefault) { value = vdefault; MarkChanged(); return true; } return false; }
		if (m_pass == PASS_DOWN && hover && m_my >= r.Y + S(16)) { SetActive(id); return setFromMouse(); }
		if (m_pass == PASS_DOWN && hover) { SetActive(id); return false; }
		if (m_pass == PASS_MOVE && IsActive(id)) return setFromMouse();
		return false;
	}

	bool Ui::SliderInt(const char* id, const std::wstring& text, int& value, int vmin, int vmax, int vdefault) {
		float v = (float)value;
		bool b = Slider(id, text, v, (float)vmin, (float)vmax, (float)vdefault, 0);
		value = (int)std::lround(v);
		return b;
	}

	bool Ui::ColorButton(const char* id, const std::wstring& text, uint32_t& color) {
		Gdiplus::RectF r = Next(28);
		bool hover = Hover(r);
		if (IsPaint()) {
			Fill(r, hover ? Theme::ItemHot : Theme::Item);
			DrawTextIn(text, Gdiplus::RectF(r.X + S(8), r.Y, r.Width - S(50), r.Height), m_font, Theme::Text);
			Gdiplus::RectF sw(r.X + r.Width - S(36), r.Y + S(5), S(28), S(18));
			// checker for transparency
			Gdiplus::SolidBrush w(Gdiplus::Color(255, 200, 200, 200)), g2(Gdiplus::Color(255, 120, 120, 120));
			m_g->FillRectangle(&w, sw);
			m_g->FillRectangle(&g2, sw.X, sw.Y, sw.Width / 2, sw.Height / 2);
			m_g->FillRectangle(&g2, sw.X + sw.Width / 2, sw.Y + sw.Height / 2, sw.Width / 2, sw.Height / 2);
			Gdiplus::SolidBrush c(Gdiplus::Color(ChA(color), ChR(color), ChG(color), ChB(color)));
			m_g->FillRectangle(&c, sw);
			return false;
		}
		if (m_pass == PASS_DOWN && hover) SetActive(id);
		if (m_pass == PASS_UP && IsActive(id) && hover) {
			ClearActive();
			static COLORREF custom[16] = { RGB(255, 255, 255), RGB(0, 0, 0), RGB(230, 50, 50), RGB(255, 200, 0), RGB(40, 180, 90), RGB(40, 120, 255), RGB(160, 80, 220), RGB(255, 120, 180) };
			CHOOSECOLORW cc = {};
			cc.lStructSize = sizeof(cc);
			cc.hwndOwner = Wnd;
			cc.rgbResult = RGB(ChR(color), ChG(color), ChB(color));
			cc.lpCustColors = custom;
			cc.Flags = CC_FULLOPEN | CC_RGBINIT;
			if (ChooseColorW(&cc)) {
				color = MakePx(GetRValue(cc.rgbResult), GetGValue(cc.rgbResult), GetBValue(cc.rgbResult), 255);
				MarkChanged();
				return true;
			}
		}
		return false;
	}

	bool Ui::ListItem(const char* id, const std::wstring& text, const std::wstring& detail, bool bSelected, Gdiplus::Color marker) {
		Gdiplus::RectF r = Next(detail.empty() ? 28.0f : 40.0f);
		bool hover = Hover(r);
		if (IsPaint()) {
			Fill(r, bSelected ? Theme::ItemOn : (hover ? Theme::ItemHot : Theme::Item));
			float x = r.X + S(8);
			if (marker.GetA()) {
				Gdiplus::SolidBrush mb(marker);
				m_g->FillRectangle(&mb, x, r.Y + r.Height / 2 - S(5), S(10), S(10));
				x += S(16);
			}
			Gdiplus::Color textColor = bSelected ? Theme::ItemOnText : Theme::Text;
			if (detail.empty()) {
				DrawTextIn(text, Gdiplus::RectF(x, r.Y, r.X + r.Width - x - S(6), r.Height), m_font, textColor);
			} else {
				DrawTextIn(text, Gdiplus::RectF(x, r.Y + S(3), r.X + r.Width - x - S(6), S(18)), m_font, textColor);
				DrawTextIn(detail, Gdiplus::RectF(x, r.Y + S(20), r.X + r.Width - x - S(6), S(16)), m_small, bSelected ? textColor : Theme::Dim);
			}
			return false;
		}
		if (m_pass == PASS_DOWN && hover) SetActive(id);
		if (m_pass == PASS_UP && IsActive(id) && hover) { ClearActive(); return true; }
		return false;
	}

	bool Ui::Section(const char* id, const std::wstring& text, bool& open) {
		Space(2);
		Gdiplus::RectF r = Next(26);
		bool hover = Hover(r);
		if (IsPaint()) {
			if (hover) Fill(r, Theme::ItemHot);
			DrawTextIn(std::wstring(open ? L"\u25be  " : L"\u25b8  ") + text, Gdiplus::RectF(r.X + S(4), r.Y, r.Width - S(4), r.Height), m_bold, Theme::Text);
			return false;
		}
		if (m_pass == PASS_DOWN && hover) SetActive(id);
		if (m_pass == PASS_UP && IsActive(id) && hover) { open = !open; ClearActive(); return true; }
		return false;
	}

	Gdiplus::RectF Ui::Reserve(float height) { return Next(height); }

	bool Ui::HitReserve(const Gdiplus::RectF& r) const { return !IsPaint() && Hover(r); }
}
