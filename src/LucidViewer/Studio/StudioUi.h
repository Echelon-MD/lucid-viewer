#pragma once

// A small immediate mode UI for the side panels of the editor and the collage window (dark theme, GDI+).
// The same build function runs for painting and for each mouse event: widgets draw themselves in the paint pass
// and report clicks and changes in the event pass.

#include "StudioWin.h"
#include <map>

namespace Studio {

	// Colors of the panels, set from the viewer's theme by RefreshTheme() before each paint
	namespace Theme {
		inline Gdiplus::Color Back(255, 26, 26, 29);      // window background around the panels
		inline Gdiplus::Color Panel(255, 26, 26, 29);     // side panel
		inline Gdiplus::Color Toolbar(255, 26, 26, 29);   // tool bar and status bar
		inline Gdiplus::Color Canvas(255, 20, 20, 23);    // behind the image
		inline Gdiplus::Color Item(255, 38, 38, 43);      // buttons, slider tracks
		inline Gdiplus::Color ItemHot(255, 50, 50, 57);   // button under the mouse
		inline Gdiplus::Color ItemOn(255, 61, 113, 170);  // selected tool / tab / switched on
		inline Gdiplus::Color ItemOnText(255, 255, 255, 255);
		inline Gdiplus::Color Accent(255, 76, 163, 255);
		inline Gdiplus::Color Text(255, 240, 240, 244);
		inline Gdiplus::Color Dim(255, 152, 154, 165);
		inline Gdiplus::Color Border(255, 48, 48, 56);
		inline Gdiplus::Color Danger(255, 196, 56, 66);
		inline bool Dark = true;
	}
	void RefreshTheme();                         // reads the colors from the host (Host::Theme)
	void RegisterThemedWindow(HWND hWnd, bool bAdd); // windows repainted by NotifyThemeChanged

	class Ui {
	public:
		enum EPass { PASS_PAINT, PASS_DOWN, PASS_MOVE, PASS_UP, PASS_DOUBLE };

		HWND Wnd = NULL;
		float Scale = 1.0f;            // DPI scale
		Gdiplus::RectF Area;           // panel area in window coordinates
		float ScrollY = 0;
		float ContentHeight = 0;       // total height of the last layout (for scrolling)

		// call before each pass
		void Begin(EPass pass, Gdiplus::Graphics* g, const Gdiplus::RectF& area, int mouseX, int mouseY);
		void End();

		// layout
		void Header(const std::wstring& text);
		void Label(const std::wstring& text, bool bDim = false, float size = 0);
		void Space(float h = 6);
		void Separator();
		bool Button(const char* id, const std::wstring& text, bool bOn = false, bool bEnabled = true, float width = 0);
		// several buttons in one row: returns the index of the clicked one or -1
		int ButtonRow(const char* id, const std::vector<std::wstring>& texts, int nOn = -1);
		bool Toggle(const char* id, const std::wstring& text, bool& value);
		bool Slider(const char* id, const std::wstring& text, float& value, float vmin, float vmax, float vdefault, int decimals = 0, const wchar_t* unit = L"");
		bool SliderInt(const char* id, const std::wstring& text, int& value, int vmin, int vmax, int vdefault);
		bool ColorButton(const char* id, const std::wstring& text, uint32_t& color);
		bool ListItem(const char* id, const std::wstring& text, const std::wstring& detail, bool bSelected, Gdiplus::Color marker = Gdiplus::Color(0, 0, 0, 0));
		bool Section(const char* id, const std::wstring& text, bool& open);
		// reserves a rectangle for custom drawing (curves, histogram); returns it in window coordinates
		Gdiplus::RectF Reserve(float height);
		bool HitReserve(const Gdiplus::RectF& r) const;  // mouse in the reserved rect in an event pass

		bool IsPaint() const { return m_pass == PASS_PAINT; }
		bool IsActive(const char* id) const { return m_active == id; }
		bool HasActive() const { return !m_active.empty(); }
		EPass Pass() const { return m_pass; }
		int MouseX() const { return m_mx; }
		int MouseY() const { return m_my; }
		Gdiplus::Graphics* G() const { return m_g; }
		Gdiplus::Font* Font() const { return m_font; }
		Gdiplus::Font* SmallFont() const { return m_small; }
		Gdiplus::Font* BoldFont() const { return m_bold; }
		void SetActive(const char* id) { m_active = id ? id : ""; }
		void ClearActive() { m_active.clear(); }
		bool Changed() const { return m_changed; }  // a widget changed a value in this pass
		void MarkChanged() { m_changed = true; }

		// text drawing helper
		void DrawTextIn(const std::wstring& text, const Gdiplus::RectF& r, Gdiplus::Font* f, const Gdiplus::Color& c, int align = 0, bool bVCenter = true);
		~Ui();

	private:
		EPass m_pass = PASS_PAINT;
		Gdiplus::Graphics* m_g = nullptr;
		Gdiplus::Font* m_font = nullptr;
		Gdiplus::Font* m_small = nullptr;
		Gdiplus::Font* m_bold = nullptr;
		Gdiplus::Bitmap* m_measureBmp = nullptr;   // event passes measure text the same way as the paint pass
		Gdiplus::Graphics* m_measure = nullptr;
		float m_fontScale = 0;
		float m_y = 0;
		int m_mx = 0, m_my = 0;
		std::string m_active;
		bool m_changed = false;
		std::map<std::string, float> m_sliderGrab;

		float S(float v) const { return v * Scale; }
		Gdiplus::RectF Next(float h);
		bool Hover(const Gdiplus::RectF& r) const;
		void Fill(const Gdiplus::RectF& r, const Gdiplus::Color& c, float radius = 4);
	};

	// Rounded rectangle path
	void AddRoundRect(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& r, float radius);
}
