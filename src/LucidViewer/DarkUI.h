#pragma once

// Colors and dark mode for the dialogs and tool windows (settings, shortcuts, print).
// Follows the ChromeTheme setting of the main window.
namespace DarkUI {

	struct CPalette {
		COLORREF Window;         // background of the window / chrome bar
		COLORREF Surface;        // background of content areas (side panel, settings page, lists)
		COLORREF Control;        // background of edit fields, buttons
		COLORREF ControlHot;     // background of buttons under the mouse
		COLORREF Text;
		COLORREF SubText;        // descriptions / secondary labels
		COLORREF Border;         // subtle dividers and control borders
		COLORREF Accent;         // switches, default button, active indicators
		COLORREF AccentText;     // text and switch knob on the accent color
		COLORREF Selection;      // selected list item
		COLORREF ControlPressed; // pressed button surface
		COLORREF BorderStrong;   // focused or hovered border
		COLORREF AccentSoft;     // subtle accent-tinted background (checked toggle buttons, badges)
		COLORREF Danger;         // destructive hover accent
	};

	bool IsDark();
	// Forces the dark (1) or light (0) colors, -1 follows the setting (used by the UI test)
	void ForceTheme(int nDark);
	// Recomputes active palette (call after theme setting or Windows WM_SETTINGCHANGE)
	void RefreshTheme();
	const CPalette& Colors();

	// Solid brush of the color, owned by DarkUI
	HBRUSH Brush(COLORREF color);

	// Dark title bar, scroll bars, Win11 border color and control themes for the window and all its child windows
	void ApplyToWindow(HWND hWnd);
	// Theme of one control created later (dark scroll bars, edit fields, combo boxes)
	void ApplyToControl(HWND hControl);
	// Applies Windows 11 rounded corners to popup / floating windows (no-op on Windows 10)
	void SetRoundedCorners(HWND hWnd, bool bSmall = false);

	// Background color the buttons of this parent window are drawn on (default: Window color)
	void SetBackground(HWND hParent, COLORREF color);

	// Handles WM_CTLCOLORSTATIC, WM_CTLCOLOREDIT, WM_CTLCOLORLISTBOX, WM_CTLCOLORBTN and WM_CTLCOLORDLG.
	// Returns the brush or NULL if the message is none of them.
	HBRUSH CtlColor(UINT nMsg, WPARAM wParam, LPARAM lParam, COLORREF background, bool bSubText = false);

	// Handles WM_NOTIFY NM_CUSTOMDRAW of buttons: check boxes are drawn as switches, radio buttons and
	// push buttons in the colors of the palette. Returns true if handled, the result is the return value.
	bool CustomDrawButton(LPARAM lParam, LRESULT& result);
	// Handles WM_NOTIFY NM_CUSTOMDRAW of trackbars (msctls_trackbar32) with Fluent pill track and thumb.
	bool CustomDrawTrackbar(LPARAM lParam, LRESULT& result);
	// Unified WndProc helper for raw Win32 dialogs (handles WM_ERASEBKGND, WM_CTLCOLOR*, NM_CUSTOMDRAW).
	bool HandleWndProcMessage(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam, LRESULT& lResult, bool bHandleErase = true);

	// UI test: if a snapshot file is set, ShowSnapshot() moves the window out of the screen, shows it without
	// activating it, saves it as PNG after a short time and closes it with the given command (WM_COMMAND)
	void SetSnapshotFile(LPCTSTR sFileName);
	bool IsSnapshotMode();
	void ShowSnapshot(HWND hWnd, int nCloseCommand, int nDelayMs = 1200);
}

// Reusable WTL CDialogImpl message-map & handler macros for full DarkUI integration
#define DARKUI_DIALOG_MSG_MAP() \
	MESSAGE_HANDLER(WM_CTLCOLORDLG, OnDarkUICtlColor) \
	MESSAGE_HANDLER(WM_CTLCOLORSTATIC, OnDarkUICtlColor) \
	MESSAGE_HANDLER(WM_CTLCOLOREDIT, OnDarkUICtlColor) \
	MESSAGE_HANDLER(WM_CTLCOLORLISTBOX, OnDarkUICtlColor) \
	MESSAGE_HANDLER(WM_CTLCOLORBTN, OnDarkUICtlColor) \
	NOTIFY_CODE_HANDLER(NM_CUSTOMDRAW, OnDarkUICustomDraw)

#define DARKUI_DIALOG_HANDLERS() \
	LRESULT OnDarkUICtlColor(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled) { \
		HBRUSH hBrush = DarkUI::CtlColor(uMsg, wParam, lParam, DarkUI::Colors().Window); \
		if (hBrush != NULL) return (LRESULT)hBrush; \
		bHandled = FALSE; return 0; \
	} \
	LRESULT OnDarkUICustomDraw(int /*idCtrl*/, LPNMHDR pnmh, BOOL& bHandled) { \
		LRESULT res = 0; \
		if (DarkUI::CustomDrawButton((LPARAM)pnmh, res) || DarkUI::CustomDrawTrackbar((LPARAM)pnmh, res)) return res; \
		bHandled = FALSE; return 0; \
	}
