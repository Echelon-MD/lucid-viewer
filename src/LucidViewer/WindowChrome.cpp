#include "StdAfx.h"
#include "resource.h"
#include "WindowChrome.h"
#include "MainDlg.h"
#include "JPEGImage.h"
#include "FileList.h"
#include "EXIFDisplayCtl.h"
#include "EXIFDisplay.h"
#include "EXIFReader.h"
#include "ImageProcPanelCtl.h"
#include "HistogramCorr.h"
#include "SettingsProvider.h"
#include "KeyMap.h"
#include "HelpersGUI.h"
#include "Helpers.h"
#include "NLS.h"
#include "Converter.h"
#include "TimerEventIDs.h"
#include "Annotations.h"
#include "Share.h"
#include "DarkUI.h"
#include "CoreUtils.h"
#include <shellapi.h>
#include <math.h>
#include <map>
#include <process.h>
#include "ClipboardPrivacy.h"

// Sizes in pixels at 96 DPI
static const int MENUBAR_HEIGHT = 28; // classic first row: menu titles
static const int TOOLBAR_HEIGHT = 36; // classic second row: buttons
static const int COMPACT_TOOLBAR_HEIGHT = 42; // modern single-row top bar
static const int STATUSBAR_HEIGHT = 28;
static const int ITEM_MARGIN = 5; // vertical margin of toolbar items
static const int BUTTON_WIDTH = 34;
static const int MENU_TITLE_PADDING = 10;
static const int SEPARATOR_WIDTH = 11;
static const int SIDE_PADDING = 14;
static const int SIDE_HEADER_HEIGHT = 44;
static const int SIDE_COLLAPSED_WIDTH = 36;
static const int SIDE_BUTTON_HEIGHT = 28;
static const int HISTOGRAM_HEIGHT = 100;
static const int STATUS_MESSAGE_TIMEOUT = 6000; // ms
static const int TOOLTIP_DELAY = 450; // ms
static const int OVERFLOW_COMMAND = -1; // toolbar button showing the buttons that do not fit into the toolbar
static const int MENU_BUTTON_COMMAND = -2; // compact toolbar hamburger menu button
static const int STATUS_ZOOM_COMMAND = -3; // clickable zoom pill in status bar

//////////////////////////////////////////////////////////////////////////////////////////////
// Helpers
//////////////////////////////////////////////////////////////////////////////////////////////

static int CALLBACK FontExistsProc(const LOGFONT*, const TEXTMETRIC*, DWORD, LPARAM lParam) {
	*(bool*)lParam = true;
	return 0;
}

static bool FontExists(LPCTSTR sFaceName) {
	LOGFONT lf{ 0 };
	lf.lfCharSet = DEFAULT_CHARSET;
	_tcscpy_s(lf.lfFaceName, LF_FACESIZE, sFaceName);
	bool bFound = false;
	HDC hDC = ::GetDC(NULL);
	::EnumFontFamiliesEx(hDC, &lf, (FONTENUMPROC)FontExistsProc, (LPARAM)&bFound, 0);
	::ReleaseDC(NULL, hDC);
	return bFound;
}

static HFONT CreateUIFont(LPCTSTR sFaceName, int nPixelHeight, int nWeight) {
	LOGFONT lf{ 0 };
	lf.lfHeight = -nPixelHeight;
	lf.lfWeight = nWeight;
	lf.lfCharSet = DEFAULT_CHARSET;
	lf.lfQuality = CLEARTYPE_QUALITY;
	_tcscpy_s(lf.lfFaceName, LF_FACESIZE, sFaceName);
	return ::CreateFontIndirect(&lf);
}

static DWORD GetWindowsBuildNumber() {
	typedef LONG (WINAPI *RtlGetVersionFn)(OSVERSIONINFOW*);
	RtlGetVersionFn rtlGetVersion = (RtlGetVersionFn)::GetProcAddress(::GetModuleHandle(_T("ntdll.dll")), "RtlGetVersion");
	OSVERSIONINFOW info{ 0 };
	info.dwOSVersionInfoSize = sizeof(info);
	if (rtlGetVersion == NULL || rtlGetVersion(&info) != 0) {
		return 0;
	}
	return info.dwBuildNumber;
}

// Dark title bar, Win11 border tint and dark popup menus. The menu part uses undocumented uxtheme functions since Windows 10 1903.
static void ApplyDarkMode(HWND hWnd, bool bDarkMode = true, COLORREF borderColor = CLR_INVALID) {
	typedef HRESULT (WINAPI *DwmSetWindowAttributeFn)(HWND, DWORD, LPCVOID, DWORD);
	static HMODULE s_hDwm = ::LoadLibrary(_T("dwmapi.dll"));
	if (s_hDwm != NULL) {
		static DwmSetWindowAttributeFn dwmSetWindowAttribute = (DwmSetWindowAttributeFn)::GetProcAddress(s_hDwm, "DwmSetWindowAttribute");
		if (dwmSetWindowAttribute != NULL) {
			BOOL bDark = bDarkMode ? TRUE : FALSE;
			const DWORD DWMWA_USE_IMMERSIVE_DARK_MODE = 20, DWMWA_USE_IMMERSIVE_DARK_MODE_OLD = 19;
			if (FAILED(dwmSetWindowAttribute(hWnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &bDark, sizeof(bDark)))) {
				dwmSetWindowAttribute(hWnd, DWMWA_USE_IMMERSIVE_DARK_MODE_OLD, &bDark, sizeof(bDark));
			}
			if (borderColor != CLR_INVALID && GetWindowsBuildNumber() >= 22000) {
				dwmSetWindowAttribute(hWnd, 34 /* DWMWA_BORDER_COLOR */, &borderColor, sizeof(borderColor));
			}
		}
	}

	if (GetWindowsBuildNumber() < 18362) {
		return;
	}
	typedef int (WINAPI *SetPreferredAppModeFn)(int);
	typedef BOOL (WINAPI *AllowDarkModeForWindowFn)(HWND, BOOL);
	typedef void (WINAPI *FlushMenuThemesFn)();
	static HMODULE s_hUxTheme = ::LoadLibrary(_T("uxtheme.dll"));
	if (s_hUxTheme != NULL) {
		static SetPreferredAppModeFn setPreferredAppMode = (SetPreferredAppModeFn)::GetProcAddress(s_hUxTheme, MAKEINTRESOURCEA(135));
		static AllowDarkModeForWindowFn allowDarkModeForWindow = (AllowDarkModeForWindowFn)::GetProcAddress(s_hUxTheme, MAKEINTRESOURCEA(133));
		static FlushMenuThemesFn flushMenuThemes = (FlushMenuThemesFn)::GetProcAddress(s_hUxTheme, MAKEINTRESOURCEA(136));
		if (setPreferredAppMode != NULL && allowDarkModeForWindow != NULL && flushMenuThemes != NULL) {
			const int FORCE_DARK = 2, DEFAULT_MODE = 0;
			setPreferredAppMode(bDarkMode ? FORCE_DARK : DEFAULT_MODE);
			allowDarkModeForWindow(hWnd, bDarkMode ? TRUE : FALSE);
			flushMenuThemes();
		}
	}
}

static LPCTSTR GetImageFormatName(EImageFormat eFormat) {
	switch (eFormat) {
		case IF_JPEG: return _T("JPEG");
		case IF_WindowsBMP: return _T("BMP");
		case IF_PNG: return _T("PNG");
		case IF_GIF: return _T("GIF");
		case IF_TIFF: return _T("TIFF");
		case IF_WEBP: return _T("WEBP");
		case IF_JXL: return _T("JPEG XL");
		case IF_HEIF: return _T("HEIF");
		case IF_AVIF: return _T("AVIF");
		case IF_QOI: return _T("QOI");
		case IF_PSD: return _T("PSD");
		case IF_TGA: return _T("TGA");
		case IF_CameraRAW:
		case IF_JPEG_Embedded: return _T("RAW");
		case IF_WIC: return _T("WIC");
	}
	return _T("");
}

static CString FormatFileSize(__int64 nBytes) {
	CString s;
	if (nBytes >= 1024 * 1024) {
		s.Format(_T("%.2f MB"), nBytes / (1024.0 * 1024.0));
	} else {
		s.Format(_T("%.0f KB"), max(1.0, nBytes / 1024.0));
	}
	return s;
}

static void FillRoundRect(CDC& dc, const CRect& rect, COLORREF color, int nRadius, COLORREF borderColor = CLR_INVALID) {
	if (rect.Width() <= 0 || rect.Height() <= 0) return;
	Gdiplus::Graphics g(dc.m_hDC);
	g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
	// GDI+ uses corner radius (half of GDI's ellipse diameter passed as nRadius)
	UIGraphics::FillRoundRect(g, rect, color, max(1.0f, nRadius * 0.5f), borderColor, (float)max(1, HelpersGUI::ScaleToScreen(1)));
}

static void DrawHorizontalLine(CDC& dc, int nX1, int nX2, int nY, COLORREF color) {
	dc.FillSolidRect(nX1, nY, nX2 - nX1, max(1, HelpersGUI::ScaleToScreen(1)), color);
}

// Text that is only wrapped at the given separator: the GPS location 'lat / lon' wraps between the coordinates, not inside them
static CString KeepTogether(LPCTSTR sText, LPCTSTR sBreakAt) {
	CString s(sText);
	s.Replace(sBreakAt, _T("\n"));
	s.Replace(_T(' '), (TCHAR)0x00A0);
	return s;
}

static int S(int nValue) { return HelpersGUI::ScaleToScreen(nValue); }

static const int FILMSTRIP_HEIGHT = 76;
static const int THUMBNAIL_SIZE = 96; // requested from the thumbnail cache, scaled down for painting

// Thumbnails of the Windows thumbnail cache, loaded in a background thread. A loaded thumbnail repaints the window frame.
class CThumbnailCache {
public:
	CThumbnailCache(HWND hWnd) {
		m_hWnd = hWnd;
		m_bStop = false;
		::InitializeCriticalSection(&m_lock);
		m_hEvent = ::CreateEvent(NULL, FALSE, FALSE, NULL);
		m_hThread = (HANDLE)_beginthreadex(NULL, 0, ThreadProc, this, 0, NULL);
	}
	~CThumbnailCache() {
		m_bStop = true;
		::SetEvent(m_hEvent);
		if (::WaitForSingleObject(m_hThread, 5000) == WAIT_TIMEOUT) {
			// the thread still waits for the shell (slow network drive): it uses the lock and the cache, they are
			// kept, the process ends anyway
			return;
		}
		::CloseHandle(m_hThread);
		::CloseHandle(m_hEvent);
		for (auto& entry : m_cache) {
			if (entry.second != NULL) ::DeleteObject(entry.second);
		}
		::DeleteCriticalSection(&m_lock);
	}
	// Returns the thumbnail if loaded, NULL otherwise. Loading is requested for the files given in the order of the list.
	HBITMAP Get(const CString& sFile, bool& bLoaded) {
		::EnterCriticalSection(&m_lock);
		auto iter = m_cache.find(sFile);
		bLoaded = iter != m_cache.end();
		HBITMAP hBitmap = bLoaded ? iter->second : NULL;
		::LeaveCriticalSection(&m_lock);
		return hBitmap;
	}
	void Request(const std::vector<CString>& files) {
		::EnterCriticalSection(&m_lock);
		m_queue = files; // only the currently visible files are loaded
		::LeaveCriticalSection(&m_lock);
		::SetEvent(m_hEvent);
	}
private:
	HWND m_hWnd;
	volatile bool m_bStop;
	CRITICAL_SECTION m_lock;
	HANDLE m_hEvent, m_hThread;
	std::map<CString, HBITMAP> m_cache;
	std::vector<CString> m_queue;

	static unsigned __stdcall ThreadProc(void* pParam) {
		CThumbnailCache* pThis = (CThumbnailCache*)pParam;
		::CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
		ULONGLONG nLastRedraw = 0;
		while (!pThis->m_bStop) {
			::WaitForSingleObject(pThis->m_hEvent, INFINITE);
			for (;;) {
				CString sFile;
				::EnterCriticalSection(&pThis->m_lock);
				while (!pThis->m_queue.empty() && sFile.IsEmpty()) {
					CString sCandidate = pThis->m_queue.front();
					pThis->m_queue.erase(pThis->m_queue.begin());
					if (pThis->m_cache.find(sCandidate) == pThis->m_cache.end()) sFile = sCandidate;
				}
				::LeaveCriticalSection(&pThis->m_lock);
				if (sFile.IsEmpty() || pThis->m_bStop) break;
				HBITMAP hBitmap = Share::GetThumbnail(sFile, S(THUMBNAIL_SIZE));
				bool bQueueEmpty = false;
				::EnterCriticalSection(&pThis->m_lock);
				if (pThis->m_cache.size() > 400) {
					for (auto& entry : pThis->m_cache) {
						if (entry.second != NULL) ::DeleteObject(entry.second);
					}
					pThis->m_cache.clear();
				}
				pThis->m_cache[sFile] = hBitmap;
				bQueueEmpty = pThis->m_queue.empty();
				::LeaveCriticalSection(&pThis->m_lock);
				// Repaint only the non-client frame (never invalidate the client image canvas!) and coalesce bursts
				ULONGLONG nNow = ::GetTickCount64();
				if (bQueueEmpty || nNow - nLastRedraw >= 30) {
					nLastRedraw = nNow;
					::RedrawWindow(pThis->m_hWnd, NULL, NULL, RDW_FRAME | RDW_NOERASE | RDW_NOINTERNALPAINT);
				}
			}
		}
		::CoUninitialize();
		return 0;
	}
};

//////////////////////////////////////////////////////////////////////////////////////////////
// Public
//////////////////////////////////////////////////////////////////////////////////////////////

CWindowChrome::CWindowChrome(CMainDlg* pMainDlg) {
	m_pMainDlg = pMainDlg;
	CSettingsProvider& sp = CSettingsProvider::This();
	m_bShowToolbar = sp.ShowToolbar();
	m_bShowStatusBar = sp.ShowStatusBar();
	m_bShowSidePanel = sp.ShowSidePanel();
	m_bSideCollapsed = sp.SidePanelCollapsed();
	m_bCompactToolbar = sp.CompactToolbar();
	m_nSidePanelWidth96 = sp.SidePanelWidth();
	m_eSideTab = (ESideTab)sp.SidePanelTab(); // the tab shown last time
	m_bInfoMetadata = false;
	m_nHoverItem = m_nPressedItem = m_nHoverSide = m_nHoverStatus = m_nHoverFilmstrip = -1;
	m_bHoverSplitter = m_bHoverScrollbar = false;
	m_nCachedFileSize = -1;
	m_bTrackingMouse = false;
	m_nSideScroll = 0;
	m_nSideContentHeight = 0;
	m_eDragMode = DRAG_NONE;
	m_nDragSlider = -1;
	m_nDragStartX = m_nDragStartY = m_nDragStartVal = 0;
	m_hitOrigin = CPoint(0, 0);
	m_bHoverFileDrag = false;
	m_bLayoutDirty = true;
	m_layoutClientRect = CRect(0, 0, 0, 0);
	m_nFilmstripFirst = m_nFilmstripScrolledAt = -1;
	m_dFilmstripPos = -1;
	m_nFilmstripTarget = m_nFilmstripLastCount = 0;
	m_nFilmstripVisible = m_nFilmstripCount = 0;
	m_bShowFilmstrip = sp.ShowFilmstrip();
	m_pThumbnails = new CThumbnailCache(pMainDlg->GetHWND());

	ApplyTheme(false);

	m_hFont = m_hBoldFont = m_hSmallFont = m_hIconFont = m_hSmallIconFont = NULL;
	m_bHasIconFont = false;
	RecreateFonts();

	// Menu titles for classic 2-row mode, the command is the index of the menu (see CMainDlg::CreateMenuBarMenu())
	LPCTSTR menuTitles[] = { _T("File"), _T("Edit"), _T("View"), _T("Navigate"), _T("Tools"), _T("Help") };
	for (int i = 0; i < sizeof(menuTitles) / sizeof(LPCTSTR); i++) {
		CToolbarItem item = { IT_Menu, CNLS::GetString(menuTitles[i]), 0, i, NULL, false, false, CRect() };
		m_items.push_back(item);
	}

	struct ButtonDef { wchar_t Glyph; LPCTSTR Text; int Command; LPCTSTR Tooltip; bool Mirror; bool NeedsImage; };
	const ButtonDef buttons[] = {
		{ 0xE700, _T("Menu"), MENU_BUTTON_COMMAND, _T("Main menu"), false, false },
		{ 0, _T(""), 0, NULL, false, false },
		{ 0xE80F, _T("Home"), IDM_START_SCREEN, _T("Start screen"), false, false },
		{ 0xF0E2, _T("Grid"), IDM_FOLDER_GRID, _T("Thumbnails of the folder"), false, true },
		{ 0xE8E5, _T("Open"), IDM_OPEN, _T("Open image..."), false, false },
		{ 0xE74E, _T("Save"), IDM_SAVE, _T("Save processed image..."), false, true },
		{ 0xE8AB, _T("Convert"), IDM_CONVERT_MENU, _T("Convert to"), false, true },
		{ 0xE72D, _T("Share"), IDM_SHARE, _T("Share..."), false, true },
		{ 0, _T(""), 0, NULL, false, false },
		{ 0xE76B, _T("<"), IDM_PREV, _T("Previous image"), false, true },
		{ 0xE76C, _T(">"), IDM_NEXT, _T("Next image"), false, true },
		{ 0, _T(""), 0, NULL, false, false },
		{ 0xE8A3, _T("+"), IDM_ZOOM_INC, _T("Zoom in"), false, true },
		{ 0xE71F, _T("-"), IDM_ZOOM_DEC, _T("Zoom out"), false, true },
		{ 0xE9A6, _T("Fit"), IDM_FIT_TO_SCREEN, _T("Fit to screen"), false, true },
		{ 0, _T("1:1"), IDM_ZOOM_100, _T("100 %"), false, true },
		{ 0, _T(""), 0, NULL, false, false },
		{ 0xE7AD, _T("L"), IDM_ROTATE_270, _T("Rotate -90"), true, true },
		{ 0xE7AD, _T("R"), IDM_ROTATE_90, _T("Rotate +90"), false, true },
		{ 0xE70F, _T("Edit"), IDM_TOGGLE_EDITPANEL, _T("Edit image (brightness, contrast, colors)"), false, true },
		{ 0xE76D, _T("Draw"), IDM_TOGGLE_DRAWPANEL, _T("Draw and write on the image"), false, true },
		{ 0, _T("A|B"), IDM_COMPARE_BEFORE_AFTER, _T("Compare before and after editing"), false, true },
		{ 0, _T(""), 0, NULL, false, false },
		{ 0xE74D, _T("Del"), IDM_MOVE_TO_RECYCLE_BIN_CONFIRM, _T("Move to recycle bin"), false, true },
		{ 0, _T(""), 0, NULL, false, false },
		{ 0xE721, _T("Cmd"), IDM_COMMAND_PALETTE, _T("Command palette..."), false, false },
		{ 0xE946, _T("Info"), IDM_TOGGLE_SIDEPANEL, _T("Information panel"), false, false },
		{ 0xE740, _T("Full"), IDM_FULL_SCREEN_MODE, _T("Full screen mode"), false, false },
	};
	for (const ButtonDef& def : buttons) {
		EItemType eType = (def.Command == 0) ? IT_Separator : IT_Button;
		CToolbarItem item = { eType, def.Text, def.Glyph, def.Command, def.Tooltip, def.Mirror, def.NeedsImage, CRect() };
		m_items.push_back(item);
	}
	CToolbarItem overflowItem = { IT_Button, _T("..."), 0xE712, OVERFLOW_COMMAND, _T("More"), false, false, CRect() };
	m_items.push_back(overflowItem);

	// Sliders of the edit tab, same ranges as the image processing panel
	const CSideSlider sliders[] = {
		{ _T("Exposure"), &CImageProcessingParams::Exposure, -2.0, 2.0, 0.0, false, false, 0 },
		{ _T("Brightness"), &CImageProcessingParams::Gamma, 0.5, 2.0, 1.0, true, true, 0 },
		{ _T("Contrast"), &CImageProcessingParams::Contrast, -0.5, 0.5, 0.0, false, false, 0 },
		{ _T("Saturation"), &CImageProcessingParams::Saturation, 0.0, 2.0, 1.0, false, false, 0 },
		{ _T("Sharpen"), &CImageProcessingParams::Sharpen, 0.0, 0.5, 0.0, false, false, 0 },
		{ _T("Vignette"), &CImageProcessingParams::Vignette, -1.0, 1.0, 0.0, false, false, 0 },
		{ _T("Cyan-Red"), &CImageProcessingParams::CyanRed, -1.0, 1.0, 0.0, false, false, 0 },
		// as in other editors: temperature to the right is warmer (yellow), tint to the right is magenta
		{ _T("Temperature"), &CImageProcessingParams::YellowBlue, -1.0, 1.0, 0.0, false, true, 0 },
		{ _T("Tint"), &CImageProcessingParams::MagentaGreen, -1.0, 1.0, 0.0, false, true, 0 },
		{ _T("Lighten Shadows"), &CImageProcessingParams::LightenShadows, 0.0, 1.0, 0.0, false, false, 1 },
		{ _T("Darken Highlights"), &CImageProcessingParams::DarkenHighlights, 0.0, 1.0, 0.0, false, false, 1 },
		{ _T("Deep Shadows"), &CImageProcessingParams::LightenShadowSteepness, 0.0, 1.0, 0.0, false, false, 1 },
		{ _T("Color Correction"), &CImageProcessingParams::ColorCorrectionFactor, -0.5, 0.5, 0.0, false, false, 2 },
		{ _T("Contrast Correction"), &CImageProcessingParams::ContrastCorrectionFactor, 0.0, 1.0, 0.0, false, false, 2 },
	};
	for (const CSideSlider& slider : sliders) {
		m_sliders.push_back(slider);
	}

	// Tooltip shown in tracking mode for toolbar buttons and side panel elements
	m_hTooltip = ::CreateWindowEx(WS_EX_TOPMOST, TOOLTIPS_CLASS, NULL, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
		CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, pMainDlg->GetHWND(), NULL, _Module.GetModuleInstance(), NULL);
	if (m_hTooltip != NULL) {
		TOOLINFO toolInfo{ 0 };
		toolInfo.cbSize = sizeof(toolInfo);
		toolInfo.uFlags = TTF_TRACK | TTF_ABSOLUTE;
		toolInfo.hwnd = pMainDlg->GetHWND();
		toolInfo.uId = 1;
		toolInfo.lpszText = (LPTSTR)_T("");
		::SendMessage(m_hTooltip, TTM_ADDTOOL, 0, (LPARAM)&toolInfo);
		::SendMessage(m_hTooltip, TTM_SETMAXTIPWIDTH, 0, S(400));
	}

	Helpers::SetAdditionalBorderSize(IsEnabled() ? GetExtraSize() : CSize(0, 0));
}

static CWindowChrome* s_pFilmstripChrome = NULL;
static UINT_PTR s_nFilmstripTimer = 0;

CWindowChrome::~CWindowChrome() {
	if (s_pFilmstripChrome == this) {
		::KillTimer(NULL, s_nFilmstripTimer);
		s_pFilmstripChrome = NULL;
	}
	delete m_pThumbnails;
	if (m_hTooltip != NULL) {
		::DestroyWindow(m_hTooltip);
	}
	::DeleteObject(m_hFont);
	::DeleteObject(m_hBoldFont);
	::DeleteObject(m_hSmallFont);
	if (m_hIconFont != NULL) {
		::DeleteObject(m_hIconFont);
		::DeleteObject(m_hSmallIconFont);
	}
}

bool CWindowChrome::IsEnabled() {
	return !m_pMainDlg->IsFullScreenMode() && !m_pMainDlg->IsWindowBorderless();
}

bool CWindowChrome::IsCompactToolbar() const {
	return m_bCompactToolbar && !CSettingsProvider::This().ClassicUI();
}

void CWindowChrome::SetCompactToolbar(bool bCompact) {
	m_bCompactToolbar = bCompact;
	CSettingsProvider::This().SaveCompactToolbar(bCompact);
	UpdateFrame();
}

void CWindowChrome::SetShowToolbar(bool bShow) {
	m_bShowToolbar = bShow;
	SaveSettings();
	UpdateFrame();
}

void CWindowChrome::SetShowStatusBar(bool bShow) {
	m_bShowStatusBar = bShow;
	SaveSettings();
	UpdateFrame();
}

void CWindowChrome::SetShowSidePanel(bool bShow) {
	m_bShowSidePanel = bShow;
	m_nSideScroll = 0;
	SaveSettings();
	UpdateFrame();
}

void CWindowChrome::SetSidePanelCollapsed(bool bCollapsed) {
	m_bSideCollapsed = bCollapsed;
	m_nSideScroll = 0;
	HideTooltip();
	SaveSettings();
	UpdateFrame();
}

void CWindowChrome::ApplyTheme(bool bChanged) {
	DarkUI::RefreshTheme();
	const DarkUI::CPalette& p = DarkUI::Colors();
	m_colors.Background = p.Window;
	m_colors.PanelBackground = p.Surface;
	m_colors.ButtonBackground = p.Control;
	m_colors.Border = p.Border;
	m_colors.BorderStrong = p.BorderStrong;
	m_colors.Text = p.Text;
	m_colors.DimText = p.SubText;
	m_colors.Hover = p.ControlHot;
	m_colors.Pressed = p.ControlPressed;
	m_colors.Checked = p.AccentSoft;
	m_colors.Accent = p.Accent;
	m_colors.AccentText = p.AccentText;
	m_colors.Danger = p.Danger;
	if (DarkUI::IsDark() || bChanged || GetWindowsBuildNumber() >= 22000) {
		ApplyDarkMode(m_pMainDlg->GetHWND(), DarkUI::IsDark(), m_colors.Border);
	}
}

void CWindowChrome::RecreateFonts() {
	if (m_hFont != NULL) { ::DeleteObject(m_hFont); m_hFont = NULL; }
	if (m_hBoldFont != NULL) { ::DeleteObject(m_hBoldFont); m_hBoldFont = NULL; }
	if (m_hSmallFont != NULL) { ::DeleteObject(m_hSmallFont); m_hSmallFont = NULL; }
	if (m_hIconFont != NULL) { ::DeleteObject(m_hIconFont); m_hIconFont = NULL; }
	if (m_hSmallIconFont != NULL) { ::DeleteObject(m_hSmallIconFont); m_hSmallIconFont = NULL; }
	m_hFont = CreateUIFont(_T("Segoe UI"), S(12), FW_NORMAL);
	m_hBoldFont = CreateUIFont(_T("Segoe UI"), S(13), FW_SEMIBOLD);
	m_hSmallFont = CreateUIFont(_T("Segoe UI"), S(11), FW_SEMIBOLD);
	m_bHasIconFont = true;
	LPCTSTR sIconFont = FontExists(_T("Segoe Fluent Icons")) ? _T("Segoe Fluent Icons") : FontExists(_T("Segoe MDL2 Assets")) ? _T("Segoe MDL2 Assets") : NULL;
	if (sIconFont != NULL) {
		m_hIconFont = CreateUIFont(sIconFont, S(16), FW_NORMAL);
		m_hSmallIconFont = CreateUIFont(sIconFont, S(12), FW_NORMAL);
	} else {
		m_bHasIconFont = false;
	}
}

void CWindowChrome::OnDpiChanged() {
	RecreateFonts();
	m_toolbarSurface.Release();
	m_statusSurface.Release();
	m_sideSurface.Release();
	if (m_hTooltip != NULL) {
		::SendMessage(m_hTooltip, TTM_SETMAXTIPWIDTH, 0, S(400));
	}
	UpdateFrame();
	Paint();
}

void CWindowChrome::ApplySettings() {
	CSettingsProvider& sp = CSettingsProvider::This();
	ApplyTheme(true);
	// menu titles in the new language
	LPCTSTR menuTitles[] = { _T("File"), _T("Edit"), _T("View"), _T("Navigate"), _T("Tools"), _T("Help") };
	for (CToolbarItem& item : m_items) {
		if (item.Type == IT_Menu && item.Command >= 0 && item.Command < (int)(sizeof(menuTitles) / sizeof(menuTitles[0]))) {
			item.Text = CNLS::GetString(menuTitles[item.Command]);
		}
	}
	m_bShowToolbar = sp.ShowToolbar();
	m_bShowStatusBar = sp.ShowStatusBar();
	m_bShowSidePanel = sp.ShowSidePanel();
	m_bShowFilmstrip = sp.ShowFilmstrip();
	m_bCompactToolbar = sp.CompactToolbar();
	m_nSidePanelWidth96 = sp.SidePanelWidth();
	m_nSideScroll = 0;
	UpdateFrame();
	::RedrawWindow(m_pMainDlg->GetHWND(), NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_NOERASE);
}

void CWindowChrome::ShowSideTab(ESideTab eTab) {
	m_eSideTab = eTab;
	CSettingsProvider::This().SaveSidePanelTab(eTab);
	m_nSideScroll = 0;
	if (!m_bShowSidePanel || m_bSideCollapsed) {
		m_bShowSidePanel = true;
		m_bSideCollapsed = false;
		SaveSettings();
		UpdateFrame();
	} else {
		Paint();
	}
}

CSize CWindowChrome::GetExtraSize() {
	return CSize(m_bShowSidePanel ? SidePanelWidth() : 0,
		(m_bShowToolbar ? ToolbarHeight() : 0) + (m_bShowStatusBar ? StatusBarHeight() : 0));
}

void CWindowChrome::SyncBorderSize() {
	Helpers::SetAdditionalBorderSize(IsEnabled() ? GetExtraSize() : CSize(0, 0));
	// the mouse leaves the toolbar without notification when the window mode changes
	m_nHoverItem = m_nPressedItem = m_nHoverSide = m_nHoverStatus = m_nHoverFilmstrip = -1;
	m_bHoverSplitter = m_bHoverScrollbar = false;
	m_bTrackingMouse = false;
	HideTooltip();
}

void CWindowChrome::UpdateFrame() {
	m_bLayoutDirty = true;
	SyncBorderSize();
	::SetWindowPos(m_pMainDlg->GetHWND(), NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
	::InvalidateRect(m_pMainDlg->GetHWND(), NULL, FALSE);
}

void CWindowChrome::OnNCCalcSize(RECT* pClientRect) {
	bool bEnabled = IsEnabled();
	Helpers::SetAdditionalBorderSize(bEnabled ? GetExtraSize() : CSize(0, 0));
	if (!bEnabled) {
		return;
	}
	int nHeight = pClientRect->bottom - pClientRect->top;
	int nToolbar = IsToolbarShown() ? min(ToolbarHeight(), nHeight) : 0;
	int nStatusBar = IsStatusBarShown() ? min(StatusBarHeight(), nHeight - nToolbar) : 0;
	int nSidePanel = IsSidePanelShown() ? min(SidePanelWidth(), max(0, (int)(pClientRect->right - pClientRect->left) - S(120))) : 0;
	pClientRect->top += nToolbar;
	pClientRect->bottom -= nStatusBar;
	pClientRect->right -= nSidePanel;
}

void CWindowChrome::Paint() {
	PaintParts(PART_ALL);
}

void CWindowChrome::PaintParts(unsigned nPartMask) {
	HWND hWnd = m_pMainDlg->GetHWND();
	if (!IsEnabled() || ::IsIconic(hWnd) || nPartMask == 0) {
		return;
	}
	UpdateLayout();
	HDC hWindowDC = ::GetWindowDC(hWnd);
	if (hWindowDC == NULL) {
		return;
	}
	struct CSurfaceDC {
		CDC dc;
		CSurfaceDC(HDC h) { dc.Attach(h); }
		~CSurfaceDC() { dc.Detach(); }
	};
	CRect parts[3] = { m_toolbarRect, m_statusBarRect, m_sidePanelRect };
	unsigned masks[3] = { PART_TOOLBAR, PART_STATUS, PART_SIDE };
	UIGraphics::CCachedSurface* surfaces[3] = { &m_toolbarSurface, &m_statusSurface, &m_sideSurface };
	for (int i = 0; i < 3; i++) {
		if ((nPartMask & masks[i]) == 0) {
			continue;
		}
		const CRect& rect = parts[i];
		if (rect.IsRectEmpty()) {
			continue;
		}
		HDC hCached = surfaces[i]->Prepare(hWindowDC, rect.Width(), rect.Height());
		if (hCached == NULL) {
			continue;
		}
		CSurfaceDC surface(hCached);
		CDC& memDC = surface.dc;
		::SelectClipRgn(hCached, NULL);
		memDC.SetViewportOrg(-rect.left, -rect.top);
		memDC.SetBkMode(TRANSPARENT);
		if (i == 0) {
			PaintToolbar(memDC);
		} else if (i == 1) {
			PaintStatusBar(memDC);
		} else if (m_bSideCollapsed) {
			PaintCollapsedSidePanel(memDC);
		} else {
			PaintSidePanel(memDC);
		}
		::SelectClipRgn(hCached, NULL);
		memDC.SetViewportOrg(0, 0);
		::BitBlt(hWindowDC, rect.left, rect.top, rect.Width(), rect.Height(), memDC, 0, 0, SRCCOPY);
	}
	::ReleaseDC(hWnd, hWindowDC);
}

bool CWindowChrome::IsOnSideSplitter(CPoint ptWindow) {
	if (!IsSidePanelExpanded() || m_sidePanelRect.IsRectEmpty()) {
		return false;
	}
	int nHalf = max(4, S(4));
	return ptWindow.y >= m_sidePanelRect.top && ptWindow.y <= m_sidePanelRect.bottom &&
		abs(ptWindow.x - m_sidePanelRect.left) <= nHalf;
}

LRESULT CWindowChrome::HitTest(CPoint ptScreen) {
	if (!IsEnabled()) {
		return 0;
	}
	UpdateLayout();
	CPoint pt = ScreenToWindow(ptScreen);
	if (IsOnSideSplitter(pt)) {
		return HT_CHROME;
	}
	if (m_toolbarRect.PtInRect(pt)) {
		return (FindItem(pt) >= 0) ? HT_CHROME : HTCAPTION; // empty toolbar area moves the window
	}
	if (m_statusBarRect.PtInRect(pt)) {
		return (IsInFileDragArea(pt) || GetFilmstripRect().PtInRect(pt) || FindStatusButton(pt) >= 0) ? HT_CHROME : HTCAPTION;
	}
	if (m_sidePanelRect.PtInRect(pt)) {
		return HT_CHROME;
	}
	return 0;
}

LPCTSTR CWindowChrome::GetCursor(CPoint ptScreen) {
	if (!IsEnabled()) {
		return IDC_ARROW;
	}
	if (m_eDragMode == DRAG_SPLITTER) {
		return IDC_SIZEWE;
	}
	if (m_eDragMode == DRAG_SLIDER) {
		return IDC_HAND;
	}
	if (m_eDragMode == DRAG_SCROLLBAR) {
		return IDC_ARROW;
	}
	CPoint pt = ScreenToWindow(ptScreen);
	if (IsOnSideSplitter(pt)) {
		return IDC_SIZEWE;
	}
	int nItem = FindItem(pt);
	if (nItem >= 0 && IsItemEnabled(m_items[nItem])) {
		return IDC_HAND;
	}
	if (m_statusBarRect.PtInRect(pt)) {
		if (FindStatusButton(pt) >= 0 || FindFilmstripHit(pt) != -1) {
			return IDC_HAND;
		}
		return IDC_ARROW;
	}
	if (m_sidePanelRect.PtInRect(pt)) {
		if (!m_sideScrollTrackRect.IsRectEmpty() && pt.x >= m_sideScrollTrackRect.left - S(4) && pt.y >= m_sideScrollTrackRect.top) {
			return IDC_ARROW;
		}
		if (FindSideHit(pt) >= 0) {
			return IDC_HAND;
		}
	}
	return IDC_ARROW;
}

void CWindowChrome::OnNCMouseMove(CPoint ptScreen) {
	if (!m_bTrackingMouse) {
		TRACKMOUSEEVENT tme{ 0 };
		tme.cbSize = sizeof(tme);
		tme.dwFlags = TME_LEAVE | TME_NONCLIENT;
		tme.hwndTrack = m_pMainDlg->GetHWND();
		m_bTrackingMouse = ::TrackMouseEvent(&tme) != FALSE;
	}
	UpdateLayout();
	CPoint pt = ScreenToWindow(ptScreen);
	bool bSplitter = IsOnSideSplitter(pt);
	bool bScrollbar = !bSplitter && !m_sideScrollTrackRect.IsRectEmpty() &&
		pt.x >= m_sideScrollTrackRect.left - S(5) && pt.x <= m_sidePanelRect.right &&
		pt.y >= m_sideScrollTrackRect.top && pt.y <= m_sideScrollTrackRect.bottom;
	int nItem = (!bSplitter && !bScrollbar) ? FindItem(pt) : -1;
	if (nItem >= 0 && !IsItemEnabled(m_items[nItem])) {
		nItem = -1;
	}
	int nSide = (!bSplitter && !bScrollbar && nItem < 0 && m_sidePanelRect.PtInRect(pt)) ? FindSideHit(pt) : -1;
	int nStatus = (!bSplitter && !bScrollbar && nItem < 0 && nSide < 0 && m_statusBarRect.PtInRect(pt)) ? FindStatusButton(pt) : -1;
	int nFilmstrip = (!bSplitter && !bScrollbar && nItem < 0 && nSide < 0 && nStatus < 0 && GetFilmstripRect().PtInRect(pt)) ? FindFilmstripHit(pt) : -1;
	bool bFileDrag = IsInFileDragArea(pt) && nStatus < 0;
	if (bFileDrag != m_bHoverFileDrag) {
		m_bHoverFileDrag = bFileDrag;
		if (bFileDrag) {
			CRect dragRect(m_statusBarRect.left, m_statusBarRect.top - S(30), m_statusBarRect.left + m_statusBarRect.Width() * 2 / 5, m_statusBarRect.top - S(30));
			ScheduleTooltip(CNLS::GetString(_T("Drag the file name to copy the file to other applications")), dragRect);
		} else {
			HideTooltip();
		}
	}
	if (nItem != m_nHoverItem || nSide != m_nHoverSide || nStatus != m_nHoverStatus || nFilmstrip != m_nHoverFilmstrip ||
		bSplitter != m_bHoverSplitter || bScrollbar != m_bHoverScrollbar) {
		unsigned nDirty = 0;
		if (nItem != m_nHoverItem) nDirty |= PART_TOOLBAR | PART_STATUS; // toolbar hover updates status bar hint text
		if (nStatus != m_nHoverStatus || nFilmstrip != m_nHoverFilmstrip) nDirty |= PART_STATUS;
		if (nSide != m_nHoverSide || bSplitter != m_bHoverSplitter || bScrollbar != m_bHoverScrollbar) nDirty |= PART_SIDE;
		m_nHoverItem = nItem;
		m_nHoverSide = nSide;
		m_nHoverStatus = nStatus;
		m_nHoverFilmstrip = nFilmstrip;
		m_bHoverSplitter = bSplitter;
		m_bHoverScrollbar = bScrollbar;
		if (bSplitter) {
			CRect tipAnchor(m_sidePanelRect.left - S(4), pt.y, m_sidePanelRect.left + S(4), pt.y + S(8));
			ScheduleTooltip(CNLS::GetString(_T("Drag to resize panel (double click to reset)")), tipAnchor);
		} else if (nItem >= 0 && m_items[nItem].Tooltip != NULL) {
			ScheduleTooltip(GetTooltipText(m_items[nItem].Tooltip, m_items[nItem].Type == IT_Button ? m_items[nItem].Command : 0), m_items[nItem].Rect);
		} else if (nSide >= 0 && m_sideHits[nSide].Tooltip != NULL) {
			ScheduleTooltip(CNLS::GetString(m_sideHits[nSide].Tooltip), m_sideHits[nSide].Rect);
		} else if (nStatus >= 0 && m_statusButtons[nStatus].Tooltip != NULL) {
			CRect tipAnchor = m_statusButtons[nStatus].Rect;
			tipAnchor.OffsetRect(0, -S(30));
			ScheduleTooltip(GetTooltipText(m_statusButtons[nStatus].Tooltip,
				m_statusButtons[nStatus].Command > 0 ? m_statusButtons[nStatus].Command : 0), tipAnchor);
		} else if (nFilmstrip >= 0 && nFilmstrip < (int)m_filmstripCells.size()) {
			CString sFull = m_filmstripCells[nFilmstrip].second;
			int nSlash = sFull.ReverseFind(_T('\\'));
			CString sName = (nSlash >= 0) ? sFull.Mid(nSlash + 1) : sFull;
			CRect tipAnchor = m_filmstripCells[nFilmstrip].first;
			tipAnchor.OffsetRect(0, -S(30));
			ScheduleTooltip(sName, tipAnchor);
		} else {
			HideTooltip();
		}
		PaintParts(nDirty);
	}
}

bool CWindowChrome::IsInFileDragArea(CPoint ptWindow) {
	CJPEGImage* pImage = m_pMainDlg->GetCurrentImage();
	return m_statusBarRect.PtInRect(ptWindow) && !GetFilmstripRect().PtInRect(ptWindow) && ptWindow.x < m_statusBarRect.left + m_statusBarRect.Width() * 2 / 5 &&
		pImage != NULL && !pImage->IsClipboardImage() && m_pMainDlg->GetFileList() != NULL && m_pMainDlg->GetFileList()->Current() != NULL;
}

void CWindowChrome::OnNCMouseLeave() {
	m_bTrackingMouse = false;
	m_bHoverFileDrag = false;
	m_bLayoutDirty = true;
	m_layoutClientRect = CRect(0, 0, 0, 0);
	HideTooltip();
	if (m_nHoverItem >= 0 || m_nPressedItem >= 0 || m_nHoverSide >= 0 || m_nHoverStatus >= 0 || m_nHoverFilmstrip != -1 || m_bHoverSplitter || m_bHoverScrollbar) {
		m_nHoverItem = m_nPressedItem = m_nHoverSide = m_nHoverStatus = m_nHoverFilmstrip = -1;
		m_bHoverSplitter = m_bHoverScrollbar = false;
		Paint();
	}
}

void CWindowChrome::OnNCLButtonDown(CPoint ptScreen, bool bDoubleClick) {
	HideTooltip();
	UpdateLayout();
	CPoint pt = ScreenToWindow(ptScreen);
	if (IsOnSideSplitter(pt)) {
		if (bDoubleClick) {
			m_nSidePanelWidth96 = 290;
			CSettingsProvider::This().SaveSidePanelWidth(m_nSidePanelWidth96);
			UpdateFrame();
		} else {
			m_eDragMode = DRAG_SPLITTER;
			m_nDragStartX = ptScreen.x;
			m_nDragStartVal = m_nSidePanelWidth96;
			::SetCapture(m_pMainDlg->GetHWND());
			Paint();
		}
		return;
	}
	if (m_sidePanelRect.PtInRect(pt)) {
		if (!m_sideScrollTrackRect.IsRectEmpty() &&
			pt.x >= m_sideScrollTrackRect.left - S(5) && pt.x <= m_sidePanelRect.right &&
			pt.y >= m_sideScrollTrackRect.top && pt.y <= m_sideScrollTrackRect.bottom) {
			int nVisibleHeight = m_sidePanelRect.Height() - S(SIDE_HEADER_HEIGHT);
			int nMaxScroll = max(0, m_nSideContentHeight - nVisibleHeight);
			if (nMaxScroll > 0) {
				if (!m_sideScrollThumbRect.PtInRect(pt)) {
					int nTrackSpan = max(1, m_sideScrollTrackRect.Height() - m_sideScrollThumbRect.Height());
					int nTargetY = pt.y - m_sideScrollTrackRect.top - m_sideScrollThumbRect.Height() / 2;
					m_nSideScroll = max(0, min(nMaxScroll, (int)((__int64)nTargetY * nMaxScroll / nTrackSpan)));
				}
				m_eDragMode = DRAG_SCROLLBAR;
				m_nDragStartY = ptScreen.y;
				m_nDragStartVal = m_nSideScroll;
				::SetCapture(m_pMainDlg->GetHWND());
				Paint();
				return;
			}
		}
		int nHit = FindSideHit(pt);
		if (nHit >= 0) {
			CSideHit hit = m_sideHits[nHit]; // copy, painting rebuilds the list
			ExecuteSideHit(hit, pt, bDoubleClick);
		}
		return;
	}
	if (GetFilmstripRect().PtInRect(pt)) {
		if (m_filmstripPrevRect.PtInRect(pt) || m_filmstripNextRect.PtInRect(pt)) {
			ScrollFilmstrip((m_filmstripPrevRect.PtInRect(pt) ? -1 : 1) * max(1, m_nFilmstripVisible - 1));
			return;
		}
		for (const auto& cell : m_filmstripCells) {
			if (cell.first.PtInRect(pt)) {
				CString sFile = cell.second; // the cells are rebuilt when the new image is painted
				m_pMainDlg->ShowFile(sFile);
				break;
			}
		}
		return;
	}
	for (const auto& statusBtn : m_statusButtons) {
		if (statusBtn.Rect.PtInRect(pt)) {
			if (statusBtn.Command == STATUS_ZOOM_COMMAND) {
				int nCmd = TrackZoomMenu(statusBtn.Rect);
				if (nCmd != 0) m_pMainDlg->ExecuteCommand(nCmd);
			} else {
				m_pMainDlg->ExecuteCommand(statusBtn.Command);
			}
			Paint();
			return;
		}
	}
	if (IsInFileDragArea(pt)) {
		m_bHoverFileDrag = false;
	m_bLayoutDirty = true;
	m_layoutClientRect = CRect(0, 0, 0, 0);
		Share::DragFile(m_pMainDlg->GetHWND(), m_pMainDlg->GetFileList()->Current());
		return;
	}
	int nItem = FindItem(pt);
	if (nItem < 0 || !IsItemEnabled(m_items[nItem])) {
		return;
	}
	if (m_items[nItem].Type == IT_Menu || m_items[nItem].Command == MENU_BUTTON_COMMAND) {
		ExecuteItem(nItem); // menus open on mouse down like the standard Windows menu bar
	} else {
		m_nPressedItem = nItem;
		Paint();
	}
}

void CWindowChrome::OnNCLButtonUp(CPoint ptScreen) {
	UpdateLayout();
	int nItem = FindItem(ScreenToWindow(ptScreen));
	int nPressedItem = m_nPressedItem;
	m_nPressedItem = -1;
	Paint();
	if (nItem >= 0 && nItem == nPressedItem && IsItemEnabled(m_items[nItem])) {
		ExecuteItem(nItem);
	}
}

void CWindowChrome::ScrollFilmstrip(int nCells) {
	CFileList* pFileList = m_pMainDlg->GetFileList();
	if (pFileList == NULL || m_nFilmstripCount <= m_nFilmstripVisible) return;
	int nCurrent = pFileList->CurrentIndex();
	int nFirst = m_nFilmstripFirst >= 0 && m_nFilmstripScrolledAt == nCurrent ? m_nFilmstripFirst : nCurrent - m_nFilmstripVisible / 2;
	nFirst = max(0, min(nFirst, m_nFilmstripCount - m_nFilmstripVisible));
	m_nFilmstripFirst = max(0, min(nFirst + nCells, m_nFilmstripCount - m_nFilmstripVisible));
	m_nFilmstripScrolledAt = nCurrent;
	PaintParts(PART_STATUS);
}

bool CWindowChrome::OnMouseWheel(CPoint ptScreen, int nDelta) {
	UpdateLayout();
	CPoint pt = ScreenToWindow(ptScreen);
	if (m_bShowFilmstrip && GetFilmstripRect().PtInRect(pt)) {
		// the wheel scrolls the thumbnails, the image stays
		ScrollFilmstrip(nDelta > 0 ? -3 : 3);
		return true;
	}
	if (!IsSidePanelExpanded()) {
		return false;
	}
	if (!m_sidePanelRect.PtInRect(pt)) {
		return false;
	}
	// Shift + wheel on a hovered edit slider nudges its value in fine increments
	if (m_eSideTab == TAB_EDIT && (::GetKeyState(VK_SHIFT) & 0x8000) != 0 && m_pMainDlg->GetCurrentImage() != NULL) {
		int nHit = FindSideHit(pt);
		if (nHit >= 0 && m_sideHits[nHit].Type == SH_Slider) {
			int nSlider = m_sideHits[nHit].Value;
			const CSideSlider& slider = m_sliders[nSlider];
			if (IsSliderGroupEnabled(slider.Group)) {
				CImageProcessingParams* pParams = m_pMainDlg->GetImageProcessingParams();
				double dPos = SliderToPosition(slider, pParams->*slider.Value);
				dPos = max(0.0, min(1.0, dPos + (nDelta > 0 ? 0.02 : -0.02)));
				double dVal = PositionToSlider(slider, dPos);
				if (fabs(SliderToPosition(slider, GetSliderDefault(slider)) - dPos) < 0.012) {
					dVal = GetSliderDefault(slider);
				}
				m_pMainDlg->PushUndo(false);
				pParams->*slider.Value = dVal;
				m_pMainDlg->OnImageProcessingChanged();
				Paint();
				return true;
			}
		}
	}
	int nVisibleHeight = m_sidePanelRect.Height() - S(SIDE_HEADER_HEIGHT);
	int nMaxScroll = max(0, m_nSideContentHeight - nVisibleHeight);
	m_nSideScroll = max(0, min(nMaxScroll, m_nSideScroll - nDelta * S(48) / WHEEL_DELTA));
	HideTooltip();
	PaintParts(PART_SIDE);
	return true;
}

bool CWindowChrome::OnTimer(int nTimerId) {
	if (nTimerId == STATUSBAR_MESSAGE_TIMER_EVENT_ID) {
		::KillTimer(m_pMainDlg->GetHWND(), STATUSBAR_MESSAGE_TIMER_EVENT_ID);
		m_sMessage.Empty();
		Paint();
		return true;
	}
	if (nTimerId == TOOLTIP_TIMER_EVENT_ID) {
		::KillTimer(m_pMainDlg->GetHWND(), TOOLTIP_TIMER_EVENT_ID);
		if (m_hTooltip != NULL && !m_sTooltipText.IsEmpty()) {
			TOOLINFO toolInfo{ 0 };
			toolInfo.cbSize = sizeof(toolInfo);
			toolInfo.hwnd = m_pMainDlg->GetHWND();
			toolInfo.uId = 1;
			toolInfo.lpszText = (LPTSTR)(LPCTSTR)m_sTooltipText;
			::SendMessage(m_hTooltip, TTM_UPDATETIPTEXT, 0, (LPARAM)&toolInfo);
			::SendMessage(m_hTooltip, TTM_TRACKPOSITION, 0, MAKELPARAM(m_tooltipPos.x, m_tooltipPos.y));
			::SendMessage(m_hTooltip, TTM_TRACKACTIVATE, TRUE, (LPARAM)&toolInfo);
			// keep the tooltip on the monitor, it is shown at the left edge of the element and can leave the screen at the right
			CRect tooltipRect;
			MONITORINFO monitorInfo{ 0 };
			monitorInfo.cbSize = sizeof(monitorInfo);
			if (::GetWindowRect(m_hTooltip, &tooltipRect) && ::GetMonitorInfo(::MonitorFromPoint(m_tooltipPos, MONITOR_DEFAULTTONEAREST), &monitorInfo) &&
				tooltipRect.right > monitorInfo.rcWork.right) {
				int nX = max((int)monitorInfo.rcWork.left, (int)monitorInfo.rcWork.right - tooltipRect.Width());
				::SendMessage(m_hTooltip, TTM_TRACKPOSITION, 0, MAKELPARAM(nX, m_tooltipPos.y));
			}
		}
		return true;
	}
	return false;
}

void CWindowChrome::OnDragMove(CPoint ptScreen) {
	if (m_eDragMode == DRAG_SLIDER && m_nDragSlider >= 0) {
		SetSliderFromPosition(m_nDragSlider, ScreenToWindow(ptScreen).x);
	} else if (m_eDragMode == DRAG_SPLITTER) {
		double dScale = max(0.5, HelpersGUI::ScreenScaling);
		int nDelta96 = (int)((m_nDragStartX - ptScreen.x) / dScale);
		int nWinW96 = (int)(m_windowRect.Width() / dScale);
		int nClamped = CoreUtils::ClampSidePanelWidth(m_nDragStartVal + nDelta96, nWinW96);
		if (nClamped != m_nSidePanelWidth96) {
			m_nSidePanelWidth96 = nClamped;
			UpdateFrame();
		}
	} else if (m_eDragMode == DRAG_SCROLLBAR) {
		int nVisibleHeight = m_sidePanelRect.Height() - S(SIDE_HEADER_HEIGHT);
		int nMaxScroll = max(0, m_nSideContentHeight - nVisibleHeight);
		int nTrackSpan = max(1, m_sideScrollTrackRect.Height() - m_sideScrollThumbRect.Height());
		int nDeltaScroll = (int)((__int64)(ptScreen.y - m_nDragStartY) * nMaxScroll / nTrackSpan);
		int nNewScroll = max(0, min(nMaxScroll, m_nDragStartVal + nDeltaScroll));
		if (nNewScroll != m_nSideScroll) {
			m_nSideScroll = nNewScroll;
			PaintParts(PART_SIDE);
		}
	}
}

void CWindowChrome::EndDrag() {
	if (m_eDragMode == DRAG_SLIDER && m_nDragSlider >= 0) {
		m_pMainDlg->EndEdit();
	} else if (m_eDragMode == DRAG_SPLITTER) {
		CSettingsProvider::This().SaveSidePanelWidth(m_nSidePanelWidth96);
	}
	m_eDragMode = DRAG_NONE;
	m_nDragSlider = -1;
	Paint();
}

void CWindowChrome::ShowMessage(LPCTSTR sMessage) {
	m_sMessage = sMessage;
	::SetTimer(m_pMainDlg->GetHWND(), STATUSBAR_MESSAGE_TIMER_EVENT_ID, STATUS_MESSAGE_TIMEOUT, NULL);
	PaintParts(PART_STATUS);
}

int CWindowChrome::TrackConvertMenu() {
	HideTooltip();
	HMENU hMenu = Converter::CreatePresetMenu(IDM_FIRST_CONVERT_CMD);
	CPoint pos;
	::GetCursorPos(&pos);
	if (IsToolbarShown()) {
		UpdateLayout();
		for (const CToolbarItem& item : m_items) {
			if (item.Command == IDM_CONVERT_MENU && item.Type == IT_Button && !item.Rect.IsRectEmpty()) {
				pos = CPoint(m_windowRect.left + item.Rect.left, m_windowRect.top + item.Rect.bottom);
				break;
			}
		}
	}
	int nCommand = m_pMainDlg->TrackPopupMenu(pos, hMenu);
	::DestroyMenu(hMenu);
	return nCommand;
}

//////////////////////////////////////////////////////////////////////////////////////////////
// Private
//////////////////////////////////////////////////////////////////////////////////////////////

int CWindowChrome::TrackOverflowMenu(const CRect& rectButton) {
	HMENU hMenu = ::CreatePopupMenu();
	bool bLastWasSeparator = true;
	for (const CToolbarItem& item : m_items) {
		if (!item.Rect.IsRectEmpty() || item.Command == OVERFLOW_COMMAND || item.Command == MENU_BUTTON_COMMAND || item.Type == IT_Menu) {
			continue;
		}
		if (item.Type == IT_Separator) {
			if (!bLastWasSeparator) ::AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
			bLastWasSeparator = true;
			continue;
		}
		CString sText = CNLS::GetString(item.Tooltip);
		CString sKey = (m_pMainDlg->GetKeyMap() != NULL) ? m_pMainDlg->GetKeyMap()->GetKeyStringForCommand(item.Command) : CString();
		if (!sKey.IsEmpty()) sText += _T("\t") + sKey;
		::AppendMenu(hMenu, MF_STRING | (IsItemEnabled(item) ? 0 : MF_GRAYED) | (IsItemChecked(item) ? MF_CHECKED : 0), item.Command, sText);
		bLastWasSeparator = false;
	}
	int nCommand = m_pMainDlg->TrackPopupMenu(CPoint(m_windowRect.left + rectButton.left, m_windowRect.top + rectButton.bottom), hMenu);
	::DestroyMenu(hMenu);
	if (nCommand == IDM_CONVERT_MENU) {
		nCommand = TrackConvertMenu();
	}
	return nCommand;
}

int CWindowChrome::TrackCombinedMainMenu(const CRect& rectButton) {
	HMENU hRoot = ::CreatePopupMenu();
	LPCTSTR menuTitles[] = { _T("File"), _T("Edit"), _T("View"), _T("Navigate"), _T("Tools"), _T("Help") };
	for (int i = 0; i < 6; i++) {
		HMENU hSub = m_pMainDlg->CreateMenuBarMenu(i);
		if (hSub != NULL) {
			::AppendMenu(hRoot, MF_POPUP | MF_STRING, (UINT_PTR)hSub, CNLS::GetString(menuTitles[i]));
		}
	}
	::AppendMenu(hRoot, MF_SEPARATOR, 0, NULL);
	CString sCmd = CNLS::GetString(_T("Command palette..."));
	CString sCmdKey = (m_pMainDlg->GetKeyMap() != NULL) ? m_pMainDlg->GetKeyMap()->GetKeyStringForCommand(IDM_COMMAND_PALETTE) : CString();
	if (!sCmdKey.IsEmpty()) sCmd += _T("\t") + sCmdKey;
	::AppendMenu(hRoot, MF_STRING, IDM_COMMAND_PALETTE, sCmd);
	::AppendMenu(hRoot, MF_STRING, IDM_SETTINGS, CNLS::GetString(_T("Settings...")));

	int nCommand = m_pMainDlg->TrackPopupMenu(CPoint(m_windowRect.left + rectButton.left, m_windowRect.top + rectButton.bottom), hRoot);
	::DestroyMenu(hRoot);
	return nCommand;
}

int CWindowChrome::TrackZoomMenu(const CRect& rectButton) {
	HMENU hMenu = ::CreatePopupMenu();
	double dZoom = m_pMainDlg->GetZoom();
	int nPct = (int)(dZoom * 100.0 + 0.5);
	::AppendMenu(hMenu, MF_STRING, IDM_FIT_TO_SCREEN, CNLS::GetString(_T("Fit to screen")));
	::AppendMenu(hMenu, MF_STRING, IDM_FILL_WITH_CROP, CNLS::GetString(_T("Fill with crop")));
	::AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
	const struct { int Pct; int Cmd; } levels[] = {
		{ 25, IDM_ZOOM_25 }, { 50, IDM_ZOOM_50 }, { 100, IDM_ZOOM_100 }, { 200, IDM_ZOOM_200 }, { 400, IDM_ZOOM_400 }
	};
	for (const auto& lv : levels) {
		CString sLabel;
		sLabel.Format(_T("%d %%"), lv.Pct);
		UINT uFlags = MF_STRING | (abs(nPct - lv.Pct) <= 1 ? MF_CHECKED : 0);
		::AppendMenu(hMenu, uFlags, lv.Cmd, sLabel);
	}
	int nCommand = m_pMainDlg->TrackPopupMenu(CPoint(m_windowRect.left + rectButton.left, m_windowRect.top + rectButton.top), hMenu);
	::DestroyMenu(hMenu);
	return nCommand;
}

int CWindowChrome::ToolbarHeight() {
	return IsCompactToolbar() ? S(COMPACT_TOOLBAR_HEIGHT) : (S(MENUBAR_HEIGHT) + S(TOOLBAR_HEIGHT));
}
int CWindowChrome::StatusBarHeight() { return S(STATUSBAR_HEIGHT) + (m_bShowFilmstrip ? S(FILMSTRIP_HEIGHT) : 0); }

CRect CWindowChrome::GetFilmstripRect() {
	if (!m_bShowFilmstrip || m_statusBarRect.IsRectEmpty()) {
		return CRect(0, 0, 0, 0);
	}
	return CRect(m_statusBarRect.left, m_statusBarRect.top, m_statusBarRect.right, m_statusBarRect.bottom - S(STATUSBAR_HEIGHT));
}

void CWindowChrome::SetShowFilmstrip(bool bShow) {
	m_bShowFilmstrip = bShow;
	CSettingsProvider::This().SaveShowFilmstrip(bShow);
	UpdateFrame();
}
int CWindowChrome::SidePanelWidth() { return m_bSideCollapsed ? S(SIDE_COLLAPSED_WIDTH) : S(m_nSidePanelWidth96); }

CPoint CWindowChrome::ScreenToWindow(CPoint ptScreen) {
	return CPoint(ptScreen.x - m_windowRect.left, ptScreen.y - m_windowRect.top);
}

void CWindowChrome::SaveSettings() {
	CSettingsProvider::This().SaveWindowChromeSettings(m_bShowToolbar, m_bShowStatusBar, m_bShowSidePanel, m_bSideCollapsed);
}

CString CWindowChrome::GetTooltipText(LPCTSTR sTooltip, int nCommand) {
	CString sText = CNLS::GetString(sTooltip);
	if (nCommand != 0 && m_pMainDlg->GetKeyMap() != NULL) {
		CString sKey = m_pMainDlg->GetKeyMap()->GetKeyStringForCommand(nCommand);
		if (!sKey.IsEmpty()) {
			sText += _T("  (") + sKey + _T(")");
		}
	}
	return sText;
}

void CWindowChrome::ScheduleTooltip(LPCTSTR sText, CRect rectWindow) {
	HideTooltip();
	m_sTooltipText = sText;
	m_tooltipPos = CPoint(m_windowRect.left + rectWindow.left, m_windowRect.top + rectWindow.bottom + S(4));
	::SetTimer(m_pMainDlg->GetHWND(), TOOLTIP_TIMER_EVENT_ID, TOOLTIP_DELAY, NULL);
}

void CWindowChrome::HideTooltip() {
	::KillTimer(m_pMainDlg->GetHWND(), TOOLTIP_TIMER_EVENT_ID);
	m_sTooltipText.Empty();
	if (m_hTooltip != NULL) {
		TOOLINFO toolInfo{ 0 };
		toolInfo.cbSize = sizeof(toolInfo);
		toolInfo.hwnd = m_pMainDlg->GetHWND();
		toolInfo.uId = 1;
		::SendMessage(m_hTooltip, TTM_TRACKACTIVATE, FALSE, (LPARAM)&toolInfo);
	}
}

void CWindowChrome::UpdateLayout() {
	HWND hWnd = m_pMainDlg->GetHWND();
	::GetWindowRect(hWnd, &m_windowRect);
	CRect clientRect;
	::GetClientRect(hWnd, &clientRect);
	CPoint clientOrigin(0, 0);
	::ClientToScreen(hWnd, &clientOrigin);
	CRect client(CPoint(clientOrigin.x - m_windowRect.left, clientOrigin.y - m_windowRect.top), clientRect.Size());

	if (!m_bLayoutDirty && client == m_layoutClientRect) {
		return;
	}
	m_layoutClientRect = client;
	m_bLayoutDirty = false;

	int nSidePanel = IsSidePanelShown() ? SidePanelWidth() : 0;
	m_toolbarRect = IsToolbarShown() ? CRect(client.left, client.top - ToolbarHeight(), client.right + nSidePanel, client.top) : CRect(0, 0, 0, 0);
	m_statusBarRect = IsStatusBarShown() ? CRect(client.left, client.bottom, client.right + nSidePanel, client.bottom + StatusBarHeight()) : CRect(0, 0, 0, 0);
	m_sidePanelRect = (nSidePanel > 0) ? CRect(client.right, client.top, client.right + nSidePanel, client.bottom) : CRect(0, 0, 0, 0);

	HDC hDC = ::GetDC(NULL);
	HFONT hOldFont = (HFONT)::SelectObject(hDC, m_hFont);
	int nLast = (int)m_items.size() - 1; // the overflow button

	if (IsCompactToolbar()) {
		int nTop = m_toolbarRect.top + S(ITEM_MARGIN);
		int nBottom = m_toolbarRect.bottom - S(ITEM_MARGIN);
		int nGap = S(2);

		// Reset all rects first
		for (CToolbarItem& item : m_items) {
			item.Rect = CRect(0, 0, 0, 0);
		}
		if (!m_toolbarRect.IsRectEmpty()) {
			auto IsRightItem = [](int nCmd) {
				return nCmd == IDM_COMMAND_PALETTE || nCmd == IDM_TOGGLE_SIDEPANEL || nCmd == IDM_FULL_SCREEN_MODE;
			};

			// Anchor right utility cluster: [Search/Commands Pill] [Side Panel] [Fullscreen]
			int nRightEdge = m_toolbarRect.right - S(8);
			int nBarW = m_toolbarRect.Width();
			int nSearchW = (nBarW >= S(960)) ? S(212) : (nBarW >= S(740)) ? S(128) : S(BUTTON_WIDTH);
			int rightCmds[3] = { IDM_FULL_SCREEN_MODE, IDM_TOGGLE_SIDEPANEL, IDM_COMMAND_PALETTE };
			for (int rc = 0; rc < 3; rc++) {
				int nCmd = rightCmds[rc];
				for (int i = 0; i < nLast; i++) {
					if (m_items[i].Type == IT_Button && m_items[i].Command == nCmd) {
						int nW = (nCmd == IDM_COMMAND_PALETTE) ? nSearchW : S(BUTTON_WIDTH);
						if (nRightEdge - nW > m_toolbarRect.left + S(60)) {
							m_items[i].Rect = CRect(nRightEdge - nW, nTop, nRightEdge, nBottom);
							nRightEdge -= nW + nGap;
						}
						break;
					}
				}
			}

			int nLeftAreaRight = nRightEdge - S(6);
			for (int nPass = 0; nPass < 2; nPass++) {
				int nRight = nLeftAreaRight - (nPass == 1 ? S(BUTTON_WIDTH) : 0);
				bool bAllFit = true;
				int nX = m_toolbarRect.left + S(8);
				bool bRowStart = true;
				int nLastPlacedSep = -1;
				for (int i = 0; i < nLast; i++) {
					CToolbarItem& item = m_items[i];
					if (item.Type == IT_Menu || IsRightItem(item.Command)) {
						continue;
					}
					if (item.Type == IT_Separator && bRowStart) {
						item.Rect = CRect(0, 0, 0, 0);
						continue;
					}
					bRowStart = false;
					int nWidth;
					if (item.Type == IT_Separator) {
						nWidth = S(SEPARATOR_WIDTH);
					} else if (item.Glyph == 0 || !m_bHasIconFont) {
						SIZE textSize;
						::GetTextExtentPoint32(hDC, item.Text, item.Text.GetLength(), &textSize);
						nWidth = max(S(BUTTON_WIDTH), (int)textSize.cx + 2 * S(MENU_TITLE_PADDING));
					} else {
						nWidth = S(BUTTON_WIDTH);
					}
					if (nX + nWidth > nRight) {
						item.Rect = CRect(0, 0, 0, 0);
						bAllFit &= (item.Type == IT_Separator);
					} else {
						item.Rect = CRect(nX, nTop, nX + nWidth, nBottom);
						nLastPlacedSep = (item.Type == IT_Separator) ? i : -1;
					}
					nX += nWidth + (item.Type == IT_Separator ? 0 : S(1));
				}
				// Hide dangling separator right before the overflow/right edge
				if (nLastPlacedSep >= 0) {
					m_items[nLastPlacedSep].Rect = CRect(0, 0, 0, 0);
				}
				m_items[nLast].Rect = CRect(0, 0, 0, 0);
				if (bAllFit) {
					break;
				}
				if (nPass == 1 && nRight >= m_toolbarRect.left + S(8)) {
					m_items[nLast].Rect = CRect(nRight, nTop, nRight + S(BUTTON_WIDTH), nBottom);
				}
			}
		}
	} else {
		// Classic 2-row mode: menu titles in row 1, toolbar buttons in row 2
		int nMenuTop = m_toolbarRect.top + S(2);
		int nMenuBottom = m_toolbarRect.top + S(MENUBAR_HEIGHT) - S(2);
		int nTop = m_toolbarRect.top + S(MENUBAR_HEIGHT) + S(ITEM_MARGIN);
		int nBottom = m_toolbarRect.bottom - S(ITEM_MARGIN);
		for (int nPass = 0; nPass < 2; nPass++) {
			int nRight = m_toolbarRect.right - S(4) - (nPass == 1 ? S(BUTTON_WIDTH) : 0);
			bool bAllFit = true;
			int nMenuX = m_toolbarRect.left + S(6);
			int nX = m_toolbarRect.left + S(6);
			bool bRowStart = true;
			for (int i = 0; i < nLast; i++) {
				CToolbarItem& item = m_items[i];
				if (item.Command == MENU_BUTTON_COMMAND) {
					item.Rect = CRect(0, 0, 0, 0);
					continue;
				}
				if (item.Type == IT_Menu) {
					SIZE textSize;
					::GetTextExtentPoint32(hDC, item.Text, item.Text.GetLength(), &textSize);
					int nMenuWidth = (int)textSize.cx + 2 * S(MENU_TITLE_PADDING);
					item.Rect = (m_toolbarRect.IsRectEmpty() || nMenuX + nMenuWidth > m_toolbarRect.right - S(4)) ? CRect(0, 0, 0, 0) :
						CRect(nMenuX, nMenuTop, nMenuX + nMenuWidth, nMenuBottom);
					nMenuX += nMenuWidth;
					continue;
				}
				if (item.Type == IT_Separator && bRowStart) {
					item.Rect = CRect(0, 0, 0, 0); // no separator at the start of the button row
					continue;
				}
				bRowStart = false;
				int nWidth;
				if (item.Type == IT_Separator) {
					nWidth = S(SEPARATOR_WIDTH);
				} else if (item.Glyph == 0 || !m_bHasIconFont) {
					SIZE textSize;
					::GetTextExtentPoint32(hDC, item.Text, item.Text.GetLength(), &textSize);
					nWidth = max(S(BUTTON_WIDTH), (int)textSize.cx + 2 * S(MENU_TITLE_PADDING));
				} else {
					nWidth = S(BUTTON_WIDTH);
				}
				if (m_toolbarRect.IsRectEmpty() || nX + nWidth > nRight) {
					item.Rect = CRect(0, 0, 0, 0);
					bAllFit &= item.Type == IT_Separator;
				} else {
					item.Rect = CRect(nX, nTop, nX + nWidth, nBottom);
				}
				nX += nWidth;
			}
			m_items[nLast].Rect = CRect(0, 0, 0, 0);
			if (bAllFit || m_toolbarRect.IsRectEmpty()) {
				break;
			}
			if (nPass == 1) {
				m_items[nLast].Rect = CRect(nRight, nTop, nRight + S(BUTTON_WIDTH), nBottom);
			}
		}
	}
	::SelectObject(hDC, hOldFont);
	::ReleaseDC(NULL, hDC);
}

int CWindowChrome::FindItem(CPoint ptWindow) {
	for (int i = 0; i < (int)m_items.size(); i++) {
		if (m_items[i].Type != IT_Separator && m_items[i].Rect.PtInRect(ptWindow)) {
			return i;
		}
	}
	return -1;
}

int CWindowChrome::FindSideHit(CPoint ptWindow) {
	for (int i = 0; i < (int)m_sideHits.size(); i++) {
		if (m_sideHits[i].Rect.PtInRect(ptWindow)) {
			return i;
		}
	}
	return -1;
}

int CWindowChrome::FindStatusButton(CPoint ptWindow) {
	for (int i = 0; i < (int)m_statusButtons.size(); i++) {
		if (m_statusButtons[i].Rect.PtInRect(ptWindow)) {
			return i;
		}
	}
	return -1;
}

int CWindowChrome::FindFilmstripHit(CPoint ptWindow) {
	if (m_filmstripPrevRect.PtInRect(ptWindow)) return -2;
	if (m_filmstripNextRect.PtInRect(ptWindow)) return -3;
	for (int i = 0; i < (int)m_filmstripCells.size(); i++) {
		if (m_filmstripCells[i].first.PtInRect(ptWindow)) return i;
	}
	return -1;
}

void CWindowChrome::AddSideHit(ESideHitType eType, int nValue, const CRect& rectPanel, LPCTSTR sTooltip) {
	CSideHit hit = { eType, nValue, rectPanel, sTooltip };
	hit.Rect.OffsetRect(m_hitOrigin);
	// elements scrolled out of the content area of the panel can not be clicked
	CRect visibleRect = m_sidePanelRect;
	if (eType != SH_Collapse && eType != SH_Expand && eType != SH_Tab && !m_bSideCollapsed) {
		visibleRect.top += S(SIDE_HEADER_HEIGHT);
	}
	hit.Rect.IntersectRect(&hit.Rect, &visibleRect);
	if (!hit.Rect.IsRectEmpty()) {
		m_sideHits.push_back(hit);
	}
}

bool CWindowChrome::IsItemEnabled(const CToolbarItem& item) {
	if (!item.NeedsImage) {
		return true;
	}
	if (m_pMainDlg->GetCurrentImage() == NULL) {
		return false;
	}
	if (item.Command == IDM_CONVERT_MENU || item.Command == IDM_SHARE || item.Command == IDM_MOVE_TO_RECYCLE_BIN_CONFIRM) {
		return !m_pMainDlg->GetCurrentImage()->IsClipboardImage();
	}
	return true;
}

bool CWindowChrome::IsItemChecked(const CToolbarItem& item) {
	switch (item.Command) {
		case IDM_TOGGLE_SIDEPANEL: return m_bShowSidePanel && !m_bSideCollapsed;
		case IDM_TOGGLE_EDITPANEL: return IsEditTabShown();
		case IDM_TOGGLE_DRAWPANEL: return IsDrawTabShown();
		case IDM_COMPARE_BEFORE_AFTER: return m_pMainDlg->IsCompareMode();
		case IDM_START_SCREEN: return m_pMainDlg->IsStartScreenActive();
		case IDM_FOLDER_GRID: return m_pMainDlg->IsFolderGridActive();
	}
	return false;
}

double CWindowChrome::GetSliderDefault(const CSideSlider& slider) {
	// the default values of the INI file, e.g. Sharpen=0.3, not the neutral value of the parameter
	CImageProcessingParams defaults = m_pMainDlg->GetDefaultImageProcessingParams();
	return defaults.*slider.Value;
}

bool CWindowChrome::IsSliderGroupEnabled(int nGroup) {
	if (nGroup == 1) return m_pMainDlg->IsLDC();
	if (nGroup == 2) return m_pMainDlg->IsAutoContrast();
	return true;
}

void CWindowChrome::ExecuteItem(int nIndex) {
	const CToolbarItem& item = m_items[nIndex];
	int nCommand = 0;
	if (item.Type == IT_Menu) {
		m_nPressedItem = nIndex;
		Paint();
		HMENU hMenu = m_pMainDlg->CreateMenuBarMenu(item.Command);
		if (hMenu != NULL) {
			nCommand = m_pMainDlg->TrackPopupMenu(CPoint(m_windowRect.left + item.Rect.left, m_windowRect.top + item.Rect.bottom), hMenu);
			::DestroyMenu(hMenu);
		}
		m_nPressedItem = m_nHoverItem = -1;
		Paint();
	} else if (item.Command == MENU_BUTTON_COMMAND) {
		m_nPressedItem = nIndex;
		Paint();
		nCommand = TrackCombinedMainMenu(item.Rect);
		m_nPressedItem = m_nHoverItem = -1;
		Paint();
	} else if (item.Command == IDM_CONVERT_MENU) {
		nCommand = TrackConvertMenu();
	} else if (item.Command == OVERFLOW_COMMAND) {
		nCommand = TrackOverflowMenu(item.Rect);
	} else {
		nCommand = item.Command;
	}
	if (nCommand != 0) {
		m_pMainDlg->ExecuteCommand(nCommand);
	}
}

void CWindowChrome::ExecuteSideHit(const CSideHit& hit, CPoint ptWindow, bool bDoubleClick) {
	// the expand button of the collapsed panel is where the collapse button was, a double click must not toggle twice
	if (bDoubleClick && (hit.Type == SH_Collapse || hit.Type == SH_Expand)) {
		return;
	}
	switch (hit.Type) {
		case SH_Collapse:
			SetSidePanelCollapsed(true);
			break;
		case SH_Expand:
			SetSidePanelCollapsed(false);
			break;
		case SH_Tab:
			ShowSideTab((ESideTab)hit.Value);
			break;
		case SH_Location:
			if (!m_sLocationURL.IsEmpty()) {
				::ShellExecute(m_pMainDlg->GetHWND(), _T("open"), m_sLocationURL, NULL, NULL, SW_SHOWNORMAL);
			}
			break;
		case SH_SliderReset:
			if (m_pMainDlg->GetCurrentImage() != NULL && hit.Value >= 0 && hit.Value < (int)m_sliders.size() &&
				IsSliderGroupEnabled(m_sliders[hit.Value].Group)) {
				m_pMainDlg->PushUndo(false);
				const CSideSlider& slider = m_sliders[hit.Value];
				m_pMainDlg->GetImageProcessingParams()->*slider.Value = GetSliderDefault(slider);
				m_pMainDlg->OnImageProcessingChanged();
				Paint();
			}
			break;
		case SH_Slider:
			if (m_pMainDlg->GetCurrentImage() == NULL || !IsSliderGroupEnabled(m_sliders[hit.Value].Group)) {
				break;
			}
			if (bDoubleClick) {
				// double click resets the value
				m_pMainDlg->PushUndo(false);
				const CSideSlider& slider = m_sliders[hit.Value];
				m_pMainDlg->GetImageProcessingParams()->*slider.Value = GetSliderDefault(slider);
				m_pMainDlg->OnImageProcessingChanged();
				Paint();
			} else {
				m_eDragMode = DRAG_SLIDER;
				m_nDragSlider = hit.Value;
				m_pMainDlg->BeginEdit();
				::SetCapture(m_pMainDlg->GetHWND());
				SetSliderFromPosition(hit.Value, ptWindow.x);
			}
			break;
		case SH_GroupCheck:
			if (m_pMainDlg->GetCurrentImage() != NULL) {
				m_pMainDlg->ExecuteCommand(hit.Value == 1 ? IDM_LDC : IDM_AUTO_CORRECTION);
				Paint();
			}
			break;
		case SH_Button:
			m_pMainDlg->ExecuteCommand(hit.Value);
			Paint();
			break;
		case SH_InfoView:
			m_bInfoMetadata = hit.Value == 1;
			m_nSideScroll = 0;
			HideTooltip();
			Paint();
			break;
		case SH_Meta:
			{
				const std::vector<Metadata::CEntry>& entries = m_pMainDlg->GetMetadata();
				if (hit.Value < 0 || hit.Value >= (int)entries.size()) {
					break;
				}
				HideTooltip();
				if (entries[hit.Value].Writable) {
					m_pMainDlg->EditMetadata(hit.Value);
				} else if (::OpenClipboard(m_pMainDlg->GetHWND())) {
					// read only values are copied
					const CString& sValue = entries[hit.Value].Value;
					::EmptyClipboard();
					size_t nBytes = (sValue.GetLength() + 1) * sizeof(TCHAR);
					HGLOBAL hText = ::GlobalAlloc(GMEM_MOVEABLE, nBytes);
					if (hText != NULL) {
						memcpy(::GlobalLock(hText), (LPCTSTR)sValue, nBytes);
						::GlobalUnlock(hText);
						::SetClipboardData(CF_UNICODETEXT, hText);
					}
					ExcludeFromCloudClipboard();
					::CloseClipboard();
					ShowMessage(CNLS::GetString(_T("The value was copied to the clipboard.")));
				}
				Paint();
			}
			break;
		case SH_Rating:
			// clicking the current rating removes it
			m_pMainDlg->SetRating(m_pMainDlg->GetRating() == hit.Value ? 0 : hit.Value);
			break;
		case SH_Tool:
			m_pMainDlg->GetAnnotations()->SetTool((CAnnotations::ETool)hit.Value);
			Paint();
			break;
		case SH_Color:
			m_pMainDlg->GetAnnotations()->SetColor((COLORREF)hit.Value);
			Paint();
			break;
		case SH_Width:
			m_pMainDlg->GetAnnotations()->SetWidth(hit.Value);
			Paint();
			break;
	}
}

double CWindowChrome::SliderToPosition(const CSideSlider& slider, double dValue) {
	double dMin = slider.Logarithmic ? log10(slider.Min) : slider.Min;
	double dMax = slider.Logarithmic ? log10(slider.Max) : slider.Max;
	double dX = (slider.Logarithmic ? log10(max(1e-6, dValue)) : dValue) * (slider.Inverted ? -1 : 1);
	return max(0.0, min(1.0, (dX - dMin) / (dMax - dMin)));
}

double CWindowChrome::PositionToSlider(const CSideSlider& slider, double dPosition) {
	double dMin = slider.Logarithmic ? log10(slider.Min) : slider.Min;
	double dMax = slider.Logarithmic ? log10(slider.Max) : slider.Max;
	double dX = (dMin + dPosition * (dMax - dMin)) * (slider.Inverted ? -1 : 1);
	return slider.Logarithmic ? pow(10.0, dX) : dX;
}

void CWindowChrome::SetSliderFromPosition(int nSlider, int nXWindow) {
	for (const CSideHit& hit : m_sideHits) {
		if (hit.Type == SH_Slider && hit.Value == nSlider) {
			// the hit rectangle has the knob radius as margin on both sides
			int nMargin = S(8);
			double dPosition = (double)(nXWindow - hit.Rect.left - nMargin) / max(1, hit.Rect.Width() - 2 * nMargin);
			dPosition = max(0.0, min(1.0, dPosition));
			const CSideSlider& slider = m_sliders[nSlider];
			double dValue = PositionToSlider(slider, dPosition);
			// snap to the default value close to it
			if (fabs(SliderToPosition(slider, GetSliderDefault(slider)) - dPosition) < 0.015) {
				dValue = GetSliderDefault(slider);
			}
			m_pMainDlg->GetImageProcessingParams()->*slider.Value = dValue;
			m_pMainDlg->OnImageProcessingChanged();
			Paint();
			return;
		}
	}
}

void CWindowChrome::PaintItem(CDC& dc, const CToolbarItem& item, int nIndex) {
	if (item.Rect.IsRectEmpty()) {
		return;
	}
	if (item.Type == IT_Separator) {
		int nX = (item.Rect.left + item.Rect.right) / 2;
		dc.FillSolidRect(nX, item.Rect.top + S(6), max(1, S(1)), item.Rect.Height() - S(12), m_colors.Border);
		return;
	}

	bool bEnabled = IsItemEnabled(item);
	bool bChecked = IsItemChecked(item);
	bool bHover = bEnabled && (nIndex == m_nHoverItem);
	bool bPressed = bEnabled && (nIndex == m_nPressedItem);

	// Wide command palette search pill in compact toolbar mode
	if (item.Command == IDM_COMMAND_PALETTE && item.Rect.Width() >= S(90)) {
		COLORREF bg = bPressed ? m_colors.Pressed : bHover ? m_colors.Hover : m_colors.PanelBackground;
		COLORREF bd = (bHover || bPressed) ? m_colors.BorderStrong : m_colors.Border;
		{
			Gdiplus::Graphics g(dc.m_hDC);
			g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
			UIGraphics::FillRoundRect(g, item.Rect, bg, item.Rect.Height() * 0.5f, bd, (float)max(1, S(1)));
		}

		int nPadX = S(10);
		int nIconW = S(16);
		if (m_bHasIconFont && m_hSmallIconFont != NULL) {
			HFONT hOld = dc.SelectFont(m_hSmallIconFont);
			dc.SetTextColor(bHover ? m_colors.Text : m_colors.DimText);
			CRect iconRc(item.Rect.left + nPadX, item.Rect.top, item.Rect.left + nPadX + nIconW, item.Rect.bottom);
			wchar_t glyph[2] = { item.Glyph, 0 };
			dc.DrawText(glyph, 1, &iconRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
			dc.SelectFont(hOld);
		}
		int nTextLeft = item.Rect.left + nPadX + (m_bHasIconFont ? nIconW + S(4) : 0);
		int nTextRight = item.Rect.right - nPadX;
		if (item.Rect.Width() >= S(188)) {
			CString sHint = _T("Ctrl+Shift+P");
			HFONT hOldSmall = dc.SelectFont(m_hSmallFont);
			CRect measure(0, 0, 0, 0);
			dc.DrawText(sHint, -1, &measure, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
			CRect hintRc(nTextRight - measure.Width(), item.Rect.top, nTextRight, item.Rect.bottom);
			dc.SetTextColor(m_colors.DimText);
			dc.DrawText(sHint, -1, &hintRc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
			dc.SelectFont(hOldSmall);
			nTextRight = hintRc.left - S(6);
		}
		HFONT hOldFont = dc.SelectFont(m_hFont);
		dc.SetTextColor(bHover ? m_colors.Text : m_colors.DimText);
		CRect labelRc(nTextLeft, item.Rect.top, max(nTextLeft, nTextRight), item.Rect.bottom);
		dc.DrawText(CNLS::GetString(_T("Commands")), -1, &labelRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
		dc.SelectFont(hOldFont);
		return;
	}

	bool bDestructive = (item.Command == IDM_MOVE_TO_RECYCLE_BIN_CONFIRM);
	COLORREF background = m_colors.Background;
	COLORREF border = CLR_INVALID;
	COLORREF iconColor = bEnabled ? m_colors.Text : m_colors.DimText;
	if (bDestructive && (bHover || bPressed)) {
		background = UIGraphics::BlendColor(m_colors.Background, m_colors.Danger, bPressed ? 0.30f : 0.20f);
		border = m_colors.Danger;
		iconColor = m_colors.Danger;
	} else if (bPressed) {
		background = m_colors.Pressed;
		border = m_colors.Border;
	} else if (bHover) {
		background = m_colors.Hover;
		border = bChecked ? m_colors.Accent : CLR_INVALID;
	} else if (bChecked) {
		background = m_colors.Checked;
		border = UIGraphics::BlendColor(m_colors.Border, m_colors.Accent, 0.55f);
		iconColor = m_colors.Accent;
	}
	if (background != m_colors.Background) {
		FillRoundRect(dc, item.Rect, background, S(12), border);
	}
	if (bChecked && item.Type == IT_Button) {
		int nBarW = min(S(14), max(S(6), item.Rect.Width() - S(14)));
		int nBarH = max(2, S(2));
		int nBarX = item.Rect.CenterPoint().x - nBarW / 2;
		dc.FillSolidRect(nBarX, item.Rect.bottom - nBarH - S(1), nBarW, nBarH, m_colors.Accent);
	}

	dc.SetTextColor(iconColor);
	CRect textRect = item.Rect;
	if (item.Type == IT_Menu || item.Glyph == 0 || !m_bHasIconFont) {
		HFONT hOldFont = dc.SelectFont(m_hFont);
		dc.DrawText(item.Text, -1, &textRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		dc.SelectFont(hOldFont);
		return;
	}

	wchar_t glyph[2] = { item.Glyph, 0 };
	if (!item.Mirror) {
		HFONT hOldFont = dc.SelectFont(m_hIconFont);
		dc.DrawText(glyph, 1, &textRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		dc.SelectFont(hOldFont);
	} else {
		// paint into a helper bitmap and copy it mirrored
		int nW = textRect.Width(), nH = textRect.Height();
		CDC glyphDC;
		glyphDC.CreateCompatibleDC(dc);
		CBitmap glyphBitmap;
		glyphBitmap.CreateCompatibleBitmap(dc, nW, nH);
		HBITMAP hOldBitmap = glyphDC.SelectBitmap(glyphBitmap);
		glyphDC.FillSolidRect(0, 0, nW, nH, background);
		glyphDC.SetBkMode(TRANSPARENT);
		glyphDC.SetTextColor(iconColor);
		HFONT hOldFont = glyphDC.SelectFont(m_hIconFont);
		CRect glyphRect(0, 0, nW, nH);
		glyphDC.DrawText(glyph, 1, &glyphRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		glyphDC.SelectFont(hOldFont);
		// keep the rounded corners of the hover background, only the inner part is copied
		int nInset = S(4);
		dc.StretchBlt(textRect.right - 1 - nInset, textRect.top + nInset, -(nW - 2 * nInset), nH - 2 * nInset, glyphDC, nInset, nInset, nW - 2 * nInset, nH - 2 * nInset, SRCCOPY);
		glyphDC.SelectBitmap(hOldBitmap);
	}
}

void CWindowChrome::PaintToolbar(CDC& dc) {
	dc.FillSolidRect(&m_toolbarRect, m_colors.Background);
	if (!IsCompactToolbar()) {
		DrawHorizontalLine(dc, m_toolbarRect.left, m_toolbarRect.right, m_toolbarRect.top + S(MENUBAR_HEIGHT) - max(1, S(1)) / 2, m_colors.Hover);
	}
	DrawHorizontalLine(dc, m_toolbarRect.left, m_toolbarRect.right, m_toolbarRect.bottom - max(1, S(1)), m_colors.Border);
	for (int i = 0; i < (int)m_items.size(); i++) {
		PaintItem(dc, m_items[i], i);
	}
}

CString CWindowChrome::GetStatusText() {
	CJPEGImage* pImage = m_pMainDlg->GetCurrentImage();
	CFileList* pFileList = m_pMainDlg->GetFileList();
	CString sText;
	const TCHAR* GAP = _T("   \x00B7   ");
	if (pImage != NULL && pImage->IsClipboardImage()) {
		sText = CNLS::GetString(_T("Clipboard image"));
	} else if (pFileList != NULL && pFileList->Current() != NULL) {
		CString sIndex;
		sIndex.Format(_T("[%d/%d]  "), pFileList->CurrentIndex() + 1, pFileList->Size());
		if (CFileList::GetTagFilter()[0] != 0) {
			// filtered by a tag: the count is of the images with the tag
			sIndex.Format(_T("[%d/%d  #%s]  "), pFileList->CurrentIndex() + 1, pFileList->Size(), CFileList::GetTagFilter());
		}
		sText = sIndex + m_pMainDlg->CurrentFileName(true);
	}
	if (pImage == NULL) {
		return sText;
	}
	CString sPart;
	sPart.Format(_T("%d \x00D7 %d"), pImage->OrigWidth(), pImage->OrigHeight());
	sText += GAP + sPart;
	if (!pImage->IsClipboardImage() && pFileList != NULL && pFileList->Current() != NULL) {
		LPCTSTR sCurrentFile = pFileList->Current();
		if (m_sCachedSizeFile.CompareNoCase(sCurrentFile) != 0) {
			m_sCachedSizeFile = sCurrentFile;
			m_nCachedFileSize = -1;
			WIN32_FILE_ATTRIBUTE_DATA fileData;
			if (::GetFileAttributesEx(sCurrentFile, GetFileExInfoStandard, &fileData)) {
				m_nCachedFileSize = ((__int64)fileData.nFileSizeHigh << 32) | fileData.nFileSizeLow;
			}
		}
		if (m_nCachedFileSize >= 0) {
			sText += GAP + FormatFileSize(m_nCachedFileSize);
		}
	}
	LPCTSTR sFormat = GetImageFormatName(pImage->GetImageFormat());
	if (sFormat[0] != 0) {
		sText += GAP;
		sText += sFormat;
	}
	return sText;
}

void CWindowChrome::PaintFilmstrip(CDC& dc, const CRect& rect) {
	m_filmstripCells.clear();
	dc.FillSolidRect(&rect, m_colors.PanelBackground);
	DrawHorizontalLine(dc, rect.left, rect.right, rect.top, m_colors.Border);
	m_filmstripPrevRect = m_filmstripNextRect = CRect(0, 0, 0, 0);
	CFileList* pFileList = m_pMainDlg->GetFileList();
	if (pFileList == NULL || pFileList->Size() == 0 || pFileList->IsSlideShowList()) {
		return;
	}
	std::list<CFileDesc>& files = pFileList->GetFileList();
	int nCurrent = pFileList->CurrentIndex();
	int nCell = rect.Height() - S(10);
	int nGap = S(6);
	int nCount = (int)files.size();
	int nButton = S(32);
	int nVisible = max(1, (rect.Width() - nGap) / (nCell + nGap));
	if (nVisible < nCount) {
		// buttons for scrolling at both sides
		nVisible = max(1, (rect.Width() - 2 * nButton - nGap) / (nCell + nGap));
	}
	m_nFilmstripVisible = nVisible;
	m_nFilmstripCount = nCount;
	// the current image in the middle, until the user scrolls (wheel, buttons); a new image follows again
	if (m_nFilmstripFirst >= 0 && m_nFilmstripScrolledAt != nCurrent) m_nFilmstripFirst = -1;
	int nTarget = m_nFilmstripFirst >= 0 ? m_nFilmstripFirst : nCurrent - nVisible / 2;
	nTarget = max(0, min(nTarget, max(0, nCount - nVisible)));
	m_nFilmstripTarget = nTarget;
	// another folder or no animation: at once, else the strip glides to the new position
	if (m_dFilmstripPos < 0 || m_nFilmstripLastCount != nCount || !CSettingsProvider::This().SmoothAnimations()) m_dFilmstripPos = nTarget;
	m_nFilmstripLastCount = nCount;
	if (fabs(m_dFilmstripPos - nTarget) > 0.001 && s_pFilmstripChrome != this) {
		s_pFilmstripChrome = this;
		s_nFilmstripTimer = ::SetTimer(NULL, 0, 10, FilmstripAnimationTimer);
	}
	int nStep = nCell + nGap;
	int nFirst = max(0, (int)floor(m_dFilmstripPos));
	int nShift = (int)((m_dFilmstripPos - nFirst) * nStep + 0.5);
	int nLast = min(nCount - 1, nFirst + nVisible - (nShift > 0 ? 0 : 1));
	int nAreaWidth = min(nCount, nVisible) * nStep - nGap;
	int nAreaLeft = rect.left + (rect.Width() - nAreaWidth) / 2;
	int nX = nAreaLeft - nShift;
	// Paint left/right scroll arrow buttons outside the clipped thumbnail area
	if (nVisible < nCount) {
		int nButtonY = rect.top + (rect.Height() - nButton) / 2;
		HFONT hOldFont = dc.SelectFont(m_bHasIconFont ? m_hSmallIconFont : m_hFont);
		dc.SetBkMode(TRANSPARENT);
		for (int nSide = 0; nSide < 2; nSide++) {
			bool bEnabled = nSide == 0 ? nTarget > 0 : nTarget < nCount - nVisible;
			CRect buttonRect = nSide == 0 ? CRect(rect.left + S(3), nButtonY, rect.left + S(3) + nButton, nButtonY + nButton)
				: CRect(rect.right - S(3) - nButton, nButtonY, rect.right - S(3), nButtonY + nButton);
			(nSide == 0 ? m_filmstripPrevRect : m_filmstripNextRect) = bEnabled ? buttonRect : CRect(0, 0, 0, 0);
			bool bBtnHover = bEnabled && m_nHoverFilmstrip == (nSide == 0 ? -2 : -3);
			if (bBtnHover) {
				FillRoundRect(dc, buttonRect, m_colors.Hover, S(12));
			}
			dc.SetTextColor(bEnabled ? m_colors.Text : m_colors.Border);
			LPCTSTR sGlyph = m_bHasIconFont ? (nSide == 0 ? _T("\xE76B") : _T("\xE76C")) : (nSide == 0 ? _T("<") : _T(">"));
			dc.DrawText(sGlyph, -1, &buttonRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		}
		dc.SelectFont(hOldFont);
	}

	struct CStripCell {
		CRect Rect;
		HBITMAP Thumbnail;
		bool Active;
		bool Hover;
	};
	std::vector<CStripCell> cells;
	std::vector<CString> missing;
	int nIndex = 0;
	for (const CFileDesc& file : files) {
		if (nIndex > nLast) break;
		if (nIndex >= nFirst) {
			CRect cellRect(nX, rect.top + S(5), nX + nCell, rect.top + S(5) + nCell);
			m_filmstripCells.push_back(std::make_pair(cellRect, file.GetName()));
			bool bLoaded;
			HBITMAP hThumbnail = m_pThumbnails->Get(file.GetName(), bLoaded);
			if (!bLoaded) missing.push_back(file.GetName());
			bool bActive = (nIndex == nCurrent);
			bool bHover = (m_nHoverFilmstrip == (int)m_filmstripCells.size() - 1);
			cells.push_back({ cellRect, hThumbnail, bActive, bHover });
			nX += nCell + nGap;
		}
		nIndex++;
	}

	int nSavedDC = dc.SaveDC();
	dc.IntersectClipRect(nAreaLeft - S(4), rect.top + 1, nAreaLeft + nAreaWidth + S(4), rect.bottom);

	// Pass 1 (GDI+): rounded card backgrounds (destroyed before GDI StretchBlt!)
	{
		Gdiplus::Graphics g(dc.m_hDC);
		g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
		for (const CStripCell& cell : cells) {
			UIGraphics::FillRoundRect(g, cell.Rect, m_colors.Background, (float)S(5), m_colors.Border, 1.0f);
		}
	}

	// Pass 2 (pure GDI): blit thumbnails cleanly without a live Gdiplus::Graphics holding the HDC
	int nInner = max(4, nCell - S(4));
	dc.SetStretchBltMode(HALFTONE);
	::SetBrushOrgEx(dc.m_hDC, 0, 0, NULL);
	for (const CStripCell& cell : cells) {
		if (cell.Thumbnail != NULL) {
			BITMAP bitmapInfo;
			if (::GetObject(cell.Thumbnail, sizeof(bitmapInfo), &bitmapInfo) > 0 && bitmapInfo.bmWidth > 0 && bitmapInfo.bmHeight != 0) {
				int nSrcH = abs(bitmapInfo.bmHeight);
				double dScale = min((double)nInner / bitmapInfo.bmWidth, (double)nInner / nSrcH);
				int nW = max(1, (int)(bitmapInfo.bmWidth * dScale));
				int nH = max(1, (int)(nSrcH * dScale));
				CDC memDC;
				memDC.CreateCompatibleDC(dc);
				HBITMAP hOld = memDC.SelectBitmap(cell.Thumbnail);
				dc.StretchBlt(cell.Rect.left + (nCell - nW) / 2, cell.Rect.top + (nCell - nH) / 2, nW, nH,
					memDC, 0, 0, bitmapInfo.bmWidth, nSrcH, SRCCOPY);
				memDC.SelectBitmap(hOld);
			}
		}
	}

	// Pass 3 (GDI+): crisp active / hover rounded borders on top (destroyed before RestoreDC!)
	{
		Gdiplus::Graphics g(dc.m_hDC);
		g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
		for (const CStripCell& cell : cells) {
			if (cell.Active || cell.Hover) {
				CRect frameRc = cell.Rect;
				frameRc.InflateRect(cell.Active ? max(1, S(1)) : 0, cell.Active ? max(1, S(1)) : 0);
				UIGraphics::FillRoundRect(g, frameRc, CLR_INVALID, (float)S(6),
					cell.Active ? m_colors.Accent : m_colors.BorderStrong,
					cell.Active ? (float)max(2, S(2)) : (float)max(1, S(1)));
			}
		}
	}

	dc.RestoreDC(nSavedDC);
	if (!missing.empty()) {
		// the current image first, then the others
		m_pThumbnails->Request(missing);
	}
}

bool CWindowChrome::FilmstripAnimationStep() {
	double dDiff = m_nFilmstripTarget - m_dFilmstripPos;
	if (fabs(dDiff) < 0.01) {
		m_dFilmstripPos = m_nFilmstripTarget;
		PaintParts(PART_STATUS);
		return false;
	}
	m_dFilmstripPos += dDiff * 0.25;
	PaintParts(PART_STATUS);
	return true;
}

void CALLBACK CWindowChrome::FilmstripAnimationTimer(HWND, UINT, UINT_PTR, DWORD) {
	if (s_pFilmstripChrome == NULL || !s_pFilmstripChrome->FilmstripAnimationStep()) {
		::KillTimer(NULL, s_nFilmstripTimer);
		s_pFilmstripChrome = NULL;
	}
}

void CWindowChrome::PaintStatusBar(CDC& dc) {
	CRect filmstripRect = GetFilmstripRect();
	if (!filmstripRect.IsRectEmpty()) {
		PaintFilmstrip(dc, filmstripRect);
	}
	CRect barRect(m_statusBarRect.left, m_statusBarRect.bottom - S(STATUSBAR_HEIGHT), m_statusBarRect.right, m_statusBarRect.bottom);
	dc.FillSolidRect(&barRect, m_colors.Background);
	DrawHorizontalLine(dc, barRect.left, barRect.right, barRect.top, m_colors.Border);
	HFONT hOldFont = dc.SelectFont(m_hFont);
	int nPadding = S(10);
	CRect textRect(barRect.left + nPadding, barRect.top, barRect.right - nPadding, barRect.bottom);
	m_statusButtons.clear();

	int nBtnH = max(S(20), barRect.Height() - S(6));
	int nBtnTop = barRect.top + (barRect.Height() - nBtnH) / 2;
	int nRightX = textRect.right;
	int nGap = S(4);

	// 1. Quick view toggle buttons on the far right (Side Panel, Folder Grid, Thumbnail Strip)
	struct CQuickToggle { int Cmd; wchar_t Glyph; LPCTSTR Fallback; LPCTSTR Tooltip; bool Checked; };
	CQuickToggle toggles[] = {
		{ IDM_TOGGLE_SIDEPANEL, 0xE946, _T("i"), _T("Information panel"), m_bShowSidePanel && !m_bSideCollapsed },
		{ IDM_FOLDER_GRID, 0xF0E2, _T("G"), _T("Thumbnails of the folder"), m_pMainDlg->IsFolderGridActive() },
		{ IDM_TOGGLE_FILMSTRIP, 0xE8B9, _T("S"), _T("Thumbnail strip"), m_bShowFilmstrip },
	};
	int nIconBtnW = S(24);
	for (int i = 0; i < 3; i++) {
		if (nRightX - nIconBtnW <= textRect.left + S(120)) break;
		CRect btnRect(nRightX - nIconBtnW, nBtnTop, nRightX, nBtnTop + nBtnH);
		int nIdx = (int)m_statusButtons.size();
		bool bHover = (m_nHoverStatus == nIdx);
		if (bHover || toggles[i].Checked) {
			COLORREF bg = bHover ? m_colors.Hover : m_colors.Checked;
			COLORREF bd = toggles[i].Checked ? UIGraphics::BlendColor(m_colors.Border, m_colors.Accent, 0.55f) : CLR_INVALID;
			FillRoundRect(dc, btnRect, bg, S(8), bd);
		}
		HFONT hPrev = dc.SelectFont(m_bHasIconFont ? m_hSmallIconFont : m_hSmallFont);
		dc.SetTextColor(toggles[i].Checked ? m_colors.Accent : bHover ? m_colors.Text : m_colors.DimText);
		wchar_t glyph[2] = { toggles[i].Glyph, 0 };
		dc.DrawText(m_bHasIconFont ? glyph : toggles[i].Fallback, -1, &btnRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		dc.SelectFont(hPrev);
		m_statusButtons.push_back({ btnRect, toggles[i].Cmd, toggles[i].Tooltip, toggles[i].Checked, false });
		nRightX = btnRect.left - S(2);
	}

	// 2. Interactive Zoom Pill (e.g. "100 % ▾") when an image is loaded
	CJPEGImage* pImg = m_pMainDlg->GetCurrentImage();
	double dZoom = m_pMainDlg->GetZoom();
	if (pImg != NULL && dZoom > 0.0 && nRightX - S(72) > textRect.left + S(120)) {
		nRightX -= S(4);
		dc.FillSolidRect(nRightX, nBtnTop + S(3), max(1, S(1)), nBtnH - S(6), m_colors.Border);
		nRightX -= S(6);

		CString sZoom;
		sZoom.Format(_T("%d %%  \x25BE"), (int)(dZoom * 100.0 + 0.5));
		HFONT hPrev = dc.SelectFont(m_hSmallFont);
		CRect measure(0, 0, 0, 0);
		dc.DrawText(sZoom, -1, &measure, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
		int nPillW = max(S(58), measure.Width() + S(16));
		CRect zoomRect(nRightX - nPillW, nBtnTop, nRightX, nBtnTop + nBtnH);
		int nIdx = (int)m_statusButtons.size();
		bool bHover = (m_nHoverStatus == nIdx);
		FillRoundRect(dc, zoomRect, bHover ? m_colors.Hover : m_colors.ButtonBackground, nBtnH, bHover ? m_colors.BorderStrong : m_colors.Border);
		dc.SetTextColor(bHover ? m_colors.Text : m_colors.Text);
		dc.DrawText(sZoom, -1, &zoomRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		dc.SelectFont(hPrev);
		m_statusButtons.push_back({ zoomRect, STATUS_ZOOM_COMMAND, _T("Zoom level"), false, true });
		nRightX = zoomRect.left - S(8);
	}

	// 3. Animated image playback controls (GIF, APNG, WebP)
	if (pImg != NULL && pImg->IsAnimation() && pImg->NumberOfFrames() > 1) {
		CString sSpeed;
		double dSpeed = m_pMainDlg->GetAnimationSpeed();
		if (dSpeed < 0.75) sSpeed = _T("0.5x");
		else if (dSpeed > 1.5) sSpeed = _T("2x");
		else sSpeed = _T("1x");

		CString sFrame;
		sFrame.Format(_T("%d/%d"), pImg->FrameIndex() + 1, pImg->NumberOfFrames());

		struct CAnimBtnDef { int Cmd; CString Label; int Width; LPCTSTR Tooltip; };
		CAnimBtnDef btns[] = {
			{ IDM_ANIM_PREV_FRAME, _T("\x23EE"), S(26), _T("Previous frame") },
			{ IDM_ANIM_PLAY_PAUSE, m_pMainDlg->IsPlayingAnimation() ? _T("\x23F8") : _T("\x25B6"), S(28), _T("Play / Pause") },
			{ IDM_ANIM_NEXT_FRAME, _T("\x23ED"), S(26), _T("Next frame") },
			{ IDM_ANIM_SPEED, sSpeed, S(38), _T("Playback speed") },
			{ IDM_ANIM_SAVE_FRAME, CNLS::GetString(_T("Save frame")), S(78), _T("Save current frame as PNG...") },
		};
		for (int i = (int)(sizeof(btns) / sizeof(btns[0])) - 1; i >= 0; i--) {
			if (nRightX - btns[i].Width <= textRect.left + S(80)) break;
			CRect btnRect(nRightX - btns[i].Width, nBtnTop, nRightX, nBtnTop + nBtnH);
			int nIdx = (int)m_statusButtons.size();
			bool bHover = (m_nHoverStatus == nIdx);
			FillRoundRect(dc, btnRect, bHover ? m_colors.Hover : m_colors.ButtonBackground, S(10), bHover ? m_colors.Accent : m_colors.Border);
			dc.SetTextColor(m_colors.Text);
			dc.DrawText(btns[i].Label, -1, &btnRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
			m_statusButtons.push_back({ btnRect, btns[i].Cmd, btns[i].Tooltip, false, false });
			nRightX = btnRect.left - nGap;
		}
		CRect frameMeasure(0, 0, 0, 0);
		dc.DrawText(sFrame, -1, &frameMeasure, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
		CRect frameRect(nRightX - frameMeasure.Width() - S(4), textRect.top, nRightX - S(4), textRect.bottom);
		dc.SetTextColor(m_colors.DimText);
		dc.DrawText(sFrame, -1, &frameRect, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		nRightX = frameRect.left - nPadding;
	}
	textRect.right = max(textRect.left, nRightX - S(4));

	// the right part shows the temporary message or the tooltip of the hovered toolbar button
	CString sRight = m_sMessage;
	if (sRight.IsEmpty() && m_nHoverItem >= 0 && m_items[m_nHoverItem].Tooltip != NULL) {
		sRight = CNLS::GetString(m_items[m_nHoverItem].Tooltip);
	}
	if (!sRight.IsEmpty() && textRect.Width() > S(120)) {
		CRect measureRect(0, 0, 0, 0);
		dc.DrawText(sRight, -1, &measureRect, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
		int nRightWidth = min(measureRect.Width(), textRect.Width() / 2);
		CRect rightRect(textRect.right - nRightWidth, textRect.top, textRect.right, textRect.bottom);
		dc.SetTextColor(m_sMessage.IsEmpty() ? m_colors.DimText : m_colors.Accent);
		dc.DrawText(sRight, -1, &rightRect, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
		textRect.right -= nRightWidth + nPadding;
	}

	dc.SetTextColor(m_colors.Text);
	CString sStatus = GetStatusText();
	if (m_pMainDlg->IsCompareMode()) {
		sStatus += CString(_T("     ")) + CNLS::GetString(_T("Comparing: left before, right after editing"));
	}
	dc.DrawText(sStatus, -1, &textRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
	dc.SelectFont(hOldFont);
}

void CWindowChrome::PaintSideButton(CDC& dc, const CRect& rect, LPCTSTR sText, bool bChecked, bool bHover, bool bEnabled) {
	COLORREF background = bChecked ? m_colors.Checked : (bHover && bEnabled) ? m_colors.Hover : m_colors.ButtonBackground;
	COLORREF border = bChecked ? m_colors.Accent : (bHover && bEnabled) ? m_colors.BorderStrong : m_colors.Border;
	FillRoundRect(dc, rect, background, S(12), bEnabled ? border : CLR_INVALID);
	dc.SetTextColor(!bEnabled ? m_colors.DimText : bChecked ? m_colors.Accent : m_colors.Text);
	CRect textRect = rect;
	textRect.DeflateRect(S(5), 0);
	dc.DrawText(sText, -1, &textRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
}

void CWindowChrome::PaintCheckBox(CDC& dc, const CRect& rect, bool bChecked) {
	Gdiplus::Graphics g(dc.m_hDC);
	g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
	float scale = (float)max(1.0, HelpersGUI::ScreenScaling);
	UIGraphics::DrawToggleSwitch(g, rect, bChecked, false, true, scale,
		m_colors.Accent, m_colors.AccentText, m_colors.ButtonBackground, m_colors.BorderStrong, m_colors.DimText);
}

void CWindowChrome::PaintCollapsedSidePanel(CDC& dc) {
	const CRect& rect = m_sidePanelRect;
	m_sideHits.clear();
	m_sideScrollTrackRect = m_sideScrollThumbRect = CRect(0, 0, 0, 0);
	m_hitOrigin = rect.TopLeft();
	dc.FillSolidRect(&rect, m_colors.PanelBackground);
	dc.FillSolidRect(rect.left, rect.top, max(1, S(1)), rect.Height(), m_colors.Border);

	// the tabs and shortcuts to frequently used functions, they stay when the panel is closed
	struct { wchar_t Glyph; LPCTSTR Text; ESideHitType Type; int Value; LPCTSTR Tooltip; } buttons[] = {
		{ 0xE76B, _T("<"), SH_Expand, 0, _T("Expand the side panel") },
		{ 0xE946, _T("i"), SH_Tab, TAB_INFO, _T("Information") },
		{ 0xE8EC, _T("M"), SH_Button, IDM_SHOW_METADATA, _T("Metadata...") },
		{ 0xE70F, _T("E"), SH_Tab, TAB_EDIT, _T("Edit image (brightness, contrast, colors)") },
		{ 0xE76D, _T("D"), SH_Tab, TAB_DRAW, _T("Draw and write on the image") },
		{ 0, NULL, SH_Button, 0, NULL },
		{ 0xE7A7, _T("U"), SH_Button, IDM_UNDO, _T("Undo") },
		{ 0xE7AD, _T("R"), SH_Button, IDM_ROTATE_90, _T("Rotate +90") },
		{ 0xE7A8, _T("C"), SH_Button, IDM_TOGGLE_CROP_TOOL, _T("Crop tool") },
		{ 0xE8D2, _T("T"), SH_Button, IDM_OCR_COPY_TEXT, _T("Copy text from image") },
		{ 0xE722, _T("S"), SH_Button, IDM_SCREENSHOT, _T("Take screenshot") },
		{ 0xE72D, _T("H"), SH_Button, IDM_SHARE, _T("Share...") },
		{ 0xE74D, _T("X"), SH_Button, IDM_MOVE_TO_RECYCLE_BIN_CONFIRM, _T("Move to recycle bin") },
	};
	int nSize = rect.Width() - S(6);
	int nY = S(6);
	for (int i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++) {
		if (buttons[i].Glyph == 0) {
			DrawHorizontalLine(dc, rect.left + S(6), rect.right - S(6), rect.top + nY + S(3), m_colors.Border);
			nY += S(8);
			continue;
		}
		if (rect.top + nY + nSize > rect.bottom) break;
		CRect buttonRect(S(3), nY, S(3) + nSize, nY + nSize);
		AddSideHit(buttons[i].Type, buttons[i].Value, buttonRect, buttons[i].Tooltip);
		buttonRect.OffsetRect(rect.TopLeft());
		bool bHover = m_nHoverSide == (int)m_sideHits.size() - 1;
		if (bHover) {
			FillRoundRect(dc, buttonRect, m_colors.Hover, S(12));
		}
		dc.SetTextColor(m_colors.Text);
		HFONT hOldFont = dc.SelectFont(m_bHasIconFont ? m_hIconFont : m_hFont);
		wchar_t glyph[2] = { buttons[i].Glyph, 0 };
		dc.DrawText(m_bHasIconFont ? glyph : buttons[i].Text, -1, &buttonRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		dc.SelectFont(hOldFont);
		nY += nSize + S(4);
	}
}

void CWindowChrome::PaintSidePanel(CDC& dc) {
	const CRect& rect = m_sidePanelRect;
	m_sideHits.clear();
	m_sideScrollTrackRect = m_sideScrollThumbRect = CRect(0, 0, 0, 0);
	dc.FillSolidRect(&rect, m_colors.PanelBackground);
	// Left divider / interactive splitter highlight
	bool bSplitterActive = m_bHoverSplitter || m_eDragMode == DRAG_SPLITTER;
	dc.FillSolidRect(rect.left, rect.top, bSplitterActive ? max(2, S(2)) : max(1, S(1)), rect.Height(),
		bSplitterActive ? m_colors.Accent : m_colors.Border);

	// Header with segmented pill tab bar and collapse button (fixed, does not scroll)
	int nHeader = S(SIDE_HEADER_HEIGHT);
	m_hitOrigin = rect.TopLeft();
	HFONT hOldFont = dc.SelectFont(m_hSmallFont);

	int nCollapseSize = S(28);
	int nCollapseY = (nHeader - nCollapseSize) / 2;
	CRect collapseLocal(rect.Width() - nCollapseSize - S(8), nCollapseY, rect.Width() - S(8), nCollapseY + nCollapseSize);

	// Segmented pill track spanning left margin to collapse button
	int nSegPad = S(10);
	int nSegH = S(28);
	int nSegY = (nHeader - nSegH) / 2;
	CRect segLocal(nSegPad, nSegY, max(nSegPad + S(60), collapseLocal.left - S(8)), nSegY + nSegH);
	CRect segDraw = segLocal;
	segDraw.OffsetRect(rect.TopLeft());
	FillRoundRect(dc, segDraw, m_colors.Background, S(14), m_colors.Border);

	LPCTSTR tabs[3] = { _T("Information"), _T("Edit"), _T("Draw") };
	int nInnerSegLeft = segLocal.left + S(2);
	int nInnerSegW = max(3, segLocal.Width() - S(4));
	int nTabW = nInnerSegW / 3;
	for (int nTab = 0; nTab < 3; nTab++) {
		int nTabL = nInnerSegLeft + nTab * nTabW;
		int nTabR = (nTab == 2) ? (segLocal.right - S(2)) : (nTabL + nTabW);
		CRect tabLocal(nTabL, segLocal.top + S(2), nTabR, segLocal.bottom - S(2));
		AddSideHit(SH_Tab, nTab, tabLocal, NULL);
		bool bHover = m_nHoverSide == (int)m_sideHits.size() - 1;
		bool bActive = (nTab == m_eSideTab);
		CRect tabDraw = tabLocal;
		tabDraw.OffsetRect(rect.TopLeft());
		if (bActive) {
			FillRoundRect(dc, tabDraw, m_colors.ButtonBackground, S(10), m_colors.BorderStrong);
		} else if (bHover) {
			FillRoundRect(dc, tabDraw, m_colors.Hover, S(10));
		}
		dc.SelectFont(bActive ? m_hSmallFont : m_hFont);
		dc.SetTextColor(bActive ? m_colors.Text : bHover ? m_colors.Text : m_colors.DimText);
		dc.DrawText(CNLS::GetString(tabs[nTab]), -1, &tabDraw, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
		if (bActive) {
			int nIndW = min(S(18), max(S(8), tabDraw.Width() - S(16)));
			int nIndH = max(2, S(2));
			dc.FillSolidRect(tabDraw.CenterPoint().x - nIndW / 2, tabDraw.bottom - nIndH, nIndW, nIndH, m_colors.Accent);
		}
	}

	AddSideHit(SH_Collapse, 0, collapseLocal, _T("Collapse the side panel"));
	bool bCollapseHover = m_nHoverSide == (int)m_sideHits.size() - 1;
	CRect collapseRect = collapseLocal;
	collapseRect.OffsetRect(rect.TopLeft());
	if (bCollapseHover) {
		FillRoundRect(dc, collapseRect, m_colors.Hover, S(12));
	}
	dc.SetTextColor(bCollapseHover ? m_colors.Text : m_colors.DimText);
	dc.SelectFont(m_bHasIconFont ? m_hSmallIconFont : m_hFont);
	wchar_t collapseGlyph[2] = { 0xE76C, 0 };
	dc.DrawText(m_bHasIconFont ? collapseGlyph : _T(">"), -1, &collapseRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
	dc.SelectFont(hOldFont);
	DrawHorizontalLine(dc, rect.left + S(1), rect.right, rect.top + nHeader - 1, m_colors.Border);

	// Content below the header, shifted by the scroll position
	int nVisibleHeight = rect.Height() - nHeader;
	int nMaxScroll = max(0, m_nSideContentHeight - nVisibleHeight);
	m_nSideScroll = min(m_nSideScroll, nMaxScroll);

	CPoint oldOrigin;
	dc.GetViewportOrg(&oldOrigin);
	dc.SetViewportOrg(oldOrigin.x + rect.left, oldOrigin.y + rect.top + nHeader - m_nSideScroll);
	m_hitOrigin = CPoint(rect.left, rect.top + nHeader - m_nSideScroll);
	HRGN hClip = ::CreateRectRgn(0, 0, rect.Width(), nVisibleHeight);
	::OffsetRgn(hClip, oldOrigin.x + rect.left, oldOrigin.y + rect.top + nHeader);
	::SelectClipRgn(dc, hClip);
	m_nSideContentHeight = (m_eSideTab == TAB_INFO) ? PaintInfoTab(dc, rect.Width(), S(10)) :
		(m_eSideTab == TAB_EDIT) ? PaintEditTab(dc, rect.Width(), S(10)) : PaintDrawTab(dc, rect.Width(), S(10));
	::SelectClipRgn(dc, NULL);
	::DeleteObject(hClip);
	dc.SetViewportOrg(oldOrigin);

	// Interactive Fluent scrollbar (widens on hover / drag)
	if (m_nSideContentHeight > nVisibleHeight && nVisibleHeight > S(32)) {
		bool bActive = m_bHoverScrollbar || m_eDragMode == DRAG_SCROLLBAR;
		int nBarWidth = bActive ? S(7) : S(4);
		int nMarginV = S(4);
		int nTrackTop = rect.top + nHeader + nMarginV;
		int nTrackBottom = rect.bottom - nMarginV;
		int nTrackHeight = max(1, nTrackBottom - nTrackTop);
		int nBarHeight = max(S(28), (int)((__int64)nTrackHeight * nVisibleHeight / m_nSideContentHeight));
		int nBarTop = nTrackTop + (int)((__int64)(nTrackHeight - nBarHeight) * m_nSideScroll / max(1, m_nSideContentHeight - nVisibleHeight));
		m_sideScrollTrackRect = CRect(rect.right - S(10), nTrackTop, rect.right - S(2), nTrackBottom);
		m_sideScrollThumbRect = CRect(rect.right - nBarWidth - S(3), nBarTop, rect.right - S(3), nBarTop + nBarHeight);
		COLORREF thumbColor = (m_eDragMode == DRAG_SCROLLBAR) ? m_colors.Accent : bActive ? m_colors.BorderStrong : m_colors.Border;
		FillRoundRect(dc, m_sideScrollThumbRect, thumbColor, nBarWidth);
	}
}

int CWindowChrome::PaintInfoTab(CDC& dc, int nWidth, int nY) {
	int nPad = S(SIDE_PADDING);
	int nGap = S(6);
	int nInnerWidth = nWidth - 2 * nPad;
	m_sLocationURL.Empty();

	HFONT hOldFont = dc.SelectFont(m_hFont);
	CJPEGImage* pImage = m_pMainDlg->GetCurrentImage();
	if (pImage == NULL || m_pMainDlg->GetEXIFDisplayCtl() == NULL) {
		dc.SetTextColor(m_colors.DimText);
		CRect textRect(nPad, nY, nPad + nInnerWidth, nY + S(40));
		dc.DrawText(CNLS::GetString(_T("No image loaded!")), -1, &textRect, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
		dc.SelectFont(hOldFont);
		return textRect.bottom + nPad;
	}

	// summary or all metadata of the file
	{
		int nButtonHeight = S(SIDE_BUTTON_HEIGHT);
		int nHalf = (nInnerWidth - S(6)) / 2;
		LPCTSTR views[2] = { _T("Summary"), _T("Metadata") };
		for (int i = 0; i < 2; i++) {
			CRect buttonRect(nPad + i * (nHalf + S(6)), nY, nPad + i * (nHalf + S(6)) + nHalf, nY + nButtonHeight);
			AddSideHit(SH_InfoView, i, buttonRect, i == 1 ? _T("All metadata of the file, editable values can be changed") : NULL);
			bool bHover = m_nHoverSide == (int)m_sideHits.size() - 1;
			PaintSideButton(dc, buttonRect, CNLS::GetString(views[i]), (i == 1) == m_bInfoMetadata, bHover, true);
		}
		nY += nButtonHeight + S(10);
	}
	if (m_bInfoMetadata) {
		int nHeight = PaintMetadata(dc, nWidth, nY);
		dc.SelectFont(hOldFont);
		return nHeight;
	}

	CEXIFDisplayCtl* pEXIFCtl = m_pMainDlg->GetEXIFDisplayCtl();
	pEXIFCtl->FillEXIFDataDisplay();
	CEXIFDisplay* pEXIF = pEXIFCtl->GetEXIFDisplay();

	// file name (word wrapped) and index in folder
	LPCTSTR sTitle = (pEXIF->GetTitle() != NULL && pEXIF->GetTitle()[0] != 0) ? pEXIF->GetTitle() : pEXIF->GetPrefix();
	if (sTitle != NULL) {
		dc.SelectFont(m_hBoldFont);
		dc.SetTextColor(m_colors.Text);
		CRect titleRect(nPad, nY, nPad + nInnerWidth, nY);
		dc.DrawText(sTitle, -1, &titleRect, DT_CALCRECT | DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
		titleRect.right = nPad + nInnerWidth;
		dc.DrawText(sTitle, -1, &titleRect, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
		nY = titleRect.bottom + S(2);
		dc.SelectFont(m_hFont);
	}
	if (pEXIF->GetPrefix() != NULL && pEXIF->GetPrefix()[0] != 0 && sTitle != pEXIF->GetPrefix()) {
		dc.SetTextColor(m_colors.DimText);
		CRect prefixRect(nPad, nY, nPad + nInnerWidth, nY + S(18));
		dc.DrawText(pEXIF->GetPrefix(), -1, &prefixRect, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
		nY = prefixRect.bottom;
	}
	// star rating, the stars can be clicked
	int nRating = m_pMainDlg->GetRatingNoWait();
	if (nRating >= 0) {
		nY += S(4);
		int nStar = S(20);
		HFONT hStarFont = m_bHasIconFont ? m_hIconFont : m_hFont;
		HFONT hPrevFont = dc.SelectFont(hStarFont);
		for (int i = 1; i <= 5; i++) {
			CRect starRect(nPad + (i - 1) * (nStar + S(2)), nY, nPad + (i - 1) * (nStar + S(2)) + nStar, nY + nStar);
			AddSideHit(SH_Rating, i, starRect, _T("Rating (keys 1 to 5, 0 removes it)"));
			bool bHover = m_nHoverSide == (int)m_sideHits.size() - 1;
			bool bFilled = i <= nRating;
			dc.SetTextColor(bFilled ? RGB(255, 196, 0) : bHover ? m_colors.Text : m_colors.DimText);
			wchar_t star[2] = { (wchar_t)(m_bHasIconFont ? (bFilled ? 0xE735 : 0xE734) : (bFilled ? 0x2605 : 0x2606)), 0 };
			dc.DrawText(star, 1, &starRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		}
		dc.SelectFont(hPrevFont);
		nY += nStar;
	}

	// Compact EXIF camera pill chips (Focal length, Aperture, Shutter, ISO)
	CEXIFReader* pExifReader = pImage->GetEXIFReader();
	if (pExifReader != NULL) {
		std::vector<CString> chips;
		if (pExifReader->GetFocalLengthPresent() && pExifReader->GetFocalLength() > 0.0) {
			CString s; s.Format(_T("%.0f mm"), pExifReader->GetFocalLength());
			chips.push_back(s);
		}
		if (pExifReader->GetFNumberPresent() && pExifReader->GetFNumber() > 0.0) {
			CString s; s.Format(_T("f/%.1f"), pExifReader->GetFNumber());
			chips.push_back(s);
		}
		if (pExifReader->GetExposureTimePresent()) {
			const Rational& et = pExifReader->GetExposureTime();
			if (et.Numerator > 0 && et.Denominator > 0) {
				CString s;
				if (et.Numerator < et.Denominator) {
					s.Format(_T("1/%u s"), (unsigned int)((double)et.Denominator / et.Numerator + 0.5));
				} else {
					s.Format(_T("%.1f s"), (double)et.Numerator / et.Denominator);
				}
				chips.push_back(s);
			}
		}
		if (pExifReader->GetISOSpeedPresent()) {
			CString s; s.Format(_T("ISO %d"), pExifReader->GetISOSpeed());
			chips.push_back(s);
		}
		if (!chips.empty()) {
			nY += S(8);
			HFONT hPrevFont = dc.SelectFont(m_hSmallFont);
			int nChipH = S(22);
			int nChipX = nPad;
			for (const CString& sChip : chips) {
				CRect measure(0, 0, 0, 0);
				dc.DrawText(sChip, -1, &measure, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
				int nChipW = measure.Width() + S(14);
				if (nChipX > nPad && nChipX + nChipW > nPad + nInnerWidth) {
					nChipX = nPad;
					nY += nChipH + S(5);
				}
				CRect chipRect(nChipX, nY, min(nPad + nInnerWidth, nChipX + nChipW), nY + nChipH);
				FillRoundRect(dc, chipRect, m_colors.ButtonBackground, nChipH, m_colors.Border);
				dc.SetTextColor(m_colors.Text);
				dc.DrawText(sChip, -1, &chipRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
				nChipX += nChipW + S(5);
			}
			dc.SelectFont(hPrevFont);
			nY += nChipH;
		}
	}

	nY += nGap;
	DrawHorizontalLine(dc, nPad, nPad + nInnerWidth, nY, m_colors.Border);
	nY += nGap + S(2);

	// description / value lines
	int nDescWidth = nInnerWidth * 42 / 100;
	int nValueX = nPad + nDescWidth + nGap;
	int nValueWidth = nPad + nInnerWidth - nValueX;
	CString sLocationURL = pEXIF->GetLocationURL();
	for (const CEXIFDisplay::TextLine& line : pEXIF->GetLines()) {
		bool bIsLink = line.ValueIsURL && !sLocationURL.IsEmpty();
		// the GPS location only wraps between latitude and longitude
		CString sValue = line.ValueIsURL ? KeepTogether(line.Value, _T(" / ")) : CString(line.Value);
		CRect descRect(nPad, nY, nPad + nDescWidth, nY);
		dc.DrawText(line.Desc, -1, &descRect, DT_CALCRECT | DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
		descRect.right = nPad + nDescWidth;
		CRect valueRect(nValueX, nY, nValueX + nValueWidth, nY);
		dc.DrawText(sValue, -1, &valueRect, DT_CALCRECT | DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
		valueRect.right = nValueX + nValueWidth;

		dc.SetTextColor(m_colors.DimText);
		dc.DrawText(line.Desc, -1, &descRect, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
		dc.SetTextColor(bIsLink ? m_colors.Accent : m_colors.Text);
		dc.DrawText(sValue, -1, &valueRect, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
		if (bIsLink) {
			m_sLocationURL = sLocationURL;
			AddSideHit(SH_Location, 0, valueRect, _T("Show the location on the map"));
		}
		nY = max(descRect.bottom, valueRect.bottom) + S(4);
	}

	// histogram
	const CHistogram* pHistogram = pImage->GetProcessedHistogram();
	if (pHistogram != NULL) {
		nY += nGap;
		dc.SelectFont(m_hBoldFont);
		dc.SetTextColor(m_colors.DimText);
		CRect histHeaderRect(nPad, nY, nPad + nInnerWidth, nY + S(20));
		dc.DrawText(CNLS::GetString(_T("Histogram")), -1, &histHeaderRect, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
		dc.SelectFont(m_hFont);
		nY = histHeaderRect.bottom + nGap;
		CRect histRect(nPad, nY, nPad + nInnerWidth, nY + S(HISTOGRAM_HEIGHT));
		PaintHistogram(dc, histRect);
		nY = histRect.bottom + nGap;
	}

	// comment
	if (pEXIF->GetComment() != NULL) {
		nY += nGap;
		dc.SelectFont(m_hBoldFont);
		dc.SetTextColor(m_colors.DimText);
		CRect commentHeaderRect(nPad, nY, nPad + nInnerWidth, nY + S(20));
		dc.DrawText(CNLS::GetString(_T("Comment")), -1, &commentHeaderRect, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
		dc.SelectFont(m_hFont);
		nY = commentHeaderRect.bottom + nGap;
		dc.SetTextColor(m_colors.Text);
		CRect commentRect(nPad, nY, nPad + nInnerWidth, nY);
		dc.DrawText(pEXIF->GetComment(), -1, &commentRect, DT_CALCRECT | DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
		commentRect.right = nPad + nInnerWidth;
		dc.DrawText(pEXIF->GetComment(), -1, &commentRect, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
		nY = commentRect.bottom;
	}

	dc.SelectFont(hOldFont);
	return nY + nPad;
}

int CWindowChrome::PaintMetadata(CDC& dc, int nWidth, int nY) {
	int nPad = S(SIDE_PADDING);
	int nGap = S(6);
	int nInnerWidth = nWidth - 2 * nPad;
	const std::vector<Metadata::CEntry>& entries = m_pMainDlg->GetMetadata();
	dc.SelectFont(m_hFont);
	if (entries.empty()) {
		dc.SetTextColor(m_colors.DimText);
		CRect textRect(nPad, nY, nPad + nInnerWidth, nY + S(60));
		dc.DrawText(CNLS::GetString(_T("Windows can not read metadata from this file.")), -1, &textRect, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
		return textRect.bottom + nPad;
	}

	int nIcon = S(16);
	int nDescWidth = nInnerWidth * 40 / 100;
	int nValueX = nPad + nDescWidth + nGap;
	int nValueWidth = nPad + nInnerWidth - nValueX - nIcon - S(4);
	bool bHasLocation = false, bHasWritable = false;
	int nGroup = -1, nHidden = 0;
	for (int i = 0; i < (int)entries.size(); i++) {
		const Metadata::CEntry& entry = entries[i];
		if (entry.Writable && entry.Present) {
			bHasWritable = true;
			bHasLocation = bHasLocation || entry.Group == Metadata::GROUP_LOCATION;
		}
		// the location in the EXIF block of PNG and WebP files is removed by Lucid Viewer itself
		if (entry.Embedded && entry.Present && entry.Group == Metadata::GROUP_LOCATION) bHasLocation = true;
		// technical fields only if the user chose them, the index stays the index into the entries
		if (!Metadata::IsShown(entry)) {
			nHidden += entry.Present ? 1 : 0;
			continue;
		}
		if (entry.Group != nGroup) {
			nGroup = entry.Group;
			nY += (i > 0) ? S(10) : 0;
			dc.SelectFont(m_hBoldFont);
			dc.SetTextColor(m_colors.DimText);
			CRect headerRect(nPad, nY, nPad + nInnerWidth, nY + S(20));
			dc.DrawText(CNLS::GetString(Metadata::GetGroupName(entry.Group)), -1, &headerRect, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
			dc.SelectFont(m_hFont);
			nY = headerRect.bottom + S(2);
			DrawHorizontalLine(dc, nPad, nPad + nInnerWidth, nY, m_colors.Border);
			nY += S(3);
		}
		LPCTSTR sValue = entry.Present ? (LPCTSTR)entry.Value : CNLS::GetString(_T("(empty)"));
		CRect descRect(nPad + S(4), nY + S(3), nPad + nDescWidth, nY + S(3));
		dc.DrawText(entry.Name, -1, &descRect, DT_CALCRECT | DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
		descRect.right = nPad + nDescWidth;
		CRect valueRect(nValueX, nY + S(3), nValueX + nValueWidth, nY + S(3));
		dc.DrawText(sValue, -1, &valueRect, DT_CALCRECT | DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
		valueRect.right = nValueX + nValueWidth;
		CRect rowRect(nPad, nY, nPad + nInnerWidth, max(descRect.bottom, valueRect.bottom) + S(3));
		AddSideHit(SH_Meta, i, rowRect, entry.Writable ? _T("Click to change the value") : _T("Read only, click to copy the value"));
		bool bHover = m_nHoverSide == (int)m_sideHits.size() - 1;
		if (bHover) {
			FillRoundRect(dc, rowRect, m_colors.Hover, S(4));
		}
		dc.SetTextColor(m_colors.DimText);
		dc.DrawText(entry.Name, -1, &descRect, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
		dc.SetTextColor(entry.Present ? m_colors.Text : m_colors.DimText);
		dc.DrawText(sValue, -1, &valueRect, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
		if (entry.Writable) {
			// pencil for editable values
			CRect iconRect(rowRect.right - nIcon - S(2), rowRect.top + S(3), rowRect.right - S(2), rowRect.top + S(3) + nIcon);
			HFONT hPrevFont = dc.SelectFont(m_bHasIconFont ? m_hSmallIconFont : m_hFont);
			dc.SetTextColor(bHover ? m_colors.Accent : m_colors.DimText);
			wchar_t pencil[2] = { (wchar_t)(m_bHasIconFont ? 0xE70F : 0x270E), 0 };
			dc.DrawText(pencil, 1, &iconRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
			dc.SelectFont(hPrevFont);
		}
		nY = rowRect.bottom + S(1);
	}

	// actions
	if (nHidden > 0) {
		nY += S(8);
		dc.SetTextColor(m_colors.DimText);
		CString sHidden;
		sHidden.Format(CNLS::GetString(_T("%d technical fields are hidden.")), nHidden);
		CRect hiddenRect(nPad, nY, nPad + nInnerWidth, nY);
		dc.DrawText(sHidden, -1, &hiddenRect, DT_CALCRECT | DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
		hiddenRect.right = nPad + nInnerWidth;
		dc.DrawText(sHidden, -1, &hiddenRect, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
		nY = hiddenRect.bottom;
	}
	nY += S(14);
	int nButtonHeight = S(SIDE_BUTTON_HEIGHT);
	struct { LPCTSTR Text; int Command; bool Enabled; LPCTSTR Tooltip; } buttons[] = {
		{ _T("Choose fields..."), IDM_METADATA_CHOOSE_FIELDS, true, _T("Choose which fields are shown, also the technical ones") },
		{ _T("Copy all metadata"), IDM_METADATA_COPY, true, _T("Copies the metadata as text to the clipboard") },
		{ _T("Remove location"), IDM_METADATA_REMOVE_LOCATION, bHasLocation, _T("Removes the GPS location from the file") },
		{ _T("Remove all editable metadata"), IDM_METADATA_REMOVE_ALL, bHasWritable, _T("The orientation is kept") },
	};
	for (int i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++) {
		CRect buttonRect(nPad, nY, nPad + nInnerWidth, nY + nButtonHeight);
		if (buttons[i].Enabled) {
			AddSideHit(SH_Button, buttons[i].Command, buttonRect, buttons[i].Tooltip);
		}
		bool bHover = buttons[i].Enabled && m_nHoverSide == (int)m_sideHits.size() - 1;
		PaintSideButton(dc, buttonRect, CNLS::GetString(buttons[i].Text), false, bHover, buttons[i].Enabled);
		nY += nButtonHeight + S(6);
	}
	dc.SetTextColor(m_colors.DimText);
	CRect noteRect(nPad, nY + S(4), nPad + nInnerWidth, nY + S(4));
	LPCTSTR sNote = CNLS::GetString(_T("Changes are written into the file at once, the image itself is not changed."));
	dc.DrawText(sNote, -1, &noteRect, DT_CALCRECT | DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
	noteRect.right = nPad + nInnerWidth;
	dc.DrawText(sNote, -1, &noteRect, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
	return noteRect.bottom + nPad;
}

int CWindowChrome::PaintEditTab(CDC& dc, int nWidth, int nY) {
	int nPad = S(SIDE_PADDING);
	int nInnerWidth = nWidth - 2 * nPad;
	CJPEGImage* pImage = m_pMainDlg->GetCurrentImage();
	CImageProcessingParams* pParams = m_pMainDlg->GetImageProcessingParams();
	bool bHasImage = pImage != NULL && pParams != NULL;

	HFONT hOldFont = dc.SelectFont(m_hFont);
	if (!bHasImage) {
		dc.SetTextColor(m_colors.DimText);
		CRect textRect(nPad, nY, nPad + nInnerWidth, nY + S(40));
		dc.DrawText(CNLS::GetString(_T("No image loaded!")), -1, &textRect, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
		dc.SelectFont(hOldFont);
		return textRect.bottom + nPad;
	}

	// buttons at the top: Auto, Compare and Reset
	int nButtonHeight = S(SIDE_BUTTON_HEIGHT);
	int nHalf = (nInnerWidth - 2 * S(6)) / 3;
	struct { LPCTSTR Text; int Command; LPCTSTR Tooltip; } topButtons[] = {
		{ _T("Auto"), IDM_AUTO_ENHANCE, _T("Automatic color, contrast and shadow correction") },
		{ _T("Compare"), IDM_COMPARE_BEFORE_AFTER, _T("Compare before and after editing") },
		{ _T("Reset"), IDM_RESET_PROCESSING, _T("Reset all values to the defaults") },
	};
	for (int i = 0; i < 3; i++) {
		CRect buttonRect(nPad + i * (nHalf + S(6)), nY, nPad + i * (nHalf + S(6)) + nHalf, nY + nButtonHeight);
		AddSideHit(SH_Button, topButtons[i].Command, buttonRect, topButtons[i].Tooltip);
		bool bHover = m_nHoverSide == (int)m_sideHits.size() - 1;
		bool bChecked = (topButtons[i].Command == IDM_COMPARE_BEFORE_AFTER && m_pMainDlg->IsCompareMode()) ||
			(topButtons[i].Command == IDM_AUTO_ENHANCE && m_pMainDlg->IsAutoContrast() && m_pMainDlg->IsLDC());
		PaintSideButton(dc, buttonRect, CNLS::GetString(topButtons[i].Text), bChecked, bHover, true);
	}
	nY += nButtonHeight + S(6);

	// Quick tone presets row (Vivid, B&W, Warm, Cool)
	{
		struct { LPCTSTR Text; int Command; } presets[] = {
			{ _T("Vivid"), IDM_PRESET_VIVID },
			{ _T("B&W"), IDM_PRESET_BW },
			{ _T("Warm"), IDM_PRESET_WARM },
			{ _T("Cool"), IDM_PRESET_COOL },
		};
		int nPresetH = S(24);
		int nPresetGap = S(5);
		int nPresetW = (nInnerWidth - 3 * nPresetGap) / 4;
		HFONT hPrevFont = dc.SelectFont(m_hSmallFont);
		for (int i = 0; i < 4; i++) {
			int nX = nPad + i * (nPresetW + nPresetGap);
			int nR = (i == 3) ? (nPad + nInnerWidth) : (nX + nPresetW);
			CRect presetRect(nX, nY, nR, nY + nPresetH);
			AddSideHit(SH_Button, presets[i].Command, presetRect, NULL);
			bool bHover = m_nHoverSide == (int)m_sideHits.size() - 1;
			PaintSideButton(dc, presetRect, CNLS::GetString(presets[i].Text), false, bHover, true);
		}
		dc.SelectFont(hPrevFont);
		nY += nPresetH + S(10);
	}

	int nGroup = -1;
	LPCTSTR groupTitles[] = { _T("Tone and color"), _T("Local density correction"), _T("Automatic correction") };
	int nTrackHeight = S(18);
	float fScale = (float)max(1.0, HelpersGUI::ScreenScaling);

	for (int nSlider = 0; nSlider < (int)m_sliders.size(); nSlider++) {
		const CSideSlider& slider = m_sliders[nSlider];
		if (slider.Group != nGroup) {
			// group header; groups 1 and 2 have a Fluent toggle switch on the right
			nGroup = slider.Group;
			nY += (nGroup > 0) ? S(8) : S(2);
			if (nGroup > 0) {
				DrawHorizontalLine(dc, nPad, nPad + nInnerWidth, nY - S(4), m_colors.Border);
				nY += S(4);
			}
			int nRowH = S(22);
			CRect rowHitRect(nPad, nY, nPad + nInnerWidth, nY + nRowH);
			bool bGroupHover = false;
			if (nGroup > 0) {
				AddSideHit(SH_GroupCheck, nGroup, rowHitRect, _T("Switch this correction on or off"));
				bGroupHover = (m_nHoverSide == (int)m_sideHits.size() - 1);
			}
			int nSwitchW = S(32), nSwitchH = S(16);
			int nTitleRight = (nGroup > 0) ? (nPad + nInnerWidth - nSwitchW - S(8)) : (nPad + nInnerWidth);
			dc.SelectFont(m_hBoldFont);
			dc.SetTextColor((nGroup == 0 || IsSliderGroupEnabled(nGroup)) ? m_colors.Text : m_colors.DimText);
			CRect titleRect(nPad, nY, nTitleRight, nY + nRowH);
			dc.DrawText(CNLS::GetString(groupTitles[nGroup]), -1, &titleRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
			dc.SelectFont(m_hFont);
			if (nGroup > 0) {
				int nSwitchY = nY + (nRowH - nSwitchH) / 2;
				CRect switchRect(nPad + nInnerWidth - nSwitchW, nSwitchY, nPad + nInnerWidth, nSwitchY + nSwitchH);
				Gdiplus::Graphics g(dc.m_hDC);
				g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
				UIGraphics::DrawToggleSwitch(g, switchRect, IsSliderGroupEnabled(nGroup), bGroupHover, true, fScale,
					m_colors.Accent, m_colors.AccentText, m_colors.ButtonBackground, m_colors.BorderStrong, m_colors.DimText);
			}
			nY += nRowH + S(4);
		}

		bool bEnabled = IsSliderGroupEnabled(slider.Group);
		double dValue = pParams->*slider.Value;
		double dDefault = GetSliderDefault(slider);
		bool bModified = fabs(dValue - dDefault) > 0.005;

		// Label and numeric value (modified values become a clickable single-slider reset pill)
		TCHAR buff[16];
		double dShown = (slider.Inverted && !slider.Logarithmic) ? -dValue : dValue;
		_stprintf_s(buff, 16, _T("%.2f"), fabs(dShown) < 0.005 ? 0.0 : dShown); // no "-0.00"

		int nLabelH = S(18);
		HFONT hValFont = dc.SelectFont(m_hSmallFont);
		CRect valMeasure(0, 0, 0, 0);
		dc.DrawText(buff, -1, &valMeasure, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
		int nValW = valMeasure.Width() + S(12);
		CRect valRect(nPad + nInnerWidth - nValW, nY, nPad + nInnerWidth, nY + nLabelH);
		bool bValHover = false;
		if (bEnabled && bModified) {
			AddSideHit(SH_SliderReset, nSlider, valRect, _T("Click to reset"));
			bValHover = (m_nHoverSide == (int)m_sideHits.size() - 1);
			Gdiplus::Graphics g(dc.m_hDC);
			g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
			UIGraphics::FillRoundRect(g, valRect, bValHover ? m_colors.Hover : m_colors.Checked, (float)S(4),
				bValHover ? m_colors.Accent : CLR_INVALID, 1.0f);
		}
		dc.SetTextColor(bModified && bEnabled ? m_colors.Accent : m_colors.DimText);
		dc.DrawText(buff, -1, &valRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		dc.SelectFont(hValFont);

		dc.SetTextColor(bEnabled ? m_colors.Text : m_colors.DimText);
		CRect labelRect(nPad, nY, max(nPad, valRect.left - S(4)), nY + nLabelH);
		dc.DrawText(CNLS::GetString(slider.Name), -1, &labelRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
		nY += nLabelH + S(1);

		// Fluent pill slider track with default tick and anti-aliased dual-ring thumb
		CRect hitRect(nPad, nY, nPad + nInnerWidth, nY + nTrackHeight);
		AddSideHit(SH_Slider, nSlider, hitRect, _T("Drag to change, double click to reset"));
		bool bSliderHover = (m_nHoverSide == (int)m_sideHits.size() - 1);
		bool bSliderDragging = (m_eDragMode == DRAG_SLIDER && m_nDragSlider == nSlider);
		int nMargin = S(8);
		int nTrackLeft = hitRect.left + nMargin, nTrackRight = hitRect.right - nMargin;
		int nTrackY = hitRect.top + nTrackHeight / 2;
		int nDefaultX = nTrackLeft + (int)(SliderToPosition(slider, dDefault) * (nTrackRight - nTrackLeft) + 0.5);
		int nKnobX = nTrackLeft + (int)(SliderToPosition(slider, dValue) * (nTrackRight - nTrackLeft) + 0.5);
		{
			Gdiplus::Graphics g(dc.m_hDC);
			g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
			UIGraphics::DrawPillSlider(g, nTrackLeft, nTrackRight, nTrackY, nDefaultX, nKnobX, fScale,
				m_colors.Border, m_colors.Accent, m_colors.DimText,
				m_colors.ButtonBackground, bSliderDragging ? m_colors.Text : m_colors.Accent,
				bEnabled, bSliderHover, bSliderDragging);
		}
		nY += nTrackHeight + S(6);
	}

	// crop and straighten
	nY += S(4);
	dc.SelectFont(m_hBoldFont);
	dc.SetTextColor(m_colors.DimText);
	CRect cropTitleRect(nPad, nY, nPad + nInnerWidth, nY + S(18));
	dc.DrawText(CNLS::GetString(_T("Crop and straighten")), -1, &cropTitleRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
	dc.SelectFont(m_hFont);
	nY += S(24);
	{
		CRect toolRect(nPad, nY, nPad + nInnerWidth, nY + nButtonHeight);
		AddSideHit(SH_Button, IDM_TOGGLE_CROP_TOOL, toolRect, _T("While on, dragging on the image selects the crop area (otherwise Ctrl + drag)"));
		bool bHover = m_nHoverSide == (int)m_sideHits.size() - 1;
		PaintSideButton(dc, toolRect, CNLS::GetString(_T("Crop tool")), m_pMainDlg->IsCropTool(), bHover, true);
		nY += nButtonHeight + S(6);
		struct { LPCTSTR Text; int Command; } ratios[] = {
			{ _T("Free"), IDM_CROPMODE_FREE }, { _T("1:1"), IDM_CROPMODE_1_1 }, { _T("4:3"), IDM_CROPMODE_4_3 },
			{ _T("3:2"), IDM_CROPMODE_3_2 }, { _T("16:9"), IDM_CROPMODE_16_9 }, { _T("Image"), IDM_CROPMODE_IMAGE },
		};
		int nRatioWidth = (nInnerWidth - 2 * S(6)) / 3;
		for (int i = 0; i < 6; i++) {
			int nX = nPad + (i % 3) * (nRatioWidth + S(6));
			CRect ratioRect(nX, nY, nX + nRatioWidth, nY + nButtonHeight);
			AddSideHit(SH_Button, ratios[i].Command, ratioRect, _T("Aspect ratio of the crop area"));
			bool bRatioHover = m_nHoverSide == (int)m_sideHits.size() - 1;
			PaintSideButton(dc, ratioRect, CNLS::GetString(ratios[i].Text), m_pMainDlg->GetCropModeCommand() == ratios[i].Command, bRatioHover, true);
			if (i % 3 == 2) nY += nButtonHeight + S(6);
		}
		int nHalfWidth = (nInnerWidth - S(6)) / 2;
		CRect rotateRect(nPad, nY, nPad + nHalfWidth, nY + nButtonHeight);
		AddSideHit(SH_Button, IDM_ROTATE, rotateRect, _T("Rotate by any angle to straighten the horizon"));
		bool bRotateHover = m_nHoverSide == (int)m_sideHits.size() - 1;
		PaintSideButton(dc, rotateRect, CNLS::GetString(_T("Straighten...")), false, bRotateHover, true);
		CRect perspectiveRect(nPad + nHalfWidth + S(6), nY, nPad + nInnerWidth, nY + nButtonHeight);
		AddSideHit(SH_Button, IDM_PERSPECTIVE, perspectiveRect, _T("Correct converging lines of buildings"));
		bool bPerspectiveHover = m_nHoverSide == (int)m_sideHits.size() - 1;
		PaintSideButton(dc, perspectiveRect, CNLS::GetString(_T("Perspective...")), false, bPerspectiveHover, true);
		nY += nButtonHeight + S(10);
	}

	// further actions
	nY += S(6);
	DrawHorizontalLine(dc, nPad, nPad + nInnerWidth, nY, m_colors.Border);
	nY += S(10);
	bool bCanUseParamDB = !pImage->IsClipboardImage() && !m_pMainDlg->IsKeepParams() && !m_pMainDlg->IsInMovieMode();
	struct { LPCTSTR Text; int Command; bool Enabled; LPCTSTR Tooltip; } buttons[] = {
		{ _T("Resize image..."), IDM_CHANGESIZE, true, _T("Change the size in pixels or percent, save afterwards") },
		{ _T("Copy text from image"), IDM_OCR_COPY_TEXT, true, _T("Marks the text in the image, drag over it to copy it") },
		{ _T("Unsharp mask..."), IDM_UNSHARP_MASK, true, _T("Sharpen with radius, amount and threshold") },
		{ _T("Save these values for this image"), IDM_SAVE_PARAM_DB, bCanUseParamDB, _T("Lucid Viewer shows this image with these values the next time (parameter DB)") },
		{ _T("Forget the values of this image"), IDM_CLEAR_PARAM_DB, bCanUseParamDB && pImage->IsInParamDB(), _T("Removes this image from the parameter DB") },
		{ _T("Save processed image..."), IDM_SAVE, true, NULL },
	};
	for (int i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++) {
		CRect buttonRect(nPad, nY, nPad + nInnerWidth, nY + nButtonHeight);
		if (buttons[i].Enabled) {
			AddSideHit(SH_Button, buttons[i].Command, buttonRect, buttons[i].Tooltip);
		}
		bool bHover = buttons[i].Enabled && m_nHoverSide == (int)m_sideHits.size() - 1;
		PaintSideButton(dc, buttonRect, CNLS::GetString(buttons[i].Text), false, bHover, buttons[i].Enabled);
		nY += nButtonHeight + S(6);
	}

	dc.SelectFont(hOldFont);
	return nY + nPad;
}

int CWindowChrome::PaintDrawTab(CDC& dc, int nWidth, int nY) {
	int nPad = S(SIDE_PADDING);
	int nInnerWidth = nWidth - 2 * nPad;
	int nButtonHeight = S(SIDE_BUTTON_HEIGHT);
	CAnnotations* pAnnotations = m_pMainDlg->GetAnnotations();
	bool bHasImage = m_pMainDlg->GetCurrentImage() != NULL;
	HFONT hOldFont = dc.SelectFont(m_hFont);

	auto SectionTitle = [&](LPCTSTR sTitle) {
		dc.SelectFont(m_hBoldFont);
		dc.SetTextColor(m_colors.DimText);
		CRect titleRect(nPad, nY, nPad + nInnerWidth, nY + S(18));
		dc.DrawText(CNLS::GetString(sTitle), -1, &titleRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		dc.SelectFont(m_hFont);
		nY += S(24);
	};

	// Drawing & shape tools (3 per row)
	SectionTitle(_T("Shapes & drawing"));
	struct CToolEntry { LPCTSTR Text; CAnnotations::ETool Tool; LPCTSTR Tooltip; };
	const CToolEntry drawTools[] = {
		{ _T("Pen"), CAnnotations::TOOL_PEN, _T("Draw freehand") },
		{ _T("Highlighter"), CAnnotations::TOOL_HIGHLIGHTER, _T("Mark with a transparent wide pen") },
		{ _T("Line"), CAnnotations::TOOL_LINE, _T("Draw a straight line (Shift: 45\x00B0)") },
		{ _T("Arrow"), CAnnotations::TOOL_ARROW, _T("Draw an arrow (Shift: 45\x00B0)") },
		{ _T("Rectangle"), CAnnotations::TOOL_RECTANGLE, _T("Draw a rectangle (Shift: square)") },
		{ _T("Ellipse"), CAnnotations::TOOL_ELLIPSE, _T("Draw an ellipse or circle (Shift: circle)") },
		{ _T("Filled rect"), CAnnotations::TOOL_FILLED_RECT, _T("Draw a filled rectangle (Shift: square)") },
		{ _T("Text"), CAnnotations::TOOL_TEXT, _T("Click on the image to write a text") },
		{ _T("Step (1,2,3)"), CAnnotations::TOOL_STEP, _T("Click on the image to place numbered step markers (1, 2, 3...)") },
	};
	int nColumnWidth = (nInnerWidth - 2 * S(6)) / 3;
	auto PaintToolGrid = [&](const CToolEntry* pList, int nCount) {
		for (int i = 0; i < nCount; i++) {
			int nX = nPad + (i % 3) * (nColumnWidth + S(6));
			CRect buttonRect(nX, nY, nX + nColumnWidth, nY + nButtonHeight);
			AddSideHit(SH_Tool, pList[i].Tool, buttonRect, pList[i].Tooltip);
			bool bHover = m_nHoverSide == (int)m_sideHits.size() - 1;
			PaintSideButton(dc, buttonRect, CNLS::GetString(pList[i].Text), pAnnotations->GetTool() == pList[i].Tool, bHover, true);
			if (i % 3 == 2) nY += nButtonHeight + S(6);
		}
		if (nCount % 3 != 0) nY += nButtonHeight + S(6);
	};
	PaintToolGrid(drawTools, (int)(sizeof(drawTools) / sizeof(drawTools[0])));

	// Privacy & selection tools
	nY += S(4);
	SectionTitle(_T("Privacy & select"));
	const CToolEntry privacyTools[] = {
		{ _T("Pixelate"), CAnnotations::TOOL_PIXELATE, _T("Hides an area (faces, names, numbers) with large blocks, drag a rectangle") },
		{ _T("Blur"), CAnnotations::TOOL_BLUR, _T("Hides an area with a smooth Gaussian blur, drag a rectangle") },
		{ _T("Remove color"), CAnnotations::TOOL_REMOVE_COLOR, _T("Click on a color to make the connected area transparent, the width sets the tolerance") },
		{ _T("Select / move"), CAnnotations::TOOL_SELECT, _T("Click a drawing or the signature: drag to move it, drag a corner to resize it, Del removes it") },
		{ _T("Off"), CAnnotations::TOOL_NONE, _T("No tool, the mouse pans and selects again") },
	};
	PaintToolGrid(privacyTools, (int)(sizeof(privacyTools) / sizeof(privacyTools[0])));
	{
		dc.SetTextColor(m_colors.DimText);
		CRect tipRect(nPad, nY, nPad + nInnerWidth, nY);
		LPCTSTR sTip = CNLS::GetString(_T("Hold Shift for circle, square, or 45\x00B0 line."));
		dc.DrawText(sTip, -1, &tipRect, DT_CALCRECT | DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
		tipRect.right = nPad + nInnerWidth;
		dc.DrawText(sTip, -1, &tipRect, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
		nY = tipRect.bottom + S(10);
	}

	// colors
	SectionTitle(_T("Color"));
	const COLORREF colors[] = { RGB(230, 40, 40), RGB(255, 140, 0), RGB(255, 214, 0), RGB(40, 180, 70),
		RGB(30, 120, 230), RGB(150, 70, 200), RGB(0, 0, 0), RGB(255, 255, 255) };
	int nSwatch = (nInnerWidth - 7 * S(6)) / 8;
	for (int i = 0; i < 8; i++) {
		int nX = nPad + i * (nSwatch + S(6));
		CRect swatchRect(nX, nY, nX + nSwatch, nY + nSwatch);
		AddSideHit(SH_Color, (int)colors[i], swatchRect, NULL);
		if (pAnnotations->GetColor() == colors[i]) {
			FillRoundRect(dc, CRect(swatchRect.left - S(3), swatchRect.top - S(3), swatchRect.right + S(3), swatchRect.bottom + S(3)), m_colors.Accent, S(8));
		}
		FillRoundRect(dc, swatchRect, colors[i], S(6), m_colors.Border);
	}
	nY += nSwatch + S(14);

	// line width
	SectionTitle(_T("Width"));
	const int widths[] = { 2, 4, 8, 16 };
	int nWidthButton = (nInnerWidth - 3 * S(6)) / 4;
	for (int i = 0; i < 4; i++) {
		int nX = nPad + i * (nWidthButton + S(6));
		CRect buttonRect(nX, nY, nX + nWidthButton, nY + nButtonHeight);
		AddSideHit(SH_Width, widths[i], buttonRect, NULL);
		bool bHover = m_nHoverSide == (int)m_sideHits.size() - 1;
		PaintSideButton(dc, buttonRect, _T(""), pAnnotations->GetWidth() == widths[i], bHover, true);
		int nLine = max(2, S(widths[i]) / 2);
		CRect barRect(buttonRect.left + S(10), buttonRect.CenterPoint().y - nLine / 2, buttonRect.right - S(10), buttonRect.CenterPoint().y - nLine / 2 + nLine);
		FillRoundRect(dc, barRect, m_colors.Text, nLine);
	}
	nY += nButtonHeight + S(12);
	DrawHorizontalLine(dc, nPad, nPad + nInnerWidth, nY, m_colors.Border);
	nY += S(12);

	// actions
	bool bHasDrawing = !pAnnotations->IsEmpty();
	struct { LPCTSTR Text; int Command; bool Enabled; LPCTSTR Tooltip; } buttons[] = {
		{ _T("Undo"), IDM_UNDO, m_pMainDlg->CanUndo(), _T("Undo the last operation (Ctrl+Z)") },
		{ _T("Remove all drawings"), IDM_ANNOTATION_CLEAR, bHasDrawing, NULL },
		{ _T("Save pen strokes as signature"), IDM_SIGNATURE_SAVE, bHasDrawing, _T("Write your signature with the pen first") },
		{ _T("Insert signature"), IDM_SIGNATURE_INSERT, bHasImage, _T("Inserts the saved signature, without a saved signature it can be drawn first") },
		{ _T("Draw a new signature..."), IDM_SIGNATURE_DRAW, true, NULL },
		{ _T("Draw into the image"), IDM_ANNOTATION_APPLY, bHasDrawing, _T("Saving the image does this too") },
		{ _T("Remove background"), IDM_REMOVE_BACKGROUND, bHasImage, _T("Makes the background transparent with an AI model (176 MB download on first use)") },
		{ _T("Save as transparent PNG..."), IDM_SAVE_TRANSPARENT, m_pMainDlg->HasTransparency(), _T("Saves the image with the removed colors as transparent PNG") },
		{ _T("Restore removed colors"), IDM_UNDO_TRANSPARENCY, m_pMainDlg->HasTransparency(), NULL },
		{ _T("Save processed image..."), IDM_SAVE, bHasImage, NULL },
	};
	for (int i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++) {
		CRect buttonRect(nPad, nY, nPad + nInnerWidth, nY + nButtonHeight);
		if (buttons[i].Enabled) {
			AddSideHit(SH_Button, buttons[i].Command, buttonRect, buttons[i].Tooltip);
		}
		bool bHover = buttons[i].Enabled && m_nHoverSide == (int)m_sideHits.size() - 1;
		PaintSideButton(dc, buttonRect, CNLS::GetString(buttons[i].Text), false, bHover, buttons[i].Enabled);
		nY += nButtonHeight + S(6);
	}

	dc.SelectFont(hOldFont);
	return nY + nPad;
}

void CWindowChrome::PaintHistogram(CDC& dc, const CRect& rect) {
	const CHistogram* pHistogram = m_pMainDlg->GetCurrentImage()->GetProcessedHistogram();
	Gdiplus::Graphics g(dc.m_hDC);
	g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
	float fScale = (float)max(1.0, HelpersGUI::ScreenScaling);
	if (pHistogram == NULL) {
		UIGraphics::FillRoundRect(g, rect, m_colors.Background, 6.0f * fScale, m_colors.Border, 1.0f);
		return;
	}
	UIGraphics::DrawSmoothHistogram(g, rect,
		pHistogram->GetChannelGrey(), pHistogram->GetChannelR(), pHistogram->GetChannelG(), pHistogram->GetChannelB(),
		DarkUI::IsDark(), m_colors.Background, m_colors.Border, fScale);
}
