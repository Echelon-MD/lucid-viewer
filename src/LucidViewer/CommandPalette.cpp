#include "StdAfx.h"
#include "CommandPalette.h"
#include "resource.h"
#include "KeyMap.h"
#include "NLS.h"
#include "DarkUI.h"
#include "HelpersGUI.h"
#include <vector>

namespace CommandPalette {

struct CCommandItem {
	int CommandId;
	LPCTSTR EnglishName;
	LPCTSTR Category;
};

static const CCommandItem s_commands[] = {
	{ IDM_OPEN, _T("Open image..."), _T("File") },
	{ IDM_SAVE, _T("Save processed image..."), _T("File") },
	{ IDM_EXPORT, _T("Export..."), _T("File") },
	{ IDM_CONVERT_MENU, _T("Convert to"), _T("File") },
	{ IDM_PRINT, _T("Print image..."), _T("File") },
	{ IDM_SHARE, _T("Share..."), _T("File") },
	{ IDM_COPY_FILE, _T("Copy file"), _T("File") },
	{ IDM_COPY_TO_FOLDER, _T("Copy to folder..."), _T("File") },
	{ IDM_MOVE_TO_FOLDER, _T("Move to folder..."), _T("File") },
	{ IDM_RENAME, _T("Rename..."), _T("File") },
	{ IDM_DUPLICATE_FILE, _T("Duplicate file"), _T("File") },
	{ IDM_COPY_FILE_NAME, _T("Copy file name"), _T("File") },
	{ IDM_COPY_PATH, _T("Copy full file path"), _T("File") },
	{ IDM_COPY_BASE64, _T("Copy as data URI (base64)"), _T("File") },
	{ IDM_FILE_PROPERTIES, _T("File properties"), _T("File") },
	{ IDM_OPEN_WITH_OTHER_APP, _T("Open with another app..."), _T("File") },
	{ IDM_OPEN_IN_NEW_WINDOW, _T("Open in new window"), _T("File") },
	{ IDM_EXPLORE, _T("Show in Explorer"), _T("File") },
	{ IDM_MOVE_TO_RECYCLE_BIN_CONFIRM, _T("Move to recycle bin"), _T("File") },

	{ IDM_FOLDER_GRID, _T("Folder thumbnails"), _T("View") },
	{ IDM_TIMELINE, _T("Timeline"), _T("View") },
	{ IDM_SEARCH_PHOTOS, _T("Search photos..."), _T("View") },
	{ IDM_START_SCREEN, _T("Start screen"), _T("View") },
	{ IDM_PIN_TO_START, _T("Pin to start screen"), _T("View") },
	{ IDM_GOTO_IMAGE, _T("Go to image number..."), _T("View") },
	{ IDM_FULL_SCREEN_MODE, _T("Full screen mode"), _T("View") },
	{ IDM_ALWAYS_ON_TOP, _T("Always on top"), _T("View") },
	{ IDM_TOGGLE_TOOLBAR, _T("Toolbar"), _T("View") },
	{ IDM_TOGGLE_COMPACT_TOOLBAR, _T("Compact toolbar"), _T("View") },
	{ IDM_TOGGLE_CLASSIC_UI, _T("Classic interface"), _T("View") },
	{ IDM_THEME_AUTO, _T("Theme: System (Auto)"), _T("View") },
	{ IDM_THEME_DARK, _T("Theme: Dark"), _T("View") },
	{ IDM_THEME_LIGHT, _T("Theme: Light"), _T("View") },
	{ IDM_ACCENT_FIRST + 0, _T("Accent color: Blue"), _T("View") },
	{ IDM_ACCENT_FIRST + 1, _T("Accent color: Teal"), _T("View") },
	{ IDM_ACCENT_FIRST + 2, _T("Accent color: Green"), _T("View") },
	{ IDM_ACCENT_FIRST + 3, _T("Accent color: Purple"), _T("View") },
	{ IDM_ACCENT_FIRST + 4, _T("Accent color: Pink"), _T("View") },
	{ IDM_ACCENT_FIRST + 5, _T("Accent color: Red"), _T("View") },
	{ IDM_ACCENT_FIRST + 6, _T("Accent color: Orange"), _T("View") },
	{ IDM_ACCENT_FIRST + 7, _T("Accent color: Gold"), _T("View") },
	{ IDM_ACCENT_SYSTEM, _T("Accent color: Windows accent color"), _T("View") },
	{ IDM_TONE_FIRST + 0, _T("Background tone: Neutral gray"), _T("View") },
	{ IDM_TONE_FIRST + 1, _T("Background tone: Tinted with the accent color"), _T("View") },
	{ IDM_TONE_FIRST + 2, _T("Background tone: Black"), _T("View") },
	{ IDM_TOGGLE_STATUSBAR, _T("Status bar"), _T("View") },
	{ IDM_TOGGLE_FILMSTRIP, _T("Thumbnail strip"), _T("View") },
	{ IDM_TOGGLE_SIDEPANEL, _T("Information panel"), _T("View") },
	{ IDM_SHOW_METADATA, _T("Metadata..."), _T("View") },
	{ IDM_FIT_TO_SCREEN, _T("Fit image to screen"), _T("View") },
	{ IDM_ZOOM_100, _T("Actual size (100%)"), _T("View") },

	{ IDM_TOGGLE_EDITPANEL, _T("Edit image (brightness, contrast, colors)"), _T("Edit") },
	{ IDM_AUTO_ENHANCE, _T("Auto enhance"), _T("Edit") },
	{ IDM_PRESET_VIVID, _T("Preset: Vivid"), _T("Edit") },
	{ IDM_PRESET_BW, _T("Preset: B&W"), _T("Edit") },
	{ IDM_PRESET_WARM, _T("Preset: Warm"), _T("Edit") },
	{ IDM_PRESET_COOL, _T("Preset: Cool"), _T("Edit") },
	{ IDM_COMPARE_BEFORE_AFTER, _T("Compare before and after editing"), _T("Edit") },
	{ IDM_RESET_PROCESSING, _T("Reset all values to the defaults"), _T("Edit") },
	{ IDM_TOGGLE_CROP_TOOL, _T("Crop"), _T("Edit") },
	{ IDM_CHANGESIZE, _T("Resize image..."), _T("Edit") },
	{ IDM_ROTATE, _T("Straighten / rotate..."), _T("Edit") },
	{ IDM_PERSPECTIVE, _T("Perspective correction..."), _T("Edit") },
	{ IDM_ROTATE_90_LOSSLESS_CONFIRM, _T("Rotate 90° clockwise (lossless)"), _T("Edit") },
	{ IDM_ROTATE_270_LOSSLESS_CONFIRM, _T("Rotate 90° counter-clockwise (lossless)"), _T("Edit") },
	{ IDM_ROTATE_180_LOSSLESS, _T("Rotate 180° (lossless)"), _T("Edit") },
	{ IDM_MIRROR_H, _T("Mirror horizontally"), _T("Edit") },
	{ IDM_MIRROR_V, _T("Mirror vertically"), _T("Edit") },
	{ IDM_TOGGLE_DRAWPANEL, _T("Draw and write on the image"), _T("Edit") },
	{ IDM_REMOVE_BACKGROUND, _T("Remove background"), _T("Edit") },
	{ IDM_SAVE_TRANSPARENT, _T("Save as transparent PNG..."), _T("Edit") },
	{ IDM_UNDO, _T("Undo"), _T("Edit") },
	{ IDM_REDO, _T("Redo"), _T("Edit") },

	{ IDM_OCR_COPY_TEXT, _T("Copy text from image"), _T("Tools") },
	{ IDM_PICK_COLOR, _T("Pick color"), _T("Tools") },
	{ IDM_SCREENSHOT, _T("Take screenshot"), _T("Tools") },
	{ IDM_STUDIO_EDIT, _T("Edit in Studio..."), _T("Tools") },
	{ IDM_STUDIO_COLLAGE, _T("New free collage..."), _T("Tools") },
	{ IDM_SCREENSHOT_DELAY_3, _T("Take screenshot (3 s delay)"), _T("Tools") },
	{ IDM_SCREENSHOT_DELAY_5, _T("Take screenshot (5 s delay)"), _T("Tools") },
	{ IDM_SCREENSHOT_TEXT, _T("Copy text from screen"), _T("Tools") },
	{ IDM_FIND_SIMILAR, _T("Find similar photos..."), _T("Tools") },
	{ IDM_EDIT_TAGS, _T("Edit tags..."), _T("Tools") },
	{ IDM_FILTER_BY_TAG, _T("Filter by tag..."), _T("Tools") },
	{ IDM_METADATA_REMOVE_LOCATION, _T("Remove GPS location"), _T("Tools") },
	{ IDM_METADATA_REMOVE_ALL, _T("Remove all metadata"), _T("Tools") },
	{ IDM_SET_WALLPAPER_ORIG, _T("Set as desktop wallpaper"), _T("Tools") },
	{ IDM_SET_LOCK_SCREEN, _T("Set as lock screen"), _T("Tools") },

	{ IDM_ANIM_PLAY_PAUSE, _T("Play / pause animation"), _T("Animation") },
	{ IDM_ANIM_PREV_FRAME, _T("Previous animation frame"), _T("Animation") },
	{ IDM_ANIM_NEXT_FRAME, _T("Next animation frame"), _T("Animation") },
	{ IDM_ANIM_SPEED, _T("Cycle animation speed"), _T("Animation") },
	{ IDM_ANIM_SAVE_FRAME, _T("Save current frame as PNG..."), _T("Animation") },

	{ IDM_SORT_MOD_DATE, _T("Sort by modification date"), _T("Sort") },
	{ IDM_SORT_DATE_TAKEN, _T("Sort by date taken"), _T("Sort") },
	{ IDM_SORT_NAME, _T("Sort by file name"), _T("Sort") },
	{ IDM_SORT_RATING, _T("Sort by star rating"), _T("Sort") },
	{ IDM_SORT_SIZE, _T("Sort by file size"), _T("Sort") },
	{ IDM_SORT_RANDOM, _T("Sort randomly"), _T("Sort") },

	{ IDM_SETTINGS, _T("Settings..."), _T("Help") },
	{ IDM_SHOW_SHORTCUTS, _T("Keyboard shortcuts..."), _T("Help") },
	{ IDM_ABOUT, _T("About Lucid Viewer..."), _T("Help") },
	{ IDM_EXIT, _T("Exit"), _T("File") },
};

static const int ID_SEARCH = 301, ID_RESULTS = 302;

struct CPaletteState {
	HWND hWnd = NULL;
	HWND hSearch = NULL;
	HWND hList = NULL;
	HFONT hFont = NULL;
	HBRUSH hBgBrush = NULL;
	HBRUSH hControlBrush = NULL;
	CKeyMap* pKeyMap = NULL;
	WNDPROC origEditProc = NULL;
	int SelectedCommand = 0;
	bool Done = false;
};

static void PopulateList(CPaletteState* pState) {
	int nLen = ::GetWindowTextLength(pState->hSearch);
	CString sFilter;
	if (nLen > 0) {
		::GetWindowText(pState->hSearch, sFilter.GetBuffer(nLen + 1), nLen + 1);
		sFilter.ReleaseBuffer();
	}
	sFilter.Trim();
	sFilter.MakeLower();

	::SendMessage(pState->hList, WM_SETREDRAW, FALSE, 0);
	::SendMessage(pState->hList, LB_RESETCONTENT, 0, 0);
	for (const CCommandItem& item : s_commands) {
		CString sLocalized = CNLS::GetString(item.EnglishName);
		CString sCategory = CNLS::GetString(item.Category);
		CString sShortcut = (pState->pKeyMap != NULL) ? pState->pKeyMap->GetKeyStringForCommand(item.CommandId) : CString();
		CString sSearchable = sCategory + _T(" ") + sLocalized + _T(" ") + item.EnglishName + _T(" ") + sShortcut;
		sSearchable.MakeLower();
		if (!sFilter.IsEmpty() && sSearchable.Find(sFilter) < 0) continue;

		CString sDisplay = sCategory + _T(": ") + sLocalized;
		if (!sShortcut.IsEmpty()) {
			sDisplay += _T("    [") + sShortcut + _T("]");
		}
		int nIdx = (int)::SendMessage(pState->hList, LB_ADDSTRING, 0, (LPARAM)(LPCTSTR)sDisplay);
		::SendMessage(pState->hList, LB_SETITEMDATA, nIdx, (LPARAM)item.CommandId);
	}
	if (::SendMessage(pState->hList, LB_GETCOUNT, 0, 0) > 0) {
		::SendMessage(pState->hList, LB_SETCURSEL, 0, 0);
	}
	::SendMessage(pState->hList, WM_SETREDRAW, TRUE, 0);
	::InvalidateRect(pState->hList, NULL, TRUE);
}

static void AcceptSelection(CPaletteState* pState) {
	int nSel = (int)::SendMessage(pState->hList, LB_GETCURSEL, 0, 0);
	if (nSel >= 0) {
		pState->SelectedCommand = (int)::SendMessage(pState->hList, LB_GETITEMDATA, nSel, 0);
		pState->Done = true;
		::PostMessage(pState->hWnd, WM_NULL, 0, 0);
	}
}

static LRESULT CALLBACK SearchEditProc(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam) {
	CPaletteState* pState = (CPaletteState*)::GetWindowLongPtr(hWnd, GWLP_USERDATA);
	if (nMsg == WM_KEYDOWN && pState != NULL) {
		if (wParam == VK_DOWN || wParam == VK_UP) {
			int nCount = (int)::SendMessage(pState->hList, LB_GETCOUNT, 0, 0);
			int nCur = (int)::SendMessage(pState->hList, LB_GETCURSEL, 0, 0);
			if (nCount > 0) {
				int nNext = (wParam == VK_DOWN) ? min(nCount - 1, nCur + 1) : max(0, nCur - 1);
				::SendMessage(pState->hList, LB_SETCURSEL, nNext, 0);
			}
			return 0;
		}
		if (wParam == VK_RETURN) {
			AcceptSelection(pState);
			return 0;
		}
		if (wParam == VK_ESCAPE) {
			pState->Done = true;
			::PostMessage(pState->hWnd, WM_NULL, 0, 0);
			return 0;
		}
	}
	return ::CallWindowProc(pState->origEditProc, hWnd, nMsg, wParam, lParam);
}

static LRESULT CALLBACK PaletteWndProc(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam) {
	CPaletteState* pState = (CPaletteState*)::GetWindowLongPtr(hWnd, GWLP_USERDATA);
	switch (nMsg) {
		case WM_NCCREATE:
			::SetWindowLongPtr(hWnd, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCT*)lParam)->lpCreateParams);
			break;
		case WM_COMMAND:
			if (pState == NULL) break;
			if (LOWORD(wParam) == ID_SEARCH && HIWORD(wParam) == EN_CHANGE) {
				PopulateList(pState);
				return 0;
			}
			if (LOWORD(wParam) == ID_RESULTS && HIWORD(wParam) == LBN_DBLCLK) {
				AcceptSelection(pState);
				return 0;
			}
			if (LOWORD(wParam) == IDOK) {
				AcceptSelection(pState);
				return 0;
			}
			if (LOWORD(wParam) == IDCANCEL) {
				pState->Done = true;
				::PostMessage(hWnd, WM_NULL, 0, 0);
				return 0;
			}
			break;
		case WM_CTLCOLOREDIT:
		case WM_CTLCOLORLISTBOX:
			if (pState != NULL) {
				const DarkUI::CPalette& colors = DarkUI::Colors();
				::SetTextColor((HDC)wParam, colors.Text);
				::SetBkColor((HDC)wParam, colors.Control);
				return (LRESULT)pState->hControlBrush;
			}
			break;
		case WM_ERASEBKGND:
			if (pState != NULL) {
				RECT rc;
				::GetClientRect(hWnd, &rc);
				::FillRect((HDC)wParam, &rc, pState->hBgBrush);
				return 1;
			}
			break;
		case WM_CLOSE:
			if (pState != NULL) {
				pState->Done = true;
				::PostMessage(hWnd, WM_NULL, 0, 0);
			}
			return 0;
	}
	return ::DefWindowProc(hWnd, nMsg, wParam, lParam);
}

int Show(HWND hParent, CKeyMap* pKeyMap) {
	HINSTANCE hInstance = ::GetModuleHandle(NULL);
	WNDCLASS wc{ 0 };
	wc.lpfnWndProc = PaletteWndProc;
	wc.hInstance = hInstance;
	wc.hCursor = ::LoadCursor(NULL, IDC_ARROW);
	wc.lpszClassName = _T("LucidViewerCommandPalette");
	::RegisterClass(&wc);

	auto S = [](int n) { return HelpersGUI::ScaleToScreen(n); };
	int nW = S(520), nH = S(390);
	CRect parentRect;
	::GetWindowRect(hParent, &parentRect);
	int nX = parentRect.left + (parentRect.Width() - nW) / 2;
	int nY = parentRect.top + S(60);

	CPaletteState state;
	state.pKeyMap = pKeyMap;
	const DarkUI::CPalette& colors = DarkUI::Colors();
	state.hBgBrush = ::CreateSolidBrush(colors.Window);
	state.hControlBrush = ::CreateSolidBrush(colors.Control);

	state.hWnd = ::CreateWindowEx(WS_EX_DLGMODALFRAME, _T("LucidViewerCommandPalette"),
		CNLS::GetString(_T("Command palette")), WS_POPUP | WS_CAPTION | WS_SYSMENU,
		nX, nY, nW, nH, hParent, NULL, hInstance, &state);
	if (state.hWnd == NULL) {
		::DeleteObject(state.hBgBrush);
		::DeleteObject(state.hControlBrush);
		return 0;
	}

	NONCLIENTMETRICS metrics{ 0 };
	metrics.cbSize = sizeof(metrics);
	::SystemParametersInfo(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
	state.hFont = ::CreateFontIndirect(&metrics.lfMessageFont);

	CRect client;
	::GetClientRect(state.hWnd, &client);
	int nPad = S(10);
	state.hSearch = ::CreateWindowEx(WS_EX_CLIENTEDGE, _T("EDIT"), _T(""),
		WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
		nPad, nPad, client.Width() - 2 * nPad, S(28), state.hWnd, (HMENU)(INT_PTR)ID_SEARCH, hInstance, NULL);
	state.hList = ::CreateWindowEx(WS_EX_CLIENTEDGE, _T("LISTBOX"), _T(""),
		WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
		nPad, nPad + S(36), client.Width() - 2 * nPad, client.Height() - 2 * nPad - S(36),
		state.hWnd, (HMENU)(INT_PTR)ID_RESULTS, hInstance, NULL);

	::SendMessage(state.hSearch, WM_SETFONT, (WPARAM)state.hFont, FALSE);
	::SendMessage(state.hList, WM_SETFONT, (WPARAM)state.hFont, FALSE);
	::SendMessage(state.hSearch, EM_SETCUEBANNER, TRUE, (LPARAM)CNLS::GetString(_T("Type a command name...")));
	::SetWindowLongPtr(state.hSearch, GWLP_USERDATA, (LONG_PTR)&state);
	state.origEditProc = (WNDPROC)::SetWindowLongPtr(state.hSearch, GWLP_WNDPROC, (LONG_PTR)SearchEditProc);

	PopulateList(&state);
	DarkUI::ApplyToWindow(state.hWnd);
	DarkUI::SetRoundedCorners(state.hWnd);

	::EnableWindow(hParent, FALSE);
	::ShowWindow(state.hWnd, SW_SHOWNORMAL);
	::SetFocus(state.hSearch);

	MSG msg;
	while (!state.Done && ::GetMessage(&msg, NULL, 0, 0) > 0) {
		if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
			state.Done = true;
			break;
		}
		if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
			AcceptSelection(&state);
			break;
		}
		if (!::IsDialogMessage(state.hWnd, &msg)) {
			::TranslateMessage(&msg);
			::DispatchMessage(&msg);
		}
	}

	::EnableWindow(hParent, TRUE);
	::DestroyWindow(state.hWnd);
	::SetActiveWindow(hParent);
	::DeleteObject(state.hFont);
	::DeleteObject(state.hBgBrush);
	::DeleteObject(state.hControlBrush);
	return state.SelectedCommand;
}

}
