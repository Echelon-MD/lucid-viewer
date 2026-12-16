#include "StdAfx.h"
#include "DarkUI.h"
#include "SettingsProvider.h"
#include "CoreUtils.h"
#include "UIGraphics.h"
#include "ThemePresets.h"
#include <uxtheme.h>
#include <gdiplus.h>
#include <richedit.h>
#include <map>
#include <vector>

#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "comctl32.lib")

namespace DarkUI {

static int s_nForcedTheme = -1;
static std::map<COLORREF, HBRUSH> s_brushes;
static const TCHAR* BACKGROUND_PROPERTY = _T("LucidViewer.DarkUI.Background");

static const CPalette s_darkBase = {
	RGB(26, 26, 29),    // Window
	RGB(20, 20, 23),    // Surface
	RGB(38, 38, 43),    // Control
	RGB(50, 50, 57),    // ControlHot
	RGB(240, 240, 244), // Text
	RGB(152, 154, 165), // SubText
	RGB(48, 48, 56),    // Border
	RGB(76, 163, 255),  // Accent
	RGB(12, 14, 18),    // AccentText
	RGB(46, 54, 68),    // Selection
	RGB(62, 62, 72),    // ControlPressed
	RGB(82, 84, 96),    // BorderStrong
	RGB(30, 58, 92),    // AccentSoft
	RGB(196, 56, 66)    // Danger
};
static const CPalette s_lightBase = {
	RGB(245, 246, 248), // Window
	RGB(252, 252, 254), // Surface
	RGB(255, 255, 255), // Control
	RGB(236, 238, 243), // ControlHot
	RGB(22, 24, 28),    // Text
	RGB(98, 102, 114),  // SubText
	RGB(218, 221, 228), // Border
	RGB(0, 103, 192),   // Accent
	RGB(255, 255, 255), // AccentText
	RGB(226, 237, 250), // Selection
	RGB(222, 226, 234), // ControlPressed
	RGB(172, 178, 190), // BorderStrong
	RGB(214, 232, 252), // AccentSoft
	RGB(196, 43, 28)    // Danger
};

static CPalette s_activePalette = s_darkBase;
static bool s_bPaletteInitialized = false;
static bool s_bPaletteDark = true;

static bool ReadWindowsAccentColor(COLORREF& outColor) {
	DWORD dwAccent = 0, dwSize = sizeof(dwAccent);
	if (::RegGetValue(HKEY_CURRENT_USER, _T("Software\\Microsoft\\Windows\\DWM"),
		_T("AccentColor"), RRF_RT_REG_DWORD, NULL, &dwAccent, &dwSize) == ERROR_SUCCESS) {
		// Registry stores ABGR
		outColor = RGB(dwAccent & 0xFF, (dwAccent >> 8) & 0xFF, (dwAccent >> 16) & 0xFF);
		return true;
	}
	return false;
}

bool IsDark() {
	if (s_nForcedTheme >= 0) return s_nForcedTheme == 1;
	return CSettingsProvider::This().ChromeDarkTheme();
}

void RefreshTheme() {
	HIGHCONTRAST hc{ 0 };
	hc.cbSize = sizeof(hc);
	if (::SystemParametersInfo(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON) != 0) {
		COLORREF bg = ::GetSysColor(COLOR_WINDOW);
		COLORREF fg = ::GetSysColor(COLOR_WINDOWTEXT);
		COLORREF hi = ::GetSysColor(COLOR_HIGHLIGHT);
		COLORREF hiText = ::GetSysColor(COLOR_HIGHLIGHTTEXT);
		COLORREF sub = ::GetSysColor(COLOR_GRAYTEXT);
		s_activePalette = {
			bg, bg, bg, hi, fg, sub, fg, hi, hiText, hi, hi, fg, bg, hi
		};
		s_bPaletteInitialized = true;
		s_bPaletteDark = CoreUtils::RelativeLuminance(GetRValue(bg), GetGValue(bg), GetBValue(bg)) < 0.4f;
		return;
	}
	bool bDark = IsDark();
	s_activePalette = bDark ? s_darkBase : s_lightBase;
	s_bPaletteDark = bDark;
	s_bPaletteInitialized = true;

	// Lucid Viewer: accent color and background tone chosen by the user (ThemePresets.h)
	using namespace ThemePresets;
	CSettingsProvider& settings = CSettingsProvider::This();
	ETone eTone = FindTone(settings.BackgroundTone());
	CPalette& p = s_activePalette;
	if (eTone == TONE_BLACK && bDark) {
		p.Window = RGB(8, 8, 9);
		p.Surface = RGB(0, 0, 0);
		p.Control = RGB(24, 24, 27);
		p.ControlHot = RGB(36, 36, 40);
		p.ControlPressed = RGB(48, 48, 54);
		p.Border = RGB(32, 32, 36);
		p.BorderStrong = RGB(64, 64, 72);
	}

	int nAccent = FindAccent(settings.AccentColor());
	COLORREF accent = p.Accent;
	COLORREF sysAccent = 0;
	if (nAccent < 0 && s_nForcedTheme < 0 && ReadWindowsAccentColor(sysAccent)) {
		uint8_t r = 0, g = 0, b = 0;
		CoreUtils::EnsureAccentContrast(GetRValue(sysAccent), GetGValue(sysAccent), GetBValue(sysAccent), bDark, r, g, b);
		accent = RGB(r, g, b);
	} else {
		const ThemePresets::Accent& a = ACCENTS[nAccent < 0 ? 0 : nAccent];
		Rgb c = bDark ? a.Dark : a.Light;
		accent = RGB(c.R, c.G, c.B);
	}
	Rgb rgbAccent{ GetRValue(accent), GetGValue(accent), GetBValue(accent) };
	p.Accent = accent;
	Rgb onAccent = TextOn(rgbAccent);
	p.AccentText = RGB(onAccent.R, onAccent.G, onAccent.B);

	if (eTone == TONE_TINTED) {
		auto tint = [&](COLORREF& c, float t) {
			Rgb m = Mix(Rgb{ GetRValue(c), GetGValue(c), GetBValue(c) }, rgbAccent, t);
			c = RGB(m.R, m.G, m.B);
		};
		tint(p.Window, bDark ? 0.06f : 0.05f);
		tint(p.Surface, bDark ? 0.05f : 0.03f);
		tint(p.Control, bDark ? 0.08f : 0.03f);
		tint(p.ControlHot, bDark ? 0.10f : 0.08f);
		tint(p.ControlPressed, bDark ? 0.12f : 0.12f);
		tint(p.Border, bDark ? 0.14f : 0.12f);
		tint(p.BorderStrong, bDark ? 0.16f : 0.14f);
	}
	// the default (blue, neutral) keeps the hand tuned colors of the base palette
	if (nAccent != 0 || eTone != TONE_NEUTRAL) {
		p.AccentSoft = UIGraphics::BlendColor(p.Surface, p.Accent, bDark ? 0.24f : 0.16f);
		p.Selection = UIGraphics::BlendColor(p.Surface, p.Accent, bDark ? 0.20f : 0.14f);
	}
}

void ForceTheme(int nDark) {
	s_nForcedTheme = nDark;
	RefreshTheme();
}

const CPalette& Colors() {
	bool bDark = IsDark();
	if (!s_bPaletteInitialized || s_bPaletteDark != bDark) {
		RefreshTheme();
	}
	return s_activePalette;
}

HBRUSH Brush(COLORREF color) {
	auto it = s_brushes.find(color);
	if (it != s_brushes.end()) return it->second;
	HBRUSH hBrush = ::CreateSolidBrush(color);
	s_brushes[color] = hBrush;
	return hBrush;
}

static int Scale(HWND hWnd, int n) {
	HDC hDC = ::GetDC(hWnd);
	int nDpi = ::GetDeviceCaps(hDC, LOGPIXELSX);
	::ReleaseDC(hWnd, hDC);
	return ::MulDiv(n, nDpi, 96);
}

///////////////////////////////////////////////////////////////////////////////////
// Themes
///////////////////////////////////////////////////////////////////////////////////

typedef BOOL (WINAPI *AllowDarkModeForWindowFn)(HWND, BOOL);
typedef int (WINAPI *SetPreferredAppModeFn)(int);

static AllowDarkModeForWindowFn GetAllowDarkModeForWindow() {
	static AllowDarkModeForWindowFn pFunction = NULL;
	static bool bLoaded = false;
	if (!bLoaded) {
		bLoaded = true;
		OSVERSIONINFOEXW info = { sizeof(info) };
		typedef LONG (WINAPI *RtlGetVersionFn)(OSVERSIONINFOEXW*);
		RtlGetVersionFn rtlGetVersion = (RtlGetVersionFn)::GetProcAddress(::GetModuleHandle(_T("ntdll.dll")), "RtlGetVersion");
		if (rtlGetVersion != NULL) rtlGetVersion(&info);
		if (info.dwBuildNumber >= 18362) {
			HMODULE hUxTheme = ::LoadLibrary(_T("uxtheme.dll"));
			if (hUxTheme != NULL) {
				pFunction = (AllowDarkModeForWindowFn)::GetProcAddress(hUxTheme, MAKEINTRESOURCEA(133));
				SetPreferredAppModeFn setPreferredAppMode = (SetPreferredAppModeFn)::GetProcAddress(hUxTheme, MAKEINTRESOURCEA(135));
				// the main window sets the mode too, here for windows shown without it (UI test)
				if (setPreferredAppMode != NULL && IsDark()) setPreferredAppMode(2);
			}
		}
	}
	return pFunction;
}

static DWORD GetWinBuildNumber() {
	static DWORD s_build = 0;
	static bool s_loaded = false;
	if (!s_loaded) {
		s_loaded = true;
		OSVERSIONINFOEXW info = { sizeof(info) };
		typedef LONG (WINAPI *RtlGetVersionFn)(OSVERSIONINFOEXW*);
		RtlGetVersionFn rtlGetVersion = (RtlGetVersionFn)::GetProcAddress(::GetModuleHandle(_T("ntdll.dll")), "RtlGetVersion");
		if (rtlGetVersion != NULL && rtlGetVersion(&info) == 0) s_build = info.dwBuildNumber;
	}
	return s_build;
}

typedef HRESULT (WINAPI *DwmSetWindowAttributeFn)(HWND, DWORD, LPCVOID, DWORD);

static DwmSetWindowAttributeFn GetDwmSetWindowAttribute() {
	static DwmSetWindowAttributeFn dwmSetWindowAttribute = NULL;
	static bool bLoaded = false;
	if (!bLoaded) {
		bLoaded = true;
		HMODULE hDwm = ::LoadLibrary(_T("dwmapi.dll"));
		if (hDwm != NULL) dwmSetWindowAttribute = (DwmSetWindowAttributeFn)::GetProcAddress(hDwm, "DwmSetWindowAttribute");
	}
	return dwmSetWindowAttribute;
}

static void SetDarkTitleBar(HWND hWnd, bool bDark) {
	DwmSetWindowAttributeFn dwmSetWindowAttribute = GetDwmSetWindowAttribute();
	if (dwmSetWindowAttribute == NULL) return;
	BOOL bValue = bDark ? TRUE : FALSE;
	if (FAILED(dwmSetWindowAttribute(hWnd, 20, &bValue, sizeof(bValue)))) {
		dwmSetWindowAttribute(hWnd, 19, &bValue, sizeof(bValue));
	}
	// Windows 11+: harmonize window border color with active theme
	if (GetWinBuildNumber() >= 22000) {
		COLORREF borderCol = Colors().Border;
		dwmSetWindowAttribute(hWnd, 34 /* DWMWA_BORDER_COLOR */, &borderCol, sizeof(borderCol));
	}
}

void SetRoundedCorners(HWND hWnd, bool bSmall) {
	if (GetWinBuildNumber() < 22000) return;
	DwmSetWindowAttributeFn dwmSetWindowAttribute = GetDwmSetWindowAttribute();
	if (dwmSetWindowAttribute == NULL) return;
	DWORD pref = bSmall ? 3 /* DWMWCP_ROUNDSMALL */ : 2 /* DWMWCP_ROUND */;
	dwmSetWindowAttribute(hWnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &pref, sizeof(pref));
}

// The header of a list view sends its custom draw notification to the list view: light text on the dark header
static LRESULT CALLBACK ListViewSubclassProc(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR) {
	if (nMsg == WM_NOTIFY && IsDark()) {
		NMHDR* pHeader = (NMHDR*)lParam;
		if (pHeader->code == NM_CUSTOMDRAW && pHeader->hwndFrom == ListView_GetHeader(hWnd)) {
			NMCUSTOMDRAW* pDraw = (NMCUSTOMDRAW*)lParam;
			if (pDraw->dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
			if (pDraw->dwDrawStage == CDDS_ITEMPREPAINT) {
				::SetTextColor(pDraw->hdc, Colors().Text);
				return CDRF_DODEFAULT;
			}
		}
	}
	return ::DefSubclassProc(hWnd, nMsg, wParam, lParam);
}

void ApplyToControl(HWND hControl) {
	bool bDark = IsDark();
	AllowDarkModeForWindowFn allowDarkModeForWindow = GetAllowDarkModeForWindow();
	if (allowDarkModeForWindow != NULL) allowDarkModeForWindow(hControl, bDark ? TRUE : FALSE);
	TCHAR sClass[64] = { 0 };
	::GetClassName(hControl, sClass, 64);
	LPCWSTR sTheme = NULL;
	if (_tcsicmp(sClass, _T("Edit")) == 0 || _tcsicmp(sClass, _T("ComboBox")) == 0) {
		sTheme = bDark ? L"DarkMode_CFD" : L"Explorer";
	} else if (_tcsicmp(sClass, WC_LISTVIEW) == 0 || _tcsicmp(sClass, WC_TREEVIEW) == 0) {
		sTheme = bDark ? L"DarkMode_Explorer" : L"Explorer";
		if (_tcsicmp(sClass, WC_LISTVIEW) == 0) {
			const CPalette& colors = Colors();
			ListView_SetBkColor(hControl, colors.Surface);
			ListView_SetTextBkColor(hControl, colors.Surface);
			ListView_SetTextColor(hControl, colors.Text);
			::SetWindowSubclass(hControl, ListViewSubclassProc, 1, 0);
			HWND hHeader = ListView_GetHeader(hControl);
			if (hHeader != NULL) {
				if (allowDarkModeForWindow != NULL) allowDarkModeForWindow(hHeader, bDark ? TRUE : FALSE);
				::SetWindowTheme(hHeader, bDark ? L"DarkMode_ItemsView" : L"ItemsView", NULL);
			}
		}
	} else if (_tcsicmp(sClass, WC_HEADER) == 0) {
		// the list view sets it, the header is also enumerated as child window
		sTheme = bDark ? L"DarkMode_ItemsView" : L"ItemsView";
	} else if (_tcsicmp(sClass, _T("Button")) == 0 || _tcsicmp(sClass, _T("ListBox")) == 0 || _tcsicmp(sClass, _T("ScrollBar")) == 0 ||
		_tcsicmp(sClass, _T("msctls_updown32")) == 0) {
		sTheme = bDark ? L"DarkMode_Explorer" : L"Explorer";
	} else if (_tcsnicmp(sClass, _T("RichEdit"), 8) == 0) {
		sTheme = bDark ? L"DarkMode_Explorer" : L"Explorer";
		const CPalette& colors = Colors();
		::SendMessage(hControl, EM_SETBKGNDCOLOR, 0, (LPARAM)colors.Window);
		CHARFORMAT2 cf{ 0 };
		cf.cbSize = sizeof(cf);
		cf.dwMask = CFM_COLOR;
		cf.crTextColor = colors.Text;
		::SendMessage(hControl, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&cf);
	} else if (_tcsicmp(sClass, _T("Static")) != 0) {
		// own window classes: their scroll bars
		sTheme = bDark ? L"DarkMode_Explorer" : L"Explorer";
	}
	if (sTheme != NULL) {
		::SetWindowTheme(hControl, sTheme, NULL);
		::SendMessage(hControl, WM_THEMECHANGED, 0, 0);
	}
}

static BOOL CALLBACK ApplyToChild(HWND hWnd, LPARAM) {
	ApplyToControl(hWnd);
	return TRUE;
}

void ApplyToWindow(HWND hWnd) {
	bool bDark = IsDark();
	AllowDarkModeForWindowFn allowDarkModeForWindow = GetAllowDarkModeForWindow();
	if (allowDarkModeForWindow != NULL) allowDarkModeForWindow(hWnd, bDark ? TRUE : FALSE);
	SetDarkTitleBar(hWnd, bDark);
	SetRoundedCorners(hWnd, false);
	::EnumChildWindows(hWnd, ApplyToChild, 0);
}

bool HandleWndProcMessage(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam, LRESULT& lResult, bool bHandleErase) {
	if (nMsg == WM_ERASEBKGND && bHandleErase) {
		RECT rc;
		::GetClientRect(hWnd, &rc);
		::FillRect((HDC)wParam, &rc, Brush(Colors().Window));
		lResult = 1;
		return true;
	}
	HBRUSH hBrush = CtlColor(nMsg, wParam, lParam, Colors().Window);
	if (hBrush != NULL) {
		lResult = (LRESULT)hBrush;
		return true;
	}
	if (nMsg == WM_NOTIFY) {
		if (CustomDrawButton(lParam, lResult) || CustomDrawTrackbar(lParam, lResult)) {
			return true;
		}
	}
	return false;
}

void SetBackground(HWND hParent, COLORREF color) {
	::SetProp(hParent, BACKGROUND_PROPERTY, (HANDLE)(INT_PTR)(color + 1));
}

static COLORREF GetBackground(HWND hParent) {
	INT_PTR nValue = (INT_PTR)::GetProp(hParent, BACKGROUND_PROPERTY);
	return nValue != 0 ? (COLORREF)(nValue - 1) : Colors().Window;
}

HBRUSH CtlColor(UINT nMsg, WPARAM wParam, LPARAM lParam, COLORREF background, bool bSubText) {
	const CPalette& colors = Colors();
	HDC hDC = (HDC)wParam;
	switch (nMsg) {
		case WM_CTLCOLORDLG:
			return Brush(background);
		case WM_CTLCOLORSTATIC: {
			// read only edit fields are statics too
			TCHAR sClass[16] = { 0 };
			::GetClassName((HWND)lParam, sClass, 16);
			bool bEdit = _tcsicmp(sClass, _T("Edit")) == 0;
			COLORREF back = bEdit ? colors.Control : background;
			::SetTextColor(hDC, ::IsWindowEnabled((HWND)lParam) ? (bSubText ? colors.SubText : colors.Text) : colors.SubText);
			::SetBkColor(hDC, back);
			return Brush(back);
		}
		case WM_CTLCOLOREDIT:
		case WM_CTLCOLORLISTBOX:
			::SetTextColor(hDC, colors.Text);
			::SetBkColor(hDC, colors.Control);
			return Brush(colors.Control);
		case WM_CTLCOLORBTN:
			::SetTextColor(hDC, colors.Text);
			::SetBkColor(hDC, background);
			return Brush(background);
	}
	return NULL;
}

///////////////////////////////////////////////////////////////////////////////////
// Buttons
///////////////////////////////////////////////////////////////////////////////////

static Gdiplus::Color ToColor(COLORREF color) {
	return Gdiplus::Color(255, GetRValue(color), GetGValue(color), GetBValue(color));
}

static void AddRoundRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
	float d = 2 * r;
	path.AddArc(x, y, d, d, 180, 90);
	path.AddArc(x + w - d, y, d, d, 270, 90);
	path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
	path.AddArc(x, y + h - d, d, d, 90, 90);
	path.CloseFigure();
}

static void DrawButtonText(HDC hDC, HWND hButton, RECT rect, COLORREF color, UINT nFormat) {
	TCHAR sText[256] = { 0 };
	::GetWindowText(hButton, sText, 256);
	HFONT hFont = (HFONT)::SendMessage(hButton, WM_GETFONT, 0, 0);
	HGDIOBJ hOldFont = hFont != NULL ? ::SelectObject(hDC, hFont) : NULL;
	::SetBkMode(hDC, TRANSPARENT);
	::SetTextColor(hDC, color);
	::DrawText(hDC, sText, -1, &rect, nFormat | DT_SINGLELINE | DT_VCENTER | DT_HIDEPREFIX | DT_END_ELLIPSIS);
	if (hOldFont != NULL) ::SelectObject(hDC, hOldFont);
}

bool CustomDrawButton(LPARAM lParam, LRESULT& result) {
	NMHDR* pHeader = (NMHDR*)lParam;
	if (pHeader->code != NM_CUSTOMDRAW) return false;
	TCHAR sClass[16] = { 0 };
	::GetClassName(pHeader->hwndFrom, sClass, 16);
	if (_tcsicmp(sClass, _T("Button")) != 0) return false;
	NMCUSTOMDRAW* pDraw = (NMCUSTOMDRAW*)lParam;
	if (pDraw->dwDrawStage != CDDS_PREPAINT) {
		result = CDRF_DODEFAULT;
		return true;
	}
	HWND hButton = pHeader->hwndFrom;
	LONG nStyle = ::GetWindowLong(hButton, GWL_STYLE);
	LONG nType = nStyle & BS_TYPEMASK;
	bool bCheckBox = nType == BS_CHECKBOX || nType == BS_AUTOCHECKBOX;
	bool bRadio = nType == BS_RADIOBUTTON || nType == BS_AUTORADIOBUTTON;
	bool bPushLike = (nStyle & BS_PUSHLIKE) != 0;
	bool bPush = nType == BS_PUSHBUTTON || nType == BS_DEFPUSHBUTTON || bPushLike;
	if (nType == BS_GROUPBOX || nType == BS_OWNERDRAW || (!bCheckBox && !bRadio && !bPush)) return false;

	const CPalette& colors = Colors();
	HDC hDC = pDraw->hdc;
	RECT rect = pDraw->rc;
	bool bEnabled = ::IsWindowEnabled(hButton) != FALSE;
	bool bChecked = ::SendMessage(hButton, BM_GETCHECK, 0, 0) == BST_CHECKED;
	bool bHot = (pDraw->uItemState & CDIS_HOT) != 0;
	bool bPressed = (pDraw->uItemState & CDIS_SELECTED) != 0;
	bool bFocus = (pDraw->uItemState & CDIS_FOCUS) != 0;
	COLORREF background = GetBackground(::GetParent(hButton));
	::FillRect(hDC, &rect, Brush(background));

	float fScale = Scale(hButton, 100) / 100.0f;

	if (bPush) {
		bool bDefault = nType == BS_DEFPUSHBUTTON || (bPushLike && bChecked);
		COLORREF fill = bDefault ? colors.Accent : (bPressed ? colors.ControlPressed : (bHot ? colors.ControlHot : colors.Control));
		if (bDefault && bPressed) {
			fill = UIGraphics::BlendColor(fill, RGB(0, 0, 0), 0.16f);
		} else if (bDefault && bHot) {
			fill = UIGraphics::BlendColor(fill, IsDark() ? RGB(255, 255, 255) : RGB(0, 0, 0), 0.10f);
		}
		COLORREF border = bFocus && !bDefault ? colors.Accent : (bDefault ? fill : (bHot ? colors.BorderStrong : colors.Border));
		{
			Gdiplus::Graphics graphics(hDC);
			graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
			UIGraphics::FillRoundRect(graphics, CRect(rect), fill, 5.0f * fScale, border, 1.0f);
		}
		COLORREF text = !bEnabled ? colors.SubText : (bDefault ? colors.AccentText : colors.Text);
		DrawButtonText(hDC, hButton, rect, text, DT_CENTER);
		result = CDRF_SKIPDEFAULT;
		return true;
	}

	float fHeight = (float)(rect.bottom - rect.top);
	float fTextX;
	{
		Gdiplus::Graphics graphics(hDC);
		graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
		if (bCheckBox) {
			// switch like in the settings of Windows 11
			float fW = 36 * fScale, fH = 18 * fScale;
			float fX = rect.left + 1.0f, fY = rect.top + (fHeight - fH) / 2;
			Gdiplus::GraphicsPath path;
			AddRoundRect(path, fX, fY, fW, fH, fH / 2);
			if (bChecked) {
				Gdiplus::SolidBrush brush(ToColor(bEnabled ? colors.Accent : colors.Border));
				graphics.FillPath(&brush, &path);
			} else {
				Gdiplus::SolidBrush brush(ToColor(bHot ? colors.ControlHot : background));
				graphics.FillPath(&brush, &path);
				Gdiplus::Pen pen(ToColor(colors.SubText), 1.2f * fScale);
				graphics.DrawPath(&pen, &path);
			}
			float fKnob = (bHot || bPressed ? 12 : 10) * fScale;
			float fKnobX = bChecked ? fX + fW - fH / 2 - fKnob / 2 : fX + fH / 2 - fKnob / 2;
			Gdiplus::SolidBrush knob(ToColor(bChecked ? colors.AccentText : colors.SubText));
			graphics.FillEllipse(&knob, fKnobX, fY + (fH - fKnob) / 2, fKnob, fKnob);
			fTextX = fX + fW + 8 * fScale;
		} else {
			float fD = 16 * fScale;
			float fX = rect.left + 1.0f, fY = rect.top + (fHeight - fD) / 2;
			if (bChecked) {
				Gdiplus::SolidBrush brush(ToColor(bEnabled ? colors.Accent : colors.Border));
				graphics.FillEllipse(&brush, fX, fY, fD, fD);
				float fDot = (bHot ? 8 : 7) * fScale;
				Gdiplus::SolidBrush dot(ToColor(colors.AccentText));
				graphics.FillEllipse(&dot, fX + (fD - fDot) / 2, fY + (fD - fDot) / 2, fDot, fDot);
			} else {
				Gdiplus::SolidBrush brush(ToColor(bHot ? colors.ControlHot : colors.Control));
				graphics.FillEllipse(&brush, fX, fY, fD, fD);
				Gdiplus::Pen pen(ToColor(colors.SubText), 1.2f * fScale);
				graphics.DrawEllipse(&pen, fX, fY, fD, fD);
			}
			fTextX = fX + fD + 8 * fScale;
		}
	}
	RECT textRect = rect;
	textRect.left = (LONG)(fTextX + 0.5f);
	DrawButtonText(hDC, hButton, textRect, bEnabled ? colors.Text : colors.SubText, DT_LEFT);
	if (bFocus && (::SendMessage(hButton, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS) == 0) {
		RECT focusRect = textRect;
		focusRect.left -= 2;
		::DrawFocusRect(hDC, &focusRect);
	}
	result = CDRF_SKIPDEFAULT;
	return true;
}

bool CustomDrawTrackbar(LPARAM lParam, LRESULT& result) {
	NMHDR* pHeader = (NMHDR*)lParam;
	if (pHeader->code != NM_CUSTOMDRAW) return false;
	TCHAR sClass[32] = { 0 };
	::GetClassName(pHeader->hwndFrom, sClass, 32);
	if (_tcsicmp(sClass, TRACKBAR_CLASS) != 0) return false;

	NMCUSTOMDRAW* pDraw = (NMCUSTOMDRAW*)lParam;
	if (pDraw->dwDrawStage == CDDS_PREPAINT) {
		result = CDRF_NOTIFYITEMDRAW;
		return true;
	}
	if (pDraw->dwDrawStage != CDDS_ITEMPREPAINT) return false;

	const CPalette& colors = Colors();
	HWND hTrack = pHeader->hwndFrom;
	bool bEnabled = ::IsWindowEnabled(hTrack) != FALSE;
	float fScale = Scale(hTrack, 100) / 100.0f;
	Gdiplus::Graphics g(pDraw->hdc);
	g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

	if (pDraw->dwItemSpec == TBCD_CHANNEL) {
		CRect rc = pDraw->rc;
		int cy = rc.CenterPoint().y;
		float h = max(3.0f, 3.5f * fScale);
		CRect trackRc(rc.left, (int)(cy - h * 0.5f), rc.right, (int)(cy + h * 0.5f + 0.5f));
		UIGraphics::FillRoundRect(g, trackRc, colors.Border, h * 0.5f);
		int nMin = (int)::SendMessage(hTrack, TBM_GETRANGEMIN, 0, 0);
		int nMax = (int)::SendMessage(hTrack, TBM_GETRANGEMAX, 0, 0);
		int nPos = (int)::SendMessage(hTrack, TBM_GETPOS, 0, 0);
		if (bEnabled && nMax > nMin) {
			float frac = (float)(nPos - nMin) / (float)(nMax - nMin);
			int fillRight = rc.left + (int)(rc.Width() * max(0.0f, min(1.0f, frac)) + 0.5f);
			if (fillRight > rc.left + 2) {
				CRect activeRc(rc.left, trackRc.top, fillRight, trackRc.bottom);
				UIGraphics::FillRoundRect(g, activeRc, colors.Accent, h * 0.5f);
			}
		}
		result = CDRF_SKIPDEFAULT;
		return true;
	}
	if (pDraw->dwItemSpec == TBCD_THUMB) {
		CRect rc = pDraw->rc;
		float cx = (rc.left + rc.right) * 0.5f;
		float cy = (rc.top + rc.bottom) * 0.5f;
		bool bHot = (pDraw->uItemState & (CDIS_HOT | CDIS_SELECTED)) != 0;
		float outerR = (bHot ? 7.0f : 6.0f) * fScale;
		Gdiplus::SolidBrush outer(UIGraphics::ToColor(bEnabled ? colors.Control : colors.Border));
		g.FillEllipse(&outer, cx - outerR, cy - outerR, outerR * 2.0f, outerR * 2.0f);
		Gdiplus::Pen ring(UIGraphics::ToColor(bEnabled ? (bHot ? colors.Accent : colors.BorderStrong) : colors.Border), max(1.0f, fScale));
		g.DrawEllipse(&ring, cx - outerR, cy - outerR, outerR * 2.0f, outerR * 2.0f);
		float innerR = (bHot ? 4.0f : 3.2f) * fScale;
		Gdiplus::SolidBrush inner(UIGraphics::ToColor(bEnabled ? colors.Accent : colors.SubText));
		g.FillEllipse(&inner, cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f);
		result = CDRF_SKIPDEFAULT;
		return true;
	}
	return false;
}

///////////////////////////////////////////////////////////////////////////////////
// Snapshots for the UI test
///////////////////////////////////////////////////////////////////////////////////

static CString s_sSnapshotFile;
static HWND s_hSnapshotWindow = NULL;
static int s_nCloseCommand = 0;
static const UINT_PTR SNAPSHOT_TIMER = 0x5A47;

void SetSnapshotFile(LPCTSTR sFileName) {
	s_sSnapshotFile = sFileName;
}

bool IsSnapshotMode() {
	return !s_sSnapshotFile.IsEmpty();
}

static bool SaveWindowImage(HWND hWnd, LPCTSTR sFileName) {
	RECT rect;
	::GetWindowRect(hWnd, &rect);
	int nWidth = rect.right - rect.left, nHeight = rect.bottom - rect.top;
	HDC hScreen = ::GetDC(NULL);
	HDC hMemDC = ::CreateCompatibleDC(hScreen);
	HBITMAP hBitmap = ::CreateCompatibleBitmap(hScreen, nWidth, nHeight);
	HGDIOBJ hOld = ::SelectObject(hMemDC, hBitmap);
	const UINT PW_RENDERFULLCONTENT_FLAG = 2;
	bool bOK = ::PrintWindow(hWnd, hMemDC, PW_RENDERFULLCONTENT_FLAG) != FALSE;
	::SelectObject(hMemDC, hOld);
	if (bOK) {
		Gdiplus::Bitmap bitmap(hBitmap, NULL);
		UINT nEncoders = 0, nSize = 0;
		Gdiplus::GetImageEncodersSize(&nEncoders, &nSize);
		std::vector<BYTE> buffer(nSize);
		Gdiplus::ImageCodecInfo* pEncoders = (Gdiplus::ImageCodecInfo*)&buffer[0];
		Gdiplus::GetImageEncoders(nEncoders, nSize, pEncoders);
		bOK = false;
		for (UINT i = 0; i < nEncoders; i++) {
			if (wcscmp(pEncoders[i].MimeType, L"image/png") == 0) {
				bOK = bitmap.Save(sFileName, &pEncoders[i].Clsid, NULL) == Gdiplus::Ok;
			}
		}
	}
	::DeleteObject(hBitmap);
	::DeleteDC(hMemDC);
	::ReleaseDC(NULL, hScreen);
	return bOK;
}

static void CALLBACK SnapshotTimerProc(HWND, UINT, UINT_PTR nTimer, DWORD) {
	::KillTimer(NULL, nTimer);
	if (s_hSnapshotWindow == NULL || !::IsWindow(s_hSnapshotWindow)) return;
	::RedrawWindow(s_hSnapshotWindow, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
	SaveWindowImage(s_hSnapshotWindow, s_sSnapshotFile);
	HWND hWnd = s_hSnapshotWindow;
	s_hSnapshotWindow = NULL;
	::PostMessage(hWnd, WM_COMMAND, s_nCloseCommand, 0);
}

void ShowSnapshot(HWND hWnd, int nCloseCommand, int nDelayMs) {
	s_hSnapshotWindow = hWnd;
	s_nCloseCommand = nCloseCommand;
	// out of the visible screen, not activated: the user can keep working
	::SetWindowPos(hWnd, HWND_BOTTOM, -20000, -20000, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
	::ShowWindow(hWnd, SW_SHOWNOACTIVATE);
	::SetTimer(NULL, 0, nDelayMs, SnapshotTimerProc);
}

}
