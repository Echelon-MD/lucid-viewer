#pragma once

#include <vector>
#include "ProcessParams.h"
#include "UIGraphics.h"

class CMainDlg;

// Toolbar with the main menu (top), status bar (bottom) and side panel (right) of the main window.
// All three are painted into the non-client area of the main window, so the client area stays the image area
// and nothing is painted over the image. Nothing is shown in full screen mode or when the window title bar is hidden.
// The side panel has two tabs: image information (file, EXIF, histogram) and image editing (sliders), it can be collapsed.
class CWindowChrome
{
public:
	// Hit test code for the clickable toolbar items and the side panel
	enum { HT_CHROME = HTOBJECT };

	// Tabs of the side panel
	enum ESideTab { TAB_INFO = 0, TAB_EDIT = 1, TAB_DRAW = 2 };

	CWindowChrome(CMainDlg* pMainDlg);
	~CWindowChrome();

	// True if the chrome can be shown in the current window mode (not full screen, title bar shown)
	bool IsEnabled();

	bool IsToolbarShown() { return IsEnabled() && m_bShowToolbar; }
	bool IsStatusBarShown() { return IsEnabled() && m_bShowStatusBar; }
	bool IsSidePanelShown() { return IsEnabled() && m_bShowSidePanel; }
	// True if the side panel shows its content (shown and not collapsed)
	bool IsSidePanelExpanded() { return IsSidePanelShown() && !m_bSideCollapsed; }
	bool IsEditTabShown() { return IsSidePanelExpanded() && m_eSideTab == TAB_EDIT; }
	bool IsDrawTabShown() { return IsSidePanelExpanded() && m_eSideTab == TAB_DRAW; }

	// The settings independent of the window mode, as used for check marks in the menu
	bool GetShowToolbar() { return m_bShowToolbar; }
	bool GetShowStatusBar() { return m_bShowStatusBar; }
	bool GetShowSidePanel() { return m_bShowSidePanel; }
	bool GetSidePanelCollapsed() { return m_bSideCollapsed; }
	bool GetShowFilmstrip() { return m_bShowFilmstrip; }
	bool IsCompactToolbar() const;
	void SetCompactToolbar(bool bCompact);
	void SetShowFilmstrip(bool bShow);
	void SetShowToolbar(bool bShow);
	void SetShowStatusBar(bool bShow);
	void SetShowSidePanel(bool bShow);
	void SetSidePanelCollapsed(bool bCollapsed);
	// Shows the side panel expanded with the given tab
	void ShowSideTab(ESideTab eTab);
	// Applies the settings of the window parts, the theme and the language after the settings window
	void ApplySettings();
	void ApplyTheme(bool bChanged);
	// Recreates scaled fonts and clears cached offscreen surfaces after Per-Monitor DPI changes
	void OnDpiChanged();
	// Info tab with all metadata of the file instead of the summary
	void ShowMetadata() { m_bInfoMetadata = true; ShowSideTab(TAB_INFO); }

	// Size of the non-client area added by the chrome, cx: side panel, cy: toolbar plus status bar
	CSize GetExtraSize();

	// Must be called after the main window style changed (full screen, title bar), recalculates the frame
	void UpdateFrame();

	// Updates the border size used for window size calculations, call after switching full screen or title bar mode
	// before calculating the new window size
	void SyncBorderSize();

	// Non-client message handling, called by the main dialog
	// Shrinks the client rectangle (in parent coordinates) as calculated by DefWindowProc() by the chrome areas
	void OnNCCalcSize(RECT* pClientRect);
	// Paints the chrome into the window DC, call after DefWindowProc() painted the frame
	enum EChromePart : unsigned { PART_TOOLBAR = 1, PART_STATUS = 2, PART_SIDE = 4, PART_ALL = 7 };
	void Paint();
	void PaintParts(unsigned nPartMask);
	// Returns the hit test code for the given screen point, 0 if the point is not on the chrome
	LRESULT HitTest(CPoint ptScreen);
	// Returns the cursor resource ID (IDC_ARROW, IDC_SIZEWE, IDC_HAND) for chrome areas
	LPCTSTR GetCursor(CPoint ptScreen);
	void OnNCMouseMove(CPoint ptScreen);
	void OnNCMouseLeave();
	void OnNCLButtonDown(CPoint ptScreen, bool bDoubleClick);
	void OnNCLButtonUp(CPoint ptScreen);
	// Returns true if the mouse wheel was used to scroll the side panel or nudge a slider
	bool OnMouseWheel(CPoint ptScreen, int nDelta);
	bool OnTimer(int nTimerId);

	// Dragging of a side panel slider, splitter, or scrollbar (main window holds mouse capture while dragging)
	bool IsDragging() { return m_eDragMode != DRAG_NONE; }
	void OnDragMove(CPoint ptScreen);
	void EndDrag();

	// Shows a message in the status bar for some seconds
	void ShowMessage(LPCTSTR sMessage);

	// Shows the 'Convert to' menu below the convert toolbar button, or at the mouse position if the toolbar is hidden.
	// Returns the selected command, 0 if none.
	int TrackConvertMenu();

private:
	enum EItemType { IT_Menu, IT_Button, IT_Separator };

	struct CToolbarItem {
		EItemType Type;
		CString Text; // menu title, or button text if there is no icon font
		wchar_t Glyph; // icon in the icon font
		int Command; // command for buttons, index of the menu for menu titles
		LPCTSTR Tooltip; // English, translated with CNLS
		bool Mirror; // paint the glyph mirrored horizontally
		bool NeedsImage; // disabled without image
		CRect Rect; // in window coordinates, set by UpdateLayout()
	};

	// Slider on the edit tab, the value is a member of the image processing parameters of the main dialog
	struct CSideSlider {
		LPCTSTR Name; // English, translated with CNLS
		double CImageProcessingParams::* Value;
		double Min, Max, Default;
		bool Logarithmic, Inverted;
		int Group; // 0: no group, 1: local density correction, 2: automatic correction
	};

	// Clickable element of the side panel, rectangles in window coordinates
	enum ESideHitType { SH_Collapse, SH_Expand, SH_Tab, SH_Location, SH_Slider, SH_SliderReset, SH_GroupCheck, SH_Button, SH_Tool, SH_Color, SH_Width, SH_Rating, SH_InfoView, SH_Meta };
	enum EDragMode { DRAG_NONE, DRAG_SLIDER, DRAG_SPLITTER, DRAG_SCROLLBAR };
	struct CSideHit {
		ESideHitType Type;
		int Value; // tab, slider index, group or command
		CRect Rect;
		LPCTSTR Tooltip; // English, can be NULL
	};

	struct CColors {
		COLORREF Background, PanelBackground, ButtonBackground, Border, BorderStrong, Text, DimText, Hover, Pressed, Checked, Accent, AccentText, Danger;
	};

	CMainDlg* m_pMainDlg;
	bool m_bShowToolbar, m_bShowStatusBar, m_bShowSidePanel, m_bSideCollapsed, m_bCompactToolbar;
	int m_nSidePanelWidth96; // user/dragged side panel width in 96-DPI pixels
	ESideTab m_eSideTab;
	bool m_bInfoMetadata; // the info tab shows all metadata instead of the summary
	std::vector<CToolbarItem> m_items;
	std::vector<CSideSlider> m_sliders;
	std::vector<CSideHit> m_sideHits; // rebuilt on each paint of the side panel
	CColors m_colors;
	HFONT m_hFont, m_hBoldFont, m_hSmallFont, m_hIconFont, m_hSmallIconFont;
	bool m_bHasIconFont;
	int m_nHoverItem, m_nPressedItem; // toolbar items
	int m_nHoverSide; // index into m_sideHits
	int m_nHoverStatus; // index into m_statusButtons, -1 if none
	int m_nHoverFilmstrip; // index into m_filmstripCells, -1 if none, -2 prev, -3 next
	bool m_bHoverSplitter;
	bool m_bHoverScrollbar;
	CString m_sCachedSizeFile;
	__int64 m_nCachedFileSize;
	bool m_bTrackingMouse;
	CString m_sMessage; // temporary status bar message
	int m_nSideScroll; // scroll position of the side panel content in pixels
	int m_nSideContentHeight;
	EDragMode m_eDragMode;
	int m_nDragSlider; // index of the slider being dragged, -1 if none
	int m_nDragStartX, m_nDragStartY, m_nDragStartVal;
	CRect m_sideScrollTrackRect, m_sideScrollThumbRect;
	CString m_sLocationURL; // map URL of the GPS location shown on the info tab
	CPoint m_hitOrigin; // window coordinates of the origin used by AddSideHit()
	HWND m_hTooltip;
	CString m_sTooltipText;
	CPoint m_tooltipPos;
	UIGraphics::CCachedSurface m_toolbarSurface, m_statusSurface, m_sideSurface;

	// rectangles of the chrome parts in window coordinates
	CRect m_windowRect, m_toolbarRect, m_statusBarRect, m_sidePanelRect;
	CRect m_layoutClientRect;
	bool m_bLayoutDirty;
	bool m_bHoverFileDrag; // mouse over the file name of the status bar, it can be dragged to other applications
	bool m_bShowFilmstrip; // thumbnails of the folder in the upper part of the status bar
	std::vector<std::pair<CRect, CString>> m_filmstripCells; // window coordinates and file of the painted thumbnails
	int m_nFilmstripFirst;      // first shown thumbnail when scrolled by the user, -1: the current image in the middle
	int m_nFilmstripScrolledAt; // index of the current image when the user scrolled
	int m_nFilmstripVisible, m_nFilmstripCount;
	CRect m_filmstripPrevRect, m_filmstripNextRect; // buttons for scrolling, empty if not shown
	struct CStatusButton { CRect Rect; int Command; LPCTSTR Tooltip; bool Checked; bool IsZoom; };
	std::vector<CStatusButton> m_statusButtons; // clickable controls in status bar (zoom pill, quick toggles, animation controls)
	int FindStatusButton(CPoint ptWindow);
	int FindFilmstripHit(CPoint ptWindow);
	bool IsOnSideSplitter(CPoint ptWindow);
	int TrackCombinedMainMenu(const CRect& rectButton);
	int TrackZoomMenu(const CRect& rectButton);
	void ScrollFilmstrip(int nCells);
	// smooth scrolling: the shown position (first thumbnail, with fraction) moves to the target
	double m_dFilmstripPos;
	int m_nFilmstripTarget, m_nFilmstripLastCount;
	bool FilmstripAnimationStep();
	static void CALLBACK FilmstripAnimationTimer(HWND, UINT, UINT_PTR, DWORD);
	class CThumbnailCache* m_pThumbnails;
	CRect GetFilmstripRect(); // upper part of the status bar rectangle, empty if not shown
	void PaintFilmstrip(CDC& dc, const CRect& rect);

	// The file name part of the status bar, dragging it drags the file
	bool IsInFileDragArea(CPoint ptWindow);

	int ToolbarHeight();
	int StatusBarHeight();
	int SidePanelWidth(); // current width, depends on collapsed state
	void UpdateLayout();
	int FindItem(CPoint ptWindow);
	int FindSideHit(CPoint ptWindow);
	bool IsItemEnabled(const CToolbarItem& item);
	bool IsItemChecked(const CToolbarItem& item);
	CPoint ScreenToWindow(CPoint ptScreen);
	void SaveSettings();
	void RecreateFonts();
	void ExecuteItem(int nIndex);
	int TrackOverflowMenu(const CRect& rectButton); // menu with the toolbar buttons not fitting, returns the command
	void ExecuteSideHit(const CSideHit& hit, CPoint ptWindow, bool bDoubleClick);
	CString GetTooltipText(LPCTSTR sTooltip, int nCommand);
	void ScheduleTooltip(LPCTSTR sText, CRect rectWindow);
	void HideTooltip();

	void SetSliderFromPosition(int nSlider, int nXWindow);
	double SliderToPosition(const CSideSlider& slider, double dValue);
	double PositionToSlider(const CSideSlider& slider, double dPosition);
	bool IsSliderGroupEnabled(int nGroup);
	double GetSliderDefault(const CSideSlider& slider);

	void PaintToolbar(CDC& dc);
	void PaintStatusBar(CDC& dc);
	void PaintSidePanel(CDC& dc);
	void PaintCollapsedSidePanel(CDC& dc);
	int PaintInfoTab(CDC& dc, int nWidth, int nY); // returns the content height
	int PaintEditTab(CDC& dc, int nWidth, int nY); // returns the content height
	int PaintMetadata(CDC& dc, int nWidth, int nY); // part of the info tab, returns the content height
	int PaintDrawTab(CDC& dc, int nWidth, int nY); // returns the content height
	void PaintHistogram(CDC& dc, const CRect& rect);
	void PaintItem(CDC& dc, const CToolbarItem& item, int nIndex);
	void PaintSideButton(CDC& dc, const CRect& rect, LPCTSTR sText, bool bChecked, bool bHover, bool bEnabled);
	void PaintCheckBox(CDC& dc, const CRect& rect, bool bChecked);
	void AddSideHit(ESideHitType eType, int nValue, const CRect& rectPanel, LPCTSTR sTooltip);
	CString GetStatusText();
};
