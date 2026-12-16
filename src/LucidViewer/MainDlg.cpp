// MainDlg.cpp : implementation of the CMainDlg class
//
/////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "resource.h"
#include <math.h>
#include <limits.h>

#include "MainDlg.h"
#include "HelpDlg.h"
#include "FileList.h"
#include "JPEGProvider.h"
#include "JPEGImage.h"
#include "SettingsProvider.h"
#include "BasicProcessing.h"
#include "MultiMonitorSupport.h"
#include "HistogramCorr.h"
#include "UserCommand.h"
#include "Clipboard.h"
#include "ParameterDB.h"
#include "SaveImage.h"
#include "NLS.h"
#include "HelpersGUI.h"
#include "TimerEventIDs.h"
#include "FileOpenDialog.h"
#include "BatchCopyDlg.h"
#include "FileExtensionsDlg.h"
#include "FileExtensionsRegistry.h"
#include "ManageOpenWithDlg.h"
#include "AboutDlg.h"
#include "CropSizeDlg.h"
#include "ResizeDlg.h"
#include "ResizeFilter.h"
#include "EXIFReader.h"
#include "EXIFHelpers.h"
#include "RawMetadata.h"
#include "ProcessingThreadPool.h"
#include "PaintMemDCMgr.h"
#include "PanelMgr.h"
#include "ZoomNavigatorCtl.h"
#include "ImageProcPanelCtl.h"
#include "WndButtonPanelCtl.h"
#include "InfoButtonPanelCtl.h"
#include "RotationPanelCtl.h"
#include "TiltCorrectionPanelCtl.h"
#include "UnsharpMaskPanelCtl.h"
#include "EXIFDisplayCtl.h"
#include "NavigationPanelCtl.h"
#include "NavigationPanel.h"
#include "KeyMap.h"
#include "JPEGLosslessTransform.h"
#include "DirectoryWatcher.h"
#include "DesktopWallpaper.h"
#include "PrintImage.h"
#include "WindowChrome.h"
#include "Converter.h"
#include "Annotations.h"
#include "Ocr.h"
#include "Share.h"
#include "ExportDlg.h"
#include "DuplicatesDlg.h"
#include "BackgroundRemoval.h"
#include "Metadata.h"
#include "StartScreen.h"
#include "UpdateCheck.h"
#include "FolderGrid.h"
#include "CommandPalette.h"
#include "CompareWindow.h"
#include "CoreUtils.h"
#include "DarkUI.h"
#include "UIGraphics.h"
#include "TextUtils.h"
#include <propkey.h>
#include <propvarutil.h>
#include <wincrypt.h>
#pragma comment(lib, "crypt32.lib")
#include "StartupTrace.h"
#include <imm.h>
#pragma comment(lib, "imm32.lib")
#include "ScreenCapture.h"
#include "SettingsEditor.h"
#include <propsys.h>
#include <propkey.h>
#include <gdiplus.h>
#include <process.h>
#include "Studio/Studio.h"
#include "ClipboardPrivacy.h"
#include "ThemePresets.h"

//////////////////////////////////////////////////////////////////////////////////////////////
// Constants
//////////////////////////////////////////////////////////////////////////////////////////////

static const int MIN_WND_WIDTH = 320;
static const int MIN_WND_HEIGHT = 240;

static const double GAMMA_FACTOR = 1.02; // multiplicator for gamma value
static const double CONTRAST_INC = 0.03; // increment for contrast value
static const double SHARPEN_INC = 0.05; // increment for sharpen value
static const double LDC_INC = 0.1; // increment for LDC (lighten shadows and darken highlights)
static const int READ_AHEAD_BUFFERS = 6; // number of readahead buffers to keep (current + forward + backward neighbors)

static int ComputeDecodeThreadCount() {
	SYSTEM_INFO si{ 0 };
	::GetSystemInfo(&si);
	int nCores = (int)si.dwNumberOfProcessors;
	return max(2, min(4, nCores / 2));
}
static const int ZOOM_TIMEOUT = 200; // refinement done after this many milliseconds
static const int ZOOM_TEXT_TIMEOUT = 1000; // zoom label disappears after this many milliseconds

static const int DARKEN_HIGHLIGHTS = 0; // used in AdjustLDC() call
static const int BRIGHTEN_SHADOWS = 1; // used in AdjustLDC() call

static const int ZOOM_TEXT_RECT_WIDTH = 70; // zoom label width
static const int ZOOM_TEXT_RECT_HEIGHT = 25; // zoom label height
static const int ZOOM_TEXT_RECT_OFFSET = 35; // zoom label offset from right border
static const int PAN_STEP = 48; // number of pixels to pan if pan with cursor keys (SHIFT+up/down/left/right)

static const bool SHOW_TIMING_INFO = false; // Set to true for debugging

static const int NO_REQUEST = 1; // used in GotoImage() method
static const int NO_REMOVE_KEY_MSG = 2; // used in GotoImage() method
static const int KEEP_PARAMETERS = 4; // used in GotoImage() method
static const int NO_UPDATE_WINDOW = 8; // used in GotoImage() method

static const CSize HUGE_SIZE = CSize(99999999, 99999999);

//////////////////////////////////////////////////////////////////////////////////////////////
// Helpers
//////////////////////////////////////////////////////////////////////////////////////////////

// Gets default image processing parameters as set in INI file
static CImageProcessingParams GetDefaultProcessingParams() {
	CSettingsProvider& sp = CSettingsProvider::This();
	return CImageProcessingParams(
		sp.Contrast(),
		sp.Gamma(),
		sp.Saturation(),
		sp.Sharpen(),
		0.0, 0.5,
		sp.BrightenShadows(),
		sp.DarkenHighlights(),
		sp.BrightenShadowsSteepness(),
		sp.CyanRed(),
		sp.MagentaGreen(),
		sp.YellowBlue());
}

// Gets hardcoded processing parameters, turning off all processing except sharpening according to INI
static CImageProcessingParams GetNoProcessingParams() {
	return CImageProcessingParams(0.0, 1.0, 1.0, CSettingsProvider::This().Sharpen(), 0.0, 0.5, 0.5, 0.25, 0.5, 0.0, 0.0, 0.0); 
}

// Gets default image processing flags as set in INI file
static EProcessingFlags GetDefaultProcessingFlags(bool bLandscapeMode) {
	CSettingsProvider& sp = CSettingsProvider::This();
	EProcessingFlags eProcFlags = PFLAG_None;
	eProcFlags = SetProcessingFlag(eProcFlags, PFLAG_HighQualityResampling, sp.HighQualityResampling());
	eProcFlags = SetProcessingFlag(eProcFlags, PFLAG_AutoContrast, sp.AutoContrastCorrection());
	eProcFlags = SetProcessingFlag(eProcFlags, PFLAG_LDC, sp.LocalDensityCorrection());
	eProcFlags = SetProcessingFlag(eProcFlags, PFLAG_LandscapeMode, bLandscapeMode);
	return eProcFlags;
}

// Create processing flags from literal boolean values
static EProcessingFlags CreateProcessingFlags(bool bHQResampling, bool bAutoContrast, 
											  bool bAutoContrastSection, bool bLDC, bool bKeepParams,
											  bool bLandscapeMode) {
	EProcessingFlags eProcFlags = PFLAG_None;
	eProcFlags = SetProcessingFlag(eProcFlags, PFLAG_HighQualityResampling, bHQResampling);
	eProcFlags = SetProcessingFlag(eProcFlags, PFLAG_AutoContrast, bAutoContrast);
	eProcFlags = SetProcessingFlag(eProcFlags, PFLAG_AutoContrastSection, bAutoContrastSection);
	eProcFlags = SetProcessingFlag(eProcFlags, PFLAG_LDC, bLDC);
	eProcFlags = SetProcessingFlag(eProcFlags, PFLAG_KeepParams, bKeepParams);
	eProcFlags = SetProcessingFlag(eProcFlags, PFLAG_LandscapeMode, bLandscapeMode);
	return eProcFlags;
}

// Initialize boolean processing values from flag bitfield
static void InitFromProcessingFlags(EProcessingFlags eFlags, bool& bHQResampling, bool& bAutoContrast, 
									bool& bAutoContrastSection, bool& bLDC, bool& bLandscapeMode) {
	bHQResampling = GetProcessingFlag(eFlags, PFLAG_HighQualityResampling);
	bAutoContrast = GetProcessingFlag(eFlags, PFLAG_AutoContrast);
	bAutoContrastSection = GetProcessingFlag(eFlags, PFLAG_AutoContrastSection);
	bLDC = GetProcessingFlag(eFlags, PFLAG_LDC);
	bLandscapeMode = GetProcessingFlag(eFlags, PFLAG_LandscapeMode);
}

// Sets the parameters according to the landscape enhancement mode
static HHOOK s_hConfirmDeleteHook = NULL;

// Message filter of the delete confirmation: pressing Del again (not the auto repeat of the first press) confirms
static LRESULT CALLBACK ConfirmDeleteHookProc(int nCode, WPARAM wParam, LPARAM lParam) {
	if (nCode == MSGF_DIALOGBOX) {
		MSG* pMsg = (MSG*)lParam;
		if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_DELETE && (pMsg->lParam & (1 << 30)) == 0) {
			::PostMessage(::GetAncestor(pMsg->hwnd, GA_ROOT), WM_COMMAND, IDOK, 0);
			return TRUE;
		}
	}
	return ::CallNextHookEx(s_hConfirmDeleteHook, nCode, wParam, lParam);
}

// Asks to delete a file, Enter (default button) or a second Del press confirms, returns true if confirmed
static bool ConfirmDelete(HWND hWnd, LPCTSTR sText, bool bHasRecycleBin) {
	s_hConfirmDeleteHook = ::SetWindowsHookEx(WH_MSGFILTER, ConfirmDeleteHookProc, NULL, ::GetCurrentThreadId());
	int nResult = ::MessageBox(hWnd, sText, CNLS::GetString(_T("Confirm")), MB_OKCANCEL | MB_DEFBUTTON1 | (bHasRecycleBin ? MB_ICONQUESTION : MB_ICONWARNING));
	if (s_hConfirmDeleteHook != NULL) {
		::UnhookWindowsHookEx(s_hConfirmDeleteHook);
		s_hConfirmDeleteHook = NULL;
	}
	return nResult == IDOK;
}

static CImageProcessingParams _SetLandscapeModeParams(bool bLandscapeMode, const CImageProcessingParams& params) {
	if (bLandscapeMode) {
		return CSettingsProvider::This().LandscapeModeParams(params);
	} else {
		return params;
	}
}

// Sets the processing flags according to the landscape enhancement mode
static EProcessingFlags _SetLandscapeModeFlags(EProcessingFlags eFlags) {
	if (GetProcessingFlag(eFlags, PFLAG_LandscapeMode)) {
		eFlags = SetProcessingFlag(eFlags, PFLAG_AutoContrast, true);
		eFlags = SetProcessingFlag(eFlags, PFLAG_LDC, true);
		return eFlags;
	} else {
		return eFlags;
	}
}

//////////////////////////////////////////////////////////////////////////////////////////////
// Public
//////////////////////////////////////////////////////////////////////////////////////////////

CMainDlg::CMainDlg(bool bForceFullScreen) {
	CSettingsProvider& sp = CSettingsProvider::This();

	StartupTrace::Mark("settings read");
	CResizeFilterCache::This(); // Access before multiple threads are created

	// Read the string table for the requested language if one is present
	CNLS::ReadStringTable(CNLS::GetStringTableFileName(sp.Language()));
	Ocr::SetPreferredLanguage(sp.OcrLanguage());

	StartupTrace::Mark("strings read");
	m_bLandscapeMode = sp.LandscapeMode();
	m_pImageProcParams = new CImageProcessingParams(GetDefaultProcessingParams());
	InitFromProcessingFlags(GetDefaultProcessingFlags(m_bLandscapeMode), m_bHQResampling, m_bAutoContrast, m_bAutoContrastSection, m_bLDC, m_bLandscapeMode);

	// Initialize second parameter set using hard coded values, turning off all corrections except sharpening
	m_pImageProcParams2 = new CImageProcessingParams(GetNoProcessingParams()); 
	m_eProcessingFlags2 = PFLAG_HighQualityResampling;

	m_pImageProcParamsKept = new CImageProcessingParams();
	m_eProcessingFlagsKept = PFLAG_HighQualityResampling;
	m_dZoomKept = -1;
	m_offsetKept = CPoint(0, 0);
	m_bCurrentImageInParamDB = false;
	m_bCurrentImageIsSpecialProcessing = false;
	m_dCurrentInitialLightenShadows = -1;

	m_bDefaultSelectionMode = sp.DefaultSelectionMode();
	m_bShowFileName = sp.ShowFileName();
	m_bKeepParams = sp.KeepParams();
	m_eAutoZoomModeWindowed = sp.AutoZoomMode();
	m_eAutoZoomModeFullscreen = sp.AutoZoomModeFullscreen();

	m_eTransitionEffect = sp.SlideShowTransitionEffect();
	m_nTransitionTime = sp.SlideShowEffectTimeMs();

	CHistogramCorr::SetContrastCorrectionStrength((float)sp.AutoContrastAmount());
	CHistogramCorr::SetBrightnessCorrectionStrength((float)sp.AutoBrightnessAmount());

	m_pFileList = NULL;
	m_pJPEGProvider = NULL;
	m_pCurrentImage = NULL;
	m_bOutOfMemoryLastImage = false;
	m_bExceptionErrorLastImage = false;
	m_nLastLoadError = HelpersGUI::FileLoad_Ok;

	m_dMovieFPS = 1.0;
	m_nAutoStartSlideShow = false;
	m_eForcedSorting = Helpers::FS_Undefined;

	m_eProcFlagsBeforeMovie = PFLAG_None;
	m_nRotation = 0;
	m_nUserRotation = 0;
	m_dZoomAtResizeStart = 1.0;
	m_bZoomMode = false;
	m_bZoomModeOnLeftMouse = false;
	m_bUserZoom = false;
	m_bUserPan = false;
	m_bMovieMode = false;
	m_bProcFlagsTouched = false;
	m_bInTrackPopupMenu = false;
	m_bResizeForNewImage = false;
	m_dZoom = -1.0;
	m_dRealizedZoom = -1.0;
	m_dZoomMult = -1.0;
	m_bDragging = false;
	m_bDoDragging = false;
	m_offsets = CPoint(0, 0);
	m_DIBOffsets = CPoint(0, 0);
	m_nCapturedX = m_nCapturedY = 0;
	m_nMouseX = m_nMouseY = 0;
	m_bAutoFitWndToImage = sp.DefaultWndToImage();
	m_bFullScreenMode = bForceFullScreen || (sp.ShowFullScreen() && !sp.AutoFullScreen());
	m_bLockPaint = true;
	m_nCurrentTimeout = 0;
	m_startMouse.x = m_startMouse.y = -1;
	m_virtualImageSize = CSize(-1, -1);
	m_bInZooming = false;
	m_bTemporaryLowQ = false;
	m_bShowZoomFactor = false;
	m_bSpanVirtualDesktop = false;
	m_bPanMouseCursorSet = false;
	m_nGestureStartDistance = 0;
	m_dGestureStartZoom = 1.0;
	m_ptGesturePanLast = CPoint(0, 0);
	m_bGesturePanActive = false;
	m_nWheelNavAccum = 0;
	m_dwLastWheelTick = 0;
	m_storedWindowPlacement.length = sizeof(WINDOWPLACEMENT);
	m_nMonitor = 0;
	m_monitorRect = CRect(0, 0, 0, 0);
	m_windowRectOnClose = CRect(0, 0, 0, 0);
	m_bMouseOn = false;
	m_bKeepParametersBeforeAnimation = false;
	m_bIsAnimationPlaying = false;
	m_dAnimationSpeed = 1.0;
	m_nLastAnimationOffset = 0;
	m_nExpectedNextAnimationTickCount = 0;
	m_bUseLosslessWEBP = false;
	m_isBeforeFileSelected = true;
	m_dLastImageDisplayTime = 0.0;
	m_isUserFitToScreen = false;
	m_autoZoomFitToScreen = Helpers::ZM_FillScreen;
	m_bWindowBorderless = sp.WindowBorderlessOnStartup();  // unlike AlwaysOnTop, this is set early on initialize as it affects calculations of the window size, position, etc
	m_bAlwaysOnTop = false;  // default normal window.  this will be set to true when AlwaysOnTop is toggled if set to startup in INI
	m_bSelectZoom = false;  // this value is set when LButtonDown happens, to be read by LButtonUp

	m_pPanelMgr = new CPanelMgr();
	m_pZoomNavigatorCtl = NULL;
	m_pEXIFDisplayCtl = NULL;
	m_pWndButtonPanelCtl = NULL;
	m_pInfoButtonPanelCtl = NULL;
	m_pRotationPanelCtl = NULL;
	m_pTiltCorrectionPanelCtl = NULL;
	m_pUnsharpMaskPanelCtl = NULL;
	m_pImageProcPanelCtl = NULL;
	m_pNavPanelCtl = NULL;
	m_pCropCtl = new CCropCtl(this);
	m_pKeyMap = new CKeyMap(); // routine to load the keymap, it's not as simple as just loading one file anymore, but all logic handled by CKeyMap
	StartupTrace::Mark("keymap read");
	m_pPrintImage = new CPrintImage(CSettingsProvider::This().PrintMargin(), CSettingsProvider::This().DefaultPrintWidth());
	m_pHelpDlg = NULL;
	m_pChrome = NULL;
	m_pAnnotations = new CAnnotations();
	m_pStartScreen = NULL;
	m_bStartScreen = false;
	m_pFolderGrid = NULL;
	m_bRecordRecent = false;
	m_bZoomAnimation = m_bZoomFrame = m_bZoomAnimToMouse = m_bZoomAnimAdjust = false;
	m_dZoomFrom = m_dZoomTo = 1.0;
	m_nZoomAnimStart = 0;
	m_pZoomAnimImage = NULL;
	m_pAnnotations->SetTool(CAnnotations::TOOL_NONE); // the draw tab can be open at the start, clicks must not draw then
	m_nRating = -1;
	m_nRatingGeneration = 0;
	m_bCropTool = false;
	m_bUpdateCheckRunning = false;
	m_bPickColor = false;
	m_bTextLayer = m_bSelectingText = false;
	m_nTextStart = m_nTextEnd = -1;
	m_nGestureStartDistance = 0;
	m_dGestureStartZoom = 1.0;
	m_bDragOutPending = false;
	m_bTransparencySaved = false;
	m_nSavedChangeCount = 0;
	m_bEditPending = false;
	m_bUndoing = false;
	m_nCommandDepth = 0;
	m_nCropModeCommand = IDM_CROPMODE_FREE;
	m_nRunningConversions = 0;
	m_bCompareMode = false;
	m_dCompareSplit = 0.5;
	m_bDraggingCompareSplit = false;
}

CMainDlg::~CMainDlg() {
	delete m_pFolderGrid;
	delete m_pStartScreen;
	delete m_pChrome;
	delete m_pAnnotations;
	delete m_pDirectoryWatcher;
	delete m_pFileList;
	if (m_pJPEGProvider != NULL) delete m_pJPEGProvider;
	delete m_pImageProcParams;
	delete m_pImageProcParamsKept;
	delete m_pZoomNavigatorCtl;
	delete m_pCropCtl;
	delete m_pPanelMgr; // this will delete all panel controllers and all panels
	delete m_pKeyMap;
}

void CMainDlg::SetStartupInfo(LPCTSTR sStartupFile, int nAutostartSlideShow, Helpers::ESorting eSorting, Helpers::ETransitionEffect eEffect, 
	int nTransitionTime, bool bAutoExit, int nDisplayMonitor) { 
	m_sStartupFile = sStartupFile; m_nAutoStartSlideShow = nAutostartSlideShow; m_eForcedSorting = eSorting;
	if (m_sStartupFile.IsEmpty() && CSettingsProvider::This().OpenLastImage() && CSettingsProvider::This().RememberRecentFiles()) {
		m_sStartupFile = CStartScreen::GetLastOpened(); // OpenLastImage: the photo viewed last instead of the start screen
	}
	m_bRecordRecent = !m_sStartupFile.IsEmpty();
	m_bAutoExit = bAutoExit;
	if ((int)eEffect >= 0) m_eTransitionEffect = eEffect;
	if (nTransitionTime > 0) m_nTransitionTime = nTransitionTime;
	if (nDisplayMonitor >= 0) CSettingsProvider::This().SetMonitorOverride(nDisplayMonitor);
}

LRESULT CMainDlg::OnInitDialog(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/) {	
	StartupTrace::Mark("OnInitDialog");
	StartupTrace::HookMessages();
	// The main image canvas has no text inputs; detaching IME avoids ~11 ms WM_IME_SYSTEM startup overhead
	// while keeping IME fully active in child/modal dialogs (Command Palette, Settings, Add Text).
	::ImmAssociateContext(m_hWnd, NULL);
	UpdateWindowTitle();

	// set the scaling of the screen (DPI) compared to 96 DPI (design value)
	CPaintDC dc(this->m_hWnd);
	HelpersGUI::ScreenScaling = ::GetDeviceCaps(dc, LOGPIXELSX)/96.0f;

	::SetClassLongPtr(m_hWnd, GCLP_HCURSOR, NULL);

	// toolbar, status bar and side panel, must exist before the window size is calculated
	m_pChrome = new CWindowChrome(this);

	StartupTrace::Mark("chrome created");
	m_pDirectoryWatcher = new CDirectoryWatcher(m_hWnd);

	// determine the monitor rectangle and client rectangle
	CSettingsProvider& sp = CSettingsProvider::This();
	m_nMonitor = sp.DisplayMonitor();
	m_monitorRect = CMultiMonitorSupport::GetMonitorRect(m_nMonitor);
	// move to correct monitor - but no redraw as Windows does not like that this early
	::SetWindowPos(m_hWnd, HWND_TOP, m_monitorRect.left, m_monitorRect.top, m_monitorRect.Width(), m_monitorRect.Height(),
		SWP_NOZORDER | SWP_NOCOPYBITS | SWP_NOACTIVATE | SWP_NOREDRAW);
	m_clientRect = m_bFullScreenMode ? m_monitorRect : CMultiMonitorSupport::GetDefaultClientRectInWindowMode(sp.AutoFullScreen());

	// Create worker pool & JPEGProvider early and kick off startup file decode in parallel with panel creation and folder scan
	CProcessingThreadPool::This().CreateThreadPoolThreads();
	m_pJPEGProvider = new CJPEGProvider(m_hWnd, ComputeDecodeThreadCount(), READ_AHEAD_BUFFERS);
	if (!m_sStartupFile.IsEmpty()) {
		DWORD dwAttr = ::GetFileAttributes(m_sStartupFile);
		if (dwAttr != INVALID_FILE_ATTRIBUTES && (dwAttr & FILE_ATTRIBUTE_DIRECTORY) == 0) {
			LPCTSTR sExt = ::PathFindExtension(m_sStartupFile);
			if (sExt == NULL || (_tcsicmp(sExt, _T(".txt")) != 0 && _tcsicmp(sExt, _T(".lst")) != 0)) {
				TCHAR szFull[MAX_PATH * 2] = { 0 };
				if (::GetFullPathName(m_sStartupFile, MAX_PATH * 2, szFull, NULL) > 0) {
					m_pJPEGProvider->PrefetchStartupFile(szFull, CreateProcessParams(!m_bFullScreenMode));
				}
			}
		}
	}

	// Create image processing panel at bottom of screen
	m_pImageProcPanelCtl = new CImageProcPanelCtl(this, m_pImageProcParams, &m_bLDC, &m_bAutoContrast);
	m_pPanelMgr->AddPanelController(m_pImageProcPanelCtl);

	// Create EXIF display panel
	m_pEXIFDisplayCtl = new CEXIFDisplayCtl(this, m_pImageProcPanelCtl->GetPanel());
	m_pPanelMgr->AddPanelController(m_pEXIFDisplayCtl);

	// Create unsharp mask panel
	m_pUnsharpMaskPanelCtl = new CUnsharpMaskPanelCtl(this, m_pImageProcPanelCtl->GetPanel());
	m_pPanelMgr->AddPanelController(m_pUnsharpMaskPanelCtl);

	// Create rotation panel
	m_pRotationPanelCtl = new CRotationPanelCtl(this, m_pImageProcPanelCtl->GetPanel());
	m_pPanelMgr->AddPanelController(m_pRotationPanelCtl);

	// Create perspective correction panel
	m_pTiltCorrectionPanelCtl = new CTiltCorrectionPanelCtl(this, m_pImageProcPanelCtl->GetPanel());
	m_pPanelMgr->AddPanelController(m_pTiltCorrectionPanelCtl);

	// Create navigation panel
	m_pNavPanelCtl = new CNavigationPanelCtl(this, m_pImageProcPanelCtl->GetPanel(), &m_bFullScreenMode);
	m_pPanelMgr->AddPanelController(m_pNavPanelCtl);

	// Create window button panel (on top, right)
	m_pWndButtonPanelCtl = new CWndButtonPanelCtl(this, m_pImageProcPanelCtl->GetPanel());
	m_pPanelMgr->AddPanelController(m_pWndButtonPanelCtl);

	// Create info button panel (on top, left)
	m_pInfoButtonPanelCtl = new CInfoButtonPanelCtl(this, m_pImageProcPanelCtl->GetPanel());
	m_pPanelMgr->AddPanelController(m_pInfoButtonPanelCtl);

	// Create zoom navigator
	m_pZoomNavigatorCtl = new CZoomNavigatorCtl(this, m_pImageProcPanelCtl->GetPanel(), m_pNavPanelCtl->GetPanel());

	StartupTrace::Mark("panels created");
	// set icons (for toolbar)
	HICON hIcon = (HICON)::LoadImage(_Module.GetResourceInstance(), MAKEINTRESOURCE(IDR_MAINFRAME), 
		IMAGE_ICON, ::GetSystemMetrics(SM_CXICON), ::GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR | LR_SHARED);
	SetIcon(hIcon, TRUE);
	HICON hIconSmall = (HICON)::LoadImage(_Module.GetResourceInstance(), MAKEINTRESOURCE(IDR_MAINFRAME), 
		IMAGE_ICON, ::GetSystemMetrics(SM_CXSMICON), ::GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR | LR_SHARED);
	SetIcon(hIconSmall, FALSE);

	// turn on/off mouse coursor
	m_bMouseOn = !m_bFullScreenMode;
	::ShowCursor(m_bMouseOn);

	// intitialize list of files to show with startup file (and folder)
	m_pFileList = new CFileList(m_sStartupFile, *m_pDirectoryWatcher,
		(m_eForcedSorting == Helpers::FS_Undefined) ? sp.Sorting() : m_eForcedSorting, sp.IsSortedAscending(), sp.WrapAroundFolder(),
		0, m_eForcedSorting != Helpers::FS_Undefined);
	m_pFileList->SetNavigationMode(sp.Navigation());

	StartupTrace::Mark("file list read");
	// request first image (already decoding in background if prefetched above) - do no processing yet if not in fullscreen mode
	m_pCurrentImage = m_pJPEGProvider->RequestImage(m_pFileList, CJPEGProvider::FORWARD,
		m_pFileList->Current(), 0, CreateProcessParams(!m_bFullScreenMode), m_bOutOfMemoryLastImage, m_bExceptionErrorLastImage);
	StartupTrace::Mark("image requested");
	if (m_pCurrentImage != NULL && m_pCurrentImage->IsAnimation()) {
		StartAnimation();
	}
	m_nLastLoadError = GetLoadErrorAfterOpenFile();
	CheckIfApplyAutoFitWndToImage(true);
	AfterNewImageLoaded(true, true, false); // synchronize to per image parameters

	StartupTrace::Mark("AfterNewImageLoaded");
	if (!m_bFullScreenMode) {
		// Window mode, set correct window size
		SetCurrentWindowStyle();
		if (!IsAdjustWindowToImage()) {
			CRect windowRect = CMultiMonitorSupport::GetDefaultWindowRect();
			this->SetWindowPos(HWND_TOP, windowRect.left, windowRect.top, windowRect.Width(), windowRect.Height(), SWP_NOZORDER | SWP_NOCOPYBITS);
		} else {
			AdjustWindowToImage(true);
		}
		if (sp.DefaultMaximized()) {
			this->ShowWindow(SW_MAXIMIZE);
		}
	} else {
		PrefetchDIB(m_monitorRect);
		SetWindowLong(GWL_STYLE, WS_VISIBLE);
		SetWindowPos(HWND_TOP, &m_monitorRect, SWP_NOZORDER);
		SetWindowPos(NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOCOPYBITS | SWP_FRAMECHANGED);
	}

	if (CSettingsProvider::This().WindowAlwaysOnTopOnStartup()) {
		// if set by default for startup ... it is false by default, toggle = true
		ToggleAlwaysOnTop();
	}

	StartupTrace::Mark("window sized");
	m_isBeforeFileSelected = m_sStartupFile.IsEmpty();
	if (CSettingsProvider::This().ShowStartScreen() && m_pChrome->IsEnabled() && m_sStartupFile.IsEmpty()) {
		m_pStartScreen = new CStartScreen(m_hWnd);
		m_pStartScreen->SetPinShortcut(m_pKeyMap->GetKeyStringForCommand(IDM_PIN_TO_START));
		m_pStartScreen->Reload();
		// without an image the window is small, the gallery gets a large window (it adapts to the image when one is opened)
		if (!m_bFullScreenMode && !IsZoomed()) {
			MONITORINFO monitorInfo = { sizeof(MONITORINFO) };
			::GetMonitorInfo(::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitorInfo);
			CRect work(monitorInfo.rcWork), window;
			GetWindowRect(&window);
			int nWidth = max(window.Width(), min(work.Width() * 8 / 10, HelpersGUI::ScaleToScreen(1440)));
			int nHeight = max(window.Height(), min(work.Height() * 85 / 100, HelpersGUI::ScaleToScreen(940)));
			if (nWidth != window.Width() || nHeight != window.Height()) {
				SetWindowPos(NULL, work.left + (work.Width() - nWidth) / 2, work.top + (work.Height() - nHeight) / 2, nWidth, nHeight, SWP_NOZORDER | SWP_NOACTIVATE);
			}
		}
	}

	StartupTrace::Mark("start screen");
	if (m_nAutoStartSlideShow > 0) {
		StartMovieMode(1.0 / m_nAutoStartSlideShow);
	}

	if (!m_bFullScreenMode) {
		m_pChrome->UpdateFrame();
	}
	// Keep paint locked across SetWindowPos / UpdateFrame so OnNCPaint/OnNCActivate do not paint GDI+ chrome 3x before the first photo frame
	m_bLockPaint = false;

	// A large photo is shown first with the fast resampling, the high quality version follows right after it.
	// The high quality downsampling of a 24 MP photo takes ~90 ms, the user sees the photo that much earlier.
	if (m_pCurrentImage != NULL && m_bHQResampling && !m_pCurrentImage->IsAnimation() &&
		(__int64)m_pCurrentImage->OrigWidth() * m_pCurrentImage->OrigHeight() > 4 * (__int64)m_clientRect.Width() * m_clientRect.Height()) {
		StartLowQTimer(1);
	}

	this->Invalidate(FALSE);
	if (m_pCurrentImage != NULL) {
		// Flush the first photo frame synchronously before entering the message loop so LowQ never races with WM_TIMER
		this->UpdateWindow();
	}

	this->DragAcceptFiles();
	::SetProp(m_hWnd, MAIN_WINDOW_PROP, (HANDLE)1); // found by a second instance (single instance mode)
	StartupTrace::Mark("OnInitDialog end");

	return TRUE;
}

LRESULT CMainDlg::OnPaint(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/)
{
	static bool s_bFirst = true;
	static int s_nTracedPaints = 0;
	if (s_nTracedPaints < 3) StartupTrace::Mark("OnPaint begin");

	if (m_bLockPaint) {
		return 0;
	}

	// On first paint show 'Open File' dialog if no file passed on command line
	bool bFirstPaint = s_bFirst;
	if (s_bFirst) {
		s_bFirst = false;
		if (m_sStartupFile.IsEmpty()) {
			// the start screen replaces the file open dialog
			if (CSettingsProvider::This().SkipFileOpenDialogOnStartup() || m_pStartScreen != NULL)
				m_isBeforeFileSelected = false;
			else {
				OpenFileWithDialog(true, true);
				Invalidate(TRUE);
			}
		}
	}

	CPaintDC dc(m_hWnd);
	m_dRealizedZoom = 1.0;

	this->GetClientRect(&m_clientRect);
	if (IsFolderGridActive()) {
		m_pFolderGrid->Paint(dc.m_hDC, m_clientRect);
		if (bFirstPaint) m_pChrome->Paint();
		return 0;
	}
	if (IsStartScreenActive()) {
		m_pStartScreen->Paint(dc.m_hDC, m_clientRect);
		if (bFirstPaint) m_pChrome->Paint();
		return 0;
	}
	CRect imageProcessingArea = m_pImageProcPanelCtl->PanelRect();
	CRectF visRectZoomNavigator(0.0f, 0.0f, 1.0f, 1.0f);
	CBrush backBrush;
	backBrush.CreateSolidBrush(CSettingsProvider::This().ColorBackground());

#ifdef DEBUG
	CString a; a.Format(_T("client rect w/h pix: %d %d = %d\n"), m_clientRect.Width(), m_clientRect.Height(), m_clientRect.Width() * m_clientRect.Height());
	//::OutputDebugString(a);
#endif

	std::list<CRect> excludedClippingRects;

	// Panels are handled over memory DCs to eliminate flickering
	CPaintMemDCMgr memDCMgr(dc);

	if (m_pCurrentImage == NULL) {
		m_pPanelMgr->OnPrePaint(dc);
		m_pPanelMgr->PrepareMemDCMgr(memDCMgr, excludedClippingRects);
		memDCMgr.ExcludeFromClippingRegion(dc, excludedClippingRects);
		dc.FillRect(&m_clientRect, backBrush);
	} else {
		// do this as very first - may changes size of image
		m_pCurrentImage->VerifyRotation(CRotationParams(m_pCurrentImage->GetRotationParams(), m_nRotation));

		// Find out zoom multiplier if not yet known
		if (m_dZoomMult < 0.0) {
			m_dZoomMult = GetZoomMultiplier(m_pCurrentImage, m_clientRect);
		}

		// find out the new vitual image size and the size of the bitmap to request
		CSize newSize = Helpers::GetVirtualImageSize(m_pCurrentImage->OrigSize(),
			m_clientRect.Size(), IsAdjustWindowToImage() ? Helpers::ZM_FitToScreenNoZoom : 
			   (m_isUserFitToScreen ? m_autoZoomFitToScreen : GetAutoZoomMode()), m_dZoom);
		m_virtualImageSize = newSize;
		m_dRealizedZoom = (double)newSize.cx / m_pCurrentImage->OrigSize().cx;
		CPoint unlimitedOffsets = m_offsets;
		m_offsets = Helpers::LimitOffsets(m_offsets, m_clientRect.Size(), newSize);
		m_DIBOffsets = m_bZoomMode ? (unlimitedOffsets - m_offsets) : CPoint(0, 0);

		// Clip to client rectangle and request the DIB
		CSize clippedSize(min(m_clientRect.Width(), newSize.cx), min(m_clientRect.Height(), newSize.cy));
		CPoint offsetsInImage = m_pCurrentImage->ConvertOffset(newSize, clippedSize, m_offsets);

		void* pDIBData;
		if (m_pUnsharpMaskPanelCtl->IsVisible()) {
			pDIBData = m_pUnsharpMaskPanelCtl->GetUSMDIBForPreview(clippedSize, offsetsInImage, 
				*m_pImageProcParams, CreateProcessingFlags(m_bHQResampling && !m_bTemporaryLowQ && !m_bZoomMode, m_bAutoContrast, m_bAutoContrastSection, m_bLDC, false, m_bLandscapeMode));
		} else if (m_pRotationPanelCtl->IsVisible()) {
			pDIBData = m_pRotationPanelCtl->GetDIBForPreview(newSize, clippedSize, offsetsInImage, 
				*m_pImageProcParams, CreateProcessingFlags(false, m_bAutoContrast, m_bAutoContrastSection, m_bLDC, false, m_bLandscapeMode));
		} else if (m_pTiltCorrectionPanelCtl->IsVisible()) {
			pDIBData = m_pTiltCorrectionPanelCtl->GetDIBForPreview(newSize, clippedSize, offsetsInImage, 
				*m_pImageProcParams, CreateProcessingFlags(false, m_bAutoContrast, m_bAutoContrastSection, m_bLDC, false, m_bLandscapeMode));
		} else {
			pDIBData = m_pCurrentImage->GetDIB(newSize, clippedSize, offsetsInImage,
				*m_pImageProcParams,
				CreateProcessingFlags(m_bHQResampling && !m_bTemporaryLowQ && !m_bZoomMode, m_bAutoContrast, m_bAutoContrastSection, m_bLDC, false, m_bLandscapeMode));
			if (m_bCompareMode && pDIBData != NULL) {
				pDIBData = ComposeCompareDIB(pDIBData, clippedSize);
			}
		}

		// Zoom navigator - check if visible and create exclusion rectangle
		if (m_pZoomNavigatorCtl->IsVisible()) {
			visRectZoomNavigator = m_pZoomNavigatorCtl->GetVisibleRect(newSize, clippedSize, offsetsInImage);
			excludedClippingRects.push_back(m_pZoomNavigatorCtl->PanelRect());
		}

		m_pPanelMgr->OnPrePaint(dc);
		m_pPanelMgr->PrepareMemDCMgr(memDCMgr, excludedClippingRects);
		memDCMgr.ExcludeFromClippingRegion(dc, excludedClippingRects);

		// Paint the DIB
		if (pDIBData != NULL) {
			BITMAPINFO bmInfo{ 0 };
			CPoint ptDIBStart = HelpersGUI::DrawDIB32bppWithBlackBorders(dc, bmInfo, pDIBData, backBrush, m_clientRect, clippedSize, m_DIBOffsets);
			// The DIB is also blitted into the memory DCs of the panels
			memDCMgr.BlitImageToMemDC(pDIBData, &bmInfo, ptDIBStart, m_pNavPanelCtl->CurrentBlendingFactor());
		}
		if (m_bZoomMode) m_offsets = unlimitedOffsets;
	}

	// Restore the old clipping region by adding the excluded rectangles again
	memDCMgr.IncludeIntoClippingRegion(dc, excludedClippingRects);

	// paint zoom navigator
	CTrapezoid trapezoid = m_pTiltCorrectionPanelCtl->IsVisible() ? m_pTiltCorrectionPanelCtl->GetCurrentTrapezoid(CZoomNavigator::GetNavigatorRect(m_pCurrentImage, m_pImageProcPanelCtl->PanelRect(), m_pNavPanelCtl->PanelRect()).Size()) : CTrapezoid();
	m_pZoomNavigatorCtl->OnPaint(dc, visRectZoomNavigator, m_pImageProcParams,
		CreateProcessingFlags(!m_pRotationPanelCtl->IsVisible() && !m_pTiltCorrectionPanelCtl->IsVisible(), m_bAutoContrast, false, m_bLDC, false, m_bLandscapeMode), 
		m_pRotationPanelCtl->IsVisible() ? m_pRotationPanelCtl->GetLQRotationAngle() : 0.0, 
		m_pTiltCorrectionPanelCtl->IsVisible() ? &trapezoid : NULL);

	// Display file name if enabled
	DisplayFileName(imageProcessingArea, dc, m_dRealizedZoom);

	// Display errors and warnings
	DisplayErrors(m_pCurrentImage, m_clientRect, dc);

	// Now blit the memory DCs of the panels to the screen
	memDCMgr.PaintMemDCToScreen();

	// Show timing info if requested
	if (SHOW_TIMING_INFO && m_pCurrentImage != NULL) {
		TCHAR buff[256];
		_stprintf_s(buff, 256, _T("Loading: %.2f ms, Last op: %.2f ms, Last resize: %s, Last sharpen: %.2f ms"), m_pCurrentImage->GetLoadTickCount(), 
			m_pCurrentImage->LastOpTickCount(), CBasicProcessing::TimingInfo(), m_pCurrentImage->GetUnsharpMaskTickCount());
		dc.SetTextColor(RGB(255, 255, 255));
		dc.SetBkMode(OPAQUE);
		dc.TextOut(5, 5, buff);
		dc.SetBkMode(TRANSPARENT);
	}

	// Show current zoom factor
	if (m_bInZooming || m_bShowZoomFactor) {
		TCHAR buff[32];
		_stprintf_s(buff, 32, _T("%d %%"), int(m_dZoom*100 + 0.5));
		dc.SetTextColor(CSettingsProvider::This().ColorGUI());
		HelpersGUI::SelectDefaultFileNameFont(dc);
		HelpersGUI::DrawTextBordered(dc, buff, GetZoomTextRect(imageProcessingArea), DT_RIGHT);
	}

	// let crop controller and panels paint its stuff
	m_pCropCtl->OnPaint(dc);
	if (m_pCurrentImage != NULL && !m_pAnnotations->IsEmpty()) {
		PaintAnnotations(dc);
	}
	if (m_pCurrentImage != NULL && m_bTextLayer) {
		PaintTextLayer(dc);
	}
	if (m_bCompareMode && m_pCurrentImage != NULL) {
		PaintCompareSplit(dc);
	}
	m_pPanelMgr->OnPostPaint(dc);

	SetCursorForMoveSection();

	// status bar and side panel show information about the image that may have changed
	if (s_nTracedPaints < 3) { s_nTracedPaints++; StartupTrace::Mark(m_pCurrentImage != NULL ? "OnPaint end (image)" : "OnPaint end (no image)"); }
	if (!m_bDoDragging && !m_bDraggingCompareSplit) {
		m_pChrome->Paint();
	}

	return 0;
}

void CMainDlg::PaintToDC(CDC& dc) {
	COLORREF backColor = CSettingsProvider::This().ColorBackground();
	if (backColor == 0)
		backColor = RGB(0, 0, 1); // these f**ing nVidia drivers have a bug when blending pure black
	CBrush backBrush;
	backBrush.CreateSolidBrush(backColor);
	m_dRealizedZoom = 1.0;

	CJPEGImage* pCurrentImage = GetCurrentImage();
	if (pCurrentImage == NULL) {
		dc.FillRect(&m_clientRect, backBrush);
	} else {
		// do this as very first - may changes size of image
		pCurrentImage->VerifyRotation(CRotationParams(pCurrentImage->GetRotationParams(), GetRotation()));

		// find out the new virtual image size and the size of the bitmap to request
		double dZoom = m_dZoom;
		CSize newSize = Helpers::GetVirtualImageSize(pCurrentImage->OrigSize(), m_clientRect.Size(), GetAutoZoomMode(), dZoom);
		CPoint offsets = Helpers::LimitOffsets(GetOffsets(), m_clientRect.Size(), newSize);
		m_dRealizedZoom = (double)newSize.cx / m_pCurrentImage->OrigSize().cx;

		// Clip to client rectangle and request the DIB
		CSize clippedSize(min(m_clientRect.Width(), newSize.cx), min(m_clientRect.Height(), newSize.cy));
		CPoint offsetsInImage = pCurrentImage->ConvertOffset(newSize, clippedSize, offsets);

		void* pDIBData = pCurrentImage->GetDIB(newSize, clippedSize, offsetsInImage, 
				*GetImageProcessingParams(),
				CreateDefaultProcessingFlags());
		if (pDIBData != NULL) {
			BITMAPINFO bmInfo{ 0 };
			CPoint ptDIBStart = HelpersGUI::DrawDIB32bppWithBlackBorders(dc, bmInfo, pDIBData, backBrush, m_clientRect, clippedSize, CPoint(0, 0));
		}

		CRect imageProcessingArea = m_pImageProcPanelCtl->PanelRect();

		if (m_pEXIFDisplayCtl->IsVisible()) {
			m_pEXIFDisplayCtl->OnPrePaintMainDlg(dc);
			BlendBlackRect(dc, *m_pEXIFDisplayCtl->GetPanel(), 0.5f); 
			m_pEXIFDisplayCtl->OnPaintPanel(dc, CPoint(0, 0));
		}

		DisplayFileName(imageProcessingArea, dc, m_dRealizedZoom);
		DisplayErrors(pCurrentImage, m_clientRect, dc);
	}
}

void CMainDlg::BlendBlackRect(CDC & targetDC, CPanel& panel, float fBlendFactor) {
	CRect rc = panel.PanelRect();
	int nW = rc.Width(), nH = rc.Height();
	if (nW <= 0 || nH <= 0) return;
	if (!CSettingsProvider::This().ClassicUI()) {
		Gdiplus::Graphics g(targetDC.m_hDC);
		g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
		float scale = (float)max(1.0, HelpersGUI::ScreenScaling);
		BYTE alpha = (BYTE)min(238, max(190, (int)(fBlendFactor * 255.0f + 50.0f)));
		const DarkUI::CPalette& pal = DarkUI::Colors();
		COLORREF fill = DarkUI::IsDark() ? RGB(22, 22, 26) : RGB(28, 30, 36);
		COLORREF border = UIGraphics::BlendColor(fill, pal.Text, DarkUI::IsDark() ? 0.22f : 0.0f);
		if (!DarkUI::IsDark()) border = RGB(120, 126, 138);
		float radius = min(12.0f * scale, min((float)nW, (float)nH) * 0.45f);
		UIGraphics::FillRoundRect(g, rc, fill, radius, border, max(1.0f, scale), alpha, 110);
		return;
	}
	CDC memDCPanel;
	memDCPanel.CreateCompatibleDC(targetDC);
	CBitmap bitmapPanel;
	bitmapPanel.CreateCompatibleBitmap(targetDC, nW, nH);
	HBITMAP hOldBmp = memDCPanel.SelectBitmap(bitmapPanel);
	memDCPanel.FillSolidRect(0, 0, nW, nH, RGB(0, 0, 1)); // nVidia workaround: blending pure black has a bug
	
	BLENDFUNCTION blendFunc{ 0 };
	blendFunc.BlendOp = AC_SRC_OVER;
	blendFunc.SourceConstantAlpha = (unsigned char)(fBlendFactor*255 + 0.5f);
	blendFunc.AlphaFormat = 0;
	targetDC.AlphaBlend(rc.left, rc.top, nW, nH, memDCPanel, 0, 0, nW, nH, blendFunc);
	memDCPanel.SelectBitmap(hOldBmp);
}

void CMainDlg::DisplayErrors(CJPEGImage* pCurrentImage, const CRect& clientRect, CDC& dc) {
	dc.SetTextColor(CSettingsProvider::This().ColorGUI());
	if (m_sStartupFile.IsEmpty() && m_pCurrentImage == NULL) {
		CRect rectText(0, clientRect.Height()/2 - HelpersGUI::ScaleToScreen(40), clientRect.Width(), clientRect.Height());
		if (m_isBeforeFileSelected) {
			dc.DrawText(CNLS::GetString(_T("Select file to display in 'File Open' dialog")), -1, &rectText, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
		} else {
			dc.DrawText(CString(CNLS::GetString(_T("No image loaded!"))) + _T("\n\n") + CNLS::GetString(_T("Right mouse button: Context menu")) + _T("\nCtrl-V: ") +
				CNLS::GetString(_T("Paste from clipboard")) + _T("\nCtrl-O: ") + CNLS::GetString(_T("Open new image or slideshow file")) + _T("\n\n") +
				CNLS::GetString(_T("Press ESC to exit...")), -1, &rectText, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
	   }
	} else if (pCurrentImage == NULL) {
		HelpersGUI::DrawImageLoadErrorText(dc, clientRect,
			(m_nLastLoadError == HelpersGUI::FileLoad_SlideShowListInvalid) ? m_sStartupFile :
			(m_nLastLoadError == HelpersGUI::FileLoad_NoFilesInDirectory) ? m_pFileList->CurrentDirectory() : CurrentFileName(false),
			m_nLastLoadError,
			(m_bOutOfMemoryLastImage ? HelpersGUI::FileLoad_OutOfMemory : 0) | (m_bExceptionErrorLastImage ? HelpersGUI::FileLoad_ExceptionError : 0));
	}
}

void CMainDlg::DisplayFileName(const CRect& imageProcessingArea, CDC& dc, double realizedZoom) {
	dc.SetBkMode(TRANSPARENT);
	dc.SetTextColor(CSettingsProvider::This().ColorFileName());
	dc.SetBkColor(RGB(0, 0, 0));

	// the status bar shows the file name next to the image instead of over it
	if (m_bShowFileName && !IsStatusBarShown()) {
		HelpersGUI::SelectDefaultFileNameFont(dc);
		CString sFileName = Helpers::GetFileInfoString(CSettingsProvider::This().FileNameFormat(), m_pCurrentImage, m_pFileList, realizedZoom);
		if (!CSettingsProvider::This().ClassicUI() && !sFileName.IsEmpty()) {
			int nMargin = HelpersGUI::ScaleToScreen(12);
			int nPadX = HelpersGUI::ScaleToScreen(12);
			int nPadY = HelpersGUI::ScaleToScreen(5);
			CRect measure(0, 0, max(100, imageProcessingArea.Width() - 2 * nMargin - 2 * nPadX), 0);
			dc.DrawText(sFileName, sFileName.GetLength(), &measure, DT_CALCRECT | DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
			int nPillW = min(imageProcessingArea.Width() - 2 * nMargin, measure.Width() + 2 * nPadX);
			int nPillH = measure.Height() + 2 * nPadY;
			CRect pillRect(imageProcessingArea.left + nMargin, nMargin, imageProcessingArea.left + nMargin + nPillW, nMargin + nPillH);
			{
				Gdiplus::Graphics g(dc.m_hDC);
				g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
				UIGraphics::FillRoundRect(g, pillRect, RGB(20, 20, 24), nPillH * 0.5f, RGB(255, 255, 255), 1.0f, 198, 52);
			}
			CRect textRect = pillRect;
			textRect.DeflateRect(nPadX, 0);
			dc.SetTextColor(RGB(242, 242, 246));
			dc.DrawText(sFileName, sFileName.GetLength(), &textRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
		} else {
			HelpersGUI::DrawTextBordered(dc, sFileName, CRect(HelpersGUI::ScaleToScreen(2) + imageProcessingArea.left, 0, imageProcessingArea.right, HelpersGUI::ScaleToScreen(30)), DT_LEFT);
		}
	}
}

LRESULT CMainDlg::OnSize(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/) {
	bool bKeepFitToScreen = !m_bResizeForNewImage && fabs(m_dZoom - GetZoomFactorForFitToScreen(false, false)) < 0.01;
	this->GetClientRect(&m_clientRect);
	this->Invalidate(FALSE);
	if (m_clientRect.Width() < HelpersGUI::ScaleToScreen(800)) {
		if (m_pImageProcPanelCtl != NULL) m_pImageProcPanelCtl->SetVisible(false);
	}
	if (m_pNavPanelCtl != NULL) {
		m_pNavPanelCtl->AdjustMaximalWidth(m_clientRect.Width() - HelpersGUI::ScaleToScreen(16));
	}
	m_nMouseX = m_nMouseY = -1;

	// keep fit to screen
	if (bKeepFitToScreen) {
		if (fabs(m_dZoom - GetZoomFactorForFitToScreen(false, false)) >= 0.00001) {
			StartLowQTimer(ZOOM_TIMEOUT);
		}
		ResetZoomToFitScreen(false, false, false);
	}
	return 0;
}

LRESULT CMainDlg::OnGetMinMaxInfo(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& /*bHandled*/) {
	if (m_pJPEGProvider != NULL) {
		MINMAXINFO* pMinMaxInfo = (MINMAXINFO*) lParam;
		CSize minimalSize = CSettingsProvider::This().MinimalWindowSize();
		pMinMaxInfo->ptMinTrackSize = CPoint(max(0, minimalSize.cx), max(0, minimalSize.cy));
		return 1;
	} else {
		return 0;
	}
}

LRESULT CMainDlg::OnAnotherInstanceStarted(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& bHandled) {
	bHandled = FALSE;
	COPYDATASTRUCT* pData = (COPYDATASTRUCT*)lParam;
	// WM_COPYDATA can come from any program: only a whole string of characters with an ending 0 and at most the
	// length of a long path is accepted
	const DWORD MAX_PATH_BYTES = 32768 * sizeof(TCHAR);
	if (pData != NULL && pData->dwData == KEY_MAGIC && pData->lpData != NULL && pData->cbData >= sizeof(TCHAR) &&
		pData->cbData <= MAX_PATH_BYTES && pData->cbData % sizeof(TCHAR) == 0 &&
		((LPCTSTR)pData->lpData)[pData->cbData / sizeof(TCHAR) - 1] == 0 &&
		((m_bFullScreenMode && CSettingsProvider::This().SingleFullScreenInstance()) || CSettingsProvider::This().SingleInstance())) {
		CString sFile((LPCTSTR)pData->lpData);
		bHandled = TRUE;
		if (sFile.IsEmpty()) {
			// started again without a file: the window that is already open is brought to the front, nothing else
			return KEY_MAGIC;
		}
		m_sStartupFile = sFile;
		::PostMessage(m_hWnd, WM_LOAD_FILE_ASYNCH, 0, KEY_MAGIC);
		return KEY_MAGIC;
	}
	return 0;
}

LRESULT CMainDlg::OnLoadFileAsynch(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& bHandled) {
	bHandled = lParam == KEY_MAGIC;
	if (lParam == KEY_MAGIC && ::IsWindowEnabled(m_hWnd)) {
		m_pPanelMgr->CancelModalPanel();
		GetNavPanelCtl()->HideNavPanelTemporary(true);
		StopMovieMode();
		StopAnimation();
		MouseOn();
		if (m_sStartupFile.IsEmpty()) {
			OpenFile(false, false);
		} else {
			OpenFile(m_sStartupFile, false);
		}
	}
	return 0;
}

LRESULT CMainDlg::OnClose(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& bHandled) {
	if (!ConfirmDiscardEdits()) {
		bHandled = TRUE;
		return 0;
	}
	GetWindowRect(m_windowRectOnClose);
	bHandled = FALSE;
	return 0;
}

LRESULT CMainDlg::OnLButtonDown(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& /*bHandled*/) {
	if (IsStartScreenActive()) {
		CStartScreen::CResult result = m_pStartScreen->OnClick(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
		if (m_pStartScreen->IsDragging()) {
			this->SetCapture();
			this->Invalidate(FALSE);
		}
		HandleStartScreenAction(result.Action, result.File);
		return 0;
	}
	if (IsFolderGridActive()) {
		bool bCtrl = (::GetKeyState(VK_CONTROL) & 0x8000) != 0, bShift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
		CFolderGrid::EAction eAction = m_pFolderGrid->OnClick(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), bCtrl, bShift);
		if (eAction == CFolderGrid::ACTION_CLOSE) {
			ShowFolderGrid(false);
		} else if (eAction == CFolderGrid::ACTION_BATCH) {
			std::vector<CString> selection = m_pFolderGrid->GetSelection();
			switch (m_pFolderGrid->GetPendingBatchAction()) {
				case CFolderGrid::BATCH_COMPARE: if (selection.size() == 2) CompareWindow::Show(m_hWnd, selection[0], selection[1]); break;
				case CFolderGrid::BATCH_COMBINE_PDF: BatchCombinePdf(selection); break;
				case CFolderGrid::BATCH_RENAME: BatchRename(selection); break;
				case CFolderGrid::BATCH_RECYCLE: BatchRecycle(selection); break;
				default: break;
			}
			this->Invalidate(FALSE);
		} else if (eAction != CFolderGrid::ACTION_NONE) {
			this->Invalidate(FALSE);
		}
		return 0;
	}
	if (m_bPickColor) {
		PickColorAt(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
		return 0;
	}
	if (m_bTextLayer && m_pCurrentImage != NULL) {
		int nWord = TextWordAt(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), false);
		m_nTextStart = m_nTextEnd = nWord;
		Invalidate(FALSE);
		if (nWord >= 0) {
			this->SetCapture();
			m_bSelectingText = true;
			return 0;
		}
		// outside the text the image can be moved as usual
	}
	this->SetCapture();
	bool isCropping = m_pCropCtl->IsCropping();
	CPoint pointClicked(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
	if (IsDrawMode() && !isCropping) {
		float fX = (float)pointClicked.x, fY = (float)pointClicked.y;
		ScreenToImage(fX, fY);
		if (m_pAnnotations->GetTool() == CAnnotations::TOOL_SELECT) {
			int nHandle = m_pAnnotations->HitTestSelection(fX, fY);
			if (nHandle == 0 && m_pAnnotations->SelectAt(fX, fY)) {
				nHandle = 5;
			}
			if (nHandle != 0) {
				PushUndo(false);
				m_pAnnotations->BeginTransform(nHandle, fX, fY);
			} else {
				::ReleaseCapture();
			}
			Invalidate(FALSE);
			m_pChrome->Paint();
			return 0;
		}
		if (m_pAnnotations->GetTool() == CAnnotations::TOOL_REMOVE_COLOR) {
			::ReleaseCapture();
			RemoveColorAt(fX, fY);
			return 0;
		}
		if (m_pAnnotations->GetTool() == CAnnotations::TOOL_TEXT) {
			::ReleaseCapture();
			CString sText;
			if (CAnnotations::AskForText(m_hWnd, CNLS::GetString(_T("Text")), CNLS::GetString(_T("OK")), CNLS::GetString(_T("Cancel")), sText)) {
				PushUndo(false);
				m_pAnnotations->AddText(fX, fY, m_dRealizedZoom, sText);
			}
		} else if (m_pAnnotations->GetTool() == CAnnotations::TOOL_STEP) {
			::ReleaseCapture();
			PushUndo(false);
			m_pAnnotations->AddStep(fX, fY, m_dRealizedZoom);
		} else {
			// pixelation and blur change the pixels, the undo step needs a copy of them
			PushUndo(m_pAnnotations->GetTool() == CAnnotations::TOOL_PIXELATE || m_pAnnotations->GetTool() == CAnnotations::TOOL_BLUR);
			m_pAnnotations->BeginShape(fX, fY, m_dRealizedZoom);
		}
		Invalidate(FALSE);
		m_pChrome->Paint();
		return 0;
	}
	if (m_bCompareMode && !isCropping && IsOnCompareSplit(pointClicked.x)) {
		m_bDraggingCompareSplit = true;
		::SetCursor(::LoadCursor(NULL, IDC_SIZEWE));
		return 0;
	}
	bool bEatenByPanel = isCropping ? false : m_pPanelMgr->OnMouseLButton(MouseEvent_BtnDown, pointClicked.x, pointClicked.y);

	if (!bEatenByPanel) {
		bool bCtrl = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
		bool bShift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;

		bool bDraggingRequired = m_virtualImageSize.cx > m_clientRect.Width() || m_virtualImageSize.cy > m_clientRect.Height();
		bool bHandleByCropping = isCropping || m_pCropCtl->HitHandle(pointClicked.x, pointClicked.y) != CCropCtl::HH_None;
		bool bTransformPanelShown = m_pRotationPanelCtl->IsVisible() || m_pTiltCorrectionPanelCtl->IsVisible();
		if (bHandleByCropping || !m_pZoomNavigatorCtl->OnMouseLButton(MouseEvent_BtnDown, pointClicked.x, pointClicked.y)) {
			if (!m_bZoomModeOnLeftMouse && !bHandleByCropping && HandleMouseButtonByKeymap(VK_LBUTTON)) {
				return 0;
			}
			bool bZoomMode = (bShift || m_bZoomModeOnLeftMouse) && !bCtrl && !bTransformPanelShown && !bHandleByCropping && !m_pUnsharpMaskPanelCtl->IsVisible();
			if (bZoomMode) {
				m_bZoomMode = true;
				m_dStartZoom = m_dZoom;
				m_nCapturedX = m_nMouseX; m_nCapturedY = m_nMouseY;
			} else if ((bCtrl || bHandleByCropping || m_bCropTool || (!bDraggingRequired && m_bDefaultSelectionMode)) && !bTransformPanelShown) {
				// always go into selection/crop when in the right state and CTRL held down, otherwise it depends on the DefaultSelectionMode setting
				m_bSelectZoom = bShift;  // if shift, go into select-to-zoom mode (no crop popup)
				m_pCropCtl->StartCropping(pointClicked.x, pointClicked.y);
			} else if (bDraggingRequired && !bTransformPanelShown) {
				StartDragging(pointClicked.x, pointClicked.y, false);
			} else if (!bTransformPanelShown && m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage()) {
				// the image fits the window, dragging moves the file to other applications as in Windows Photos
				m_bDragOutPending = true;
				m_dragOutStart = pointClicked;
			} 
		}
		SetCursorForMoveSection();
	}

	m_pCropCtl->ResetStartCropOnNextClick();
	return 0;
}

LRESULT CMainDlg::OnLButtonUp(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& /*bHandled*/) {
	m_bDragOutPending = false;
	if (m_bSelectingText) {
		m_bSelectingText = false;
		::ReleaseCapture();
		CopySelectedImageText(false);
		return 0;
	}
	if (IsStartScreenActive() && !m_pChrome->IsDragging()) {
		if (m_pStartScreen->IsDragging()) {
			m_pStartScreen->OnMouseUp();
			::ReleaseCapture();
		}
		return 0;
	}
	if (m_pChrome->IsDragging()) {
		// slider of the side panel, the drag was started in the non-client area
		m_pChrome->EndDrag();
	} else if (m_pAnnotations->IsTransforming()) {
		m_pAnnotations->EndTransform();
		::ReleaseCapture();
		m_pChrome->Paint();
	} else if (m_pAnnotations->IsDrawing()) {
		m_pAnnotations->EndShape();
		CRect effectRect;
		if (m_pAnnotations->TakeLastPixelate(effectRect) && m_pCurrentImage != NULL) {
			void* pPixels = m_pCurrentImage->GetOriginalPixelsForWriting();
			if (pPixels != NULL) {
				int nWidth = m_pCurrentImage->OrigWidth(), nHeight = m_pCurrentImage->OrigHeight();
				CAnnotations::Pixelate((DWORD*)pPixels, nWidth, nHeight, nWidth, effectRect, CAnnotations::GetPixelateBlockSize(nWidth, nHeight));
			}
			m_pImageProcPanelCtl->ShowHideSaveDBButtons();
		} else if (m_pAnnotations->TakeLastBlur(effectRect) && m_pCurrentImage != NULL) {
			void* pPixels = m_pCurrentImage->GetOriginalPixelsForWriting();
			if (pPixels != NULL) {
				int nWidth = m_pCurrentImage->OrigWidth(), nHeight = m_pCurrentImage->OrigHeight();
				CAnnotations::Blur((DWORD*)pPixels, nWidth, nHeight, nWidth, effectRect, CAnnotations::GetPixelateBlockSize(nWidth, nHeight));
			}
			m_pImageProcPanelCtl->ShowHideSaveDBButtons();
		}
		Invalidate(FALSE);
		m_pChrome->Paint();
	} else if (m_bDraggingCompareSplit) {
		m_bDraggingCompareSplit = false;
	} else if (m_bZoomMode) {
		m_bZoomMode = false;
		AdjustWindowToImage(false);
		Invalidate(FALSE);
	} else if (m_bDragging) {
		EndDragging();
	} else if (m_pCropCtl->IsCropping()) {
		m_pCropCtl->EndCropping(!m_bSelectZoom);
		if (m_bSelectZoom) {
			// select to zoom
			m_bSelectZoom = false;
			ZoomToSelection();
			m_pCropCtl->AbortCropping();
		}
	} else {
		m_pPanelMgr->OnMouseLButton(MouseEvent_BtnUp, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
	}
	::ReleaseCapture();
	InvalidateHelpDlg();
	return 0;
}


// based on https://www.codeproject.com/Articles/18400/How-to-move-a-dialog-which-does-not-have-a-caption
// https://learn.microsoft.com/en-us/windows/win32/inputdev/wm-nchittest
LRESULT CMainDlg::OnNCHitTest(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled) {
	if (m_pChrome != NULL) {
		LRESULT nHitTest = m_pChrome->HitTest(CPoint(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)));
		if (nHitTest != 0) {
			return nHitTest;
		}
	}

	bool bAlt = (::GetKeyState(VK_MENU) & 0x8000) != 0;
	bool bLButton = ::GetAsyncKeyState(MK_LBUTTON) < 0;

	// only move when alt is held down, double click causes this to expand as well
	if (!m_bFullScreenMode && bAlt && ::DefWindowProc(m_hWnd, uMsg, wParam, lParam) == HTCLIENT && bLButton) {
		// don't allow intercepting if we're in full screen mode
		// (which is really just the window repositioned so the titlebar falls off the screen)
		return HTCAPTION;
	}

	bHandled = FALSE;  // if not moving window, considered unhandled, or else all the mouse button code stops working
	return 0;
}

LRESULT CMainDlg::OnNCLButtonDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled) {
	if (m_pChrome != NULL && wParam == CWindowChrome::HT_CHROME) {
		m_pChrome->OnNCLButtonDown(CPoint(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)), uMsg == WM_NCLBUTTONDBLCLK);
		return 0;
	}
	m_dZoomAtResizeStart = m_dZoom;
	bHandled = FALSE; // do not handle message, this would block correct processing by OS
	return 0;
}

LRESULT CMainDlg::OnNCLButtonUp(UINT /*uMsg*/, WPARAM wParam, LPARAM lParam, BOOL& bHandled) {
	if (m_pChrome != NULL && wParam == CWindowChrome::HT_CHROME) {
		m_pChrome->OnNCLButtonUp(CPoint(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)));
		return 0;
	}
	bHandled = FALSE;
	return 0;
}

LRESULT CMainDlg::OnNCMouseMove(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& bHandled) {
	if (m_pChrome != NULL) {
		m_pChrome->OnNCMouseMove(CPoint(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)));
	}
	bHandled = FALSE;
	return 0;
}

LRESULT CMainDlg::OnNCMouseLeave(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& bHandled) {
	if (m_pChrome != NULL) {
		m_pChrome->OnNCMouseLeave();
	}
	bHandled = FALSE;
	return 0;
}

LRESULT CMainDlg::OnNCCalcSize(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled) {
	if (m_pChrome == NULL) {
		bHandled = FALSE;
		return 0;
	}
	// let Windows calculate the standard frame, then reserve the space for toolbar, status bar and side panel
	LRESULT lResult = ::DefWindowProc(m_hWnd, uMsg, wParam, lParam);
	RECT* pClientRect = wParam ? &(((NCCALCSIZE_PARAMS*)lParam)->rgrc[0]) : (RECT*)lParam;
	m_pChrome->OnNCCalcSize(pClientRect);
	return lResult;
}

LRESULT CMainDlg::OnNCPaint(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled) {
	if (m_pChrome == NULL || !m_pChrome->IsEnabled()) {
		bHandled = FALSE;
		return 0;
	}
	::DefWindowProc(m_hWnd, uMsg, wParam, lParam);
	if (!m_bLockPaint) {
		m_pChrome->Paint();
	}
	return 0;
}

LRESULT CMainDlg::OnNCActivate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled) {
	if (m_pChrome == NULL || !m_pChrome->IsEnabled()) {
		bHandled = FALSE;
		return 0;
	}
	LRESULT lResult = ::DefWindowProc(m_hWnd, uMsg, wParam, lParam);
	if (!m_bLockPaint) {
		m_pChrome->Paint();
	}
	return lResult;
}

LRESULT CMainDlg::OnSettingChange(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& bHandled) {
	if (lParam != 0) {
		LPCTSTR sArea = (LPCTSTR)lParam;
		if (_tcsicmp(sArea, _T("ImmersiveColorSet")) == 0 || _tcsicmp(sArea, _T("WindowsThemeElement")) == 0) {
			DarkUI::RefreshTheme();
			if (m_pChrome != NULL) {
				m_pChrome->ApplyTheme(true);
				m_pChrome->Paint();
			}
			Invalidate(FALSE);
		}
	}
	bHandled = FALSE;
	return 0;
}

LRESULT CMainDlg::OnDpiChanged(UINT /*uMsg*/, WPARAM wParam, LPARAM lParam, BOOL& /*bHandled*/) {
	UINT nDpi = HIWORD(wParam);
	if (nDpi >= 48 && nDpi <= 960) {
		HelpersGUI::SetScreenScalingForDpi(nDpi);
		if (m_pStartScreen != NULL) m_pStartScreen->SetDpi((int)nDpi);
		if (m_pFolderGrid != NULL) m_pFolderGrid->SetDpi((int)nDpi);
		if (lParam != 0 && !m_bFullScreenMode) {
			const RECT* pSuggested = (const RECT*)lParam;
			::SetWindowPos(m_hWnd, NULL, pSuggested->left, pSuggested->top,
				pSuggested->right - pSuggested->left, pSuggested->bottom - pSuggested->top,
				SWP_NOZORDER | SWP_NOACTIVATE);
		}
		if (m_pChrome != NULL) {
			m_pChrome->OnDpiChanged();
		}
		Invalidate(FALSE);
	}
	return 0;
}

LRESULT CMainDlg::OnSetCursor(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& bHandled) {
	if (m_pChrome != NULL && m_pChrome->IsDragging()) {
		POINT pt;
		::GetCursorPos(&pt);
		::SetCursor(::LoadCursor(NULL, m_pChrome->GetCursor(CPoint(pt))));
		return TRUE;
	}
	if (LOWORD(lParam) == HTCLIENT && IsFolderGridActive()) {
		POINT point;
		::GetCursorPos(&point);
		ScreenToClient(&point);
		::SetCursor(::LoadCursor(NULL, m_pFolderGrid->IsOverItem(point.x, point.y) ? IDC_HAND : IDC_ARROW));
		return TRUE;
	}
	if (LOWORD(lParam) == HTCLIENT && m_bPickColor && !IsStartScreenActive()) {
		::SetCursor(::LoadCursor(NULL, IDC_CROSS));
		return TRUE;
	}
	if (LOWORD(lParam) == HTCLIENT && m_bTextLayer && !IsStartScreenActive() && !IsFolderGridActive()) {
		POINT point;
		::GetCursorPos(&point);
		ScreenToClient(&point);
		if (m_bSelectingText || TextWordAt(point.x, point.y, false) >= 0) {
			::SetCursor(::LoadCursor(NULL, IDC_IBEAM));
			return TRUE;
		}
	}
	if (LOWORD(lParam) == HTCLIENT && IsStartScreenActive()) {
		POINT point;
		::GetCursorPos(&point);
		ScreenToClient(&point);
		::SetCursor(::LoadCursor(NULL, m_pStartScreen->IsOverItem(point.x, point.y) ? IDC_HAND : IDC_ARROW));
		return TRUE;
	}
	// the window class has no cursor, set it for the toolbar, splitter, status bar and side panel
	if (LOWORD(lParam) == CWindowChrome::HT_CHROME && m_pChrome != NULL) {
		POINT pt;
		::GetCursorPos(&pt);
		::SetCursor(::LoadCursor(NULL, m_pChrome->GetCursor(CPoint(pt))));
		return TRUE;
	}
	bHandled = FALSE;
	return 0;
}

LRESULT CMainDlg::OnRButtonDown(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& bHandled) {
	bHandled = HandleMouseButtonByKeymap(VK_RBUTTON);
	return 0;
}

LRESULT CMainDlg::OnRButtonUp(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& bHandled) {
	bHandled = HandleMouseButtonByKeymap(VK_RBUTTON, false);
	return 0;
}

LRESULT CMainDlg::OnMButtonDown(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& /*bHandled*/) {
	this->SetCapture();
	if (HandleMouseButtonByKeymap(VK_MBUTTON)) {
		return 0;
	}
	StartDragging(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), false);
	return 0;
}

LRESULT CMainDlg::OnMButtonUp(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/) {
	EndDragging();
	::ReleaseCapture();
	return 0;
}

LRESULT CMainDlg::OnLButtonDblClk(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& /*bHandled*/) {
	if (IsFolderGridActive()) {
		if (m_pFolderGrid->OnDoubleClick(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)) == CFolderGrid::ACTION_OPEN) {
			OpenFromFolderGrid();
		}
		return 0;
	}
	if (IsStartScreenActive()) {
		return 0;
	}
	if (m_bTextLayer) {
		// a double click on a word copies its line
		int nWord = TextWordAt(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), false);
		if (nWord >= 0) {
			int nFirst = nWord, nLast = nWord;
			while (nFirst > 0 && m_textWords[nFirst - 1].Line == m_textWords[nWord].Line) nFirst--;
			while (nLast + 1 < (int)m_textWords.size() && m_textWords[nLast + 1].Line == m_textWords[nWord].Line) nLast++;
			m_nTextStart = nFirst;
			m_nTextEnd = nLast;
			Invalidate(FALSE);
			CopySelectedImageText(false);
			return 0;
		}
	}
	if (!m_bDragging && !m_pCropCtl->IsCropping()) {
		if (m_pPanelMgr->OnMouseLButton(MouseEvent_BtnDblClk, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam))) {
			return 0;
		}
	}
	if (!m_pCropCtl->IsCropping() && m_pCurrentImage != NULL) {
		if (HandleMouseButtonByKeymap(VK_LBUTTONDBLCLK)) {
			return 0;
		}
		double dZoom = -1.0;
		CSize sizeAutoZoom = Helpers::GetVirtualImageSize(m_pCurrentImage->OrigSize(),
			m_clientRect.Size(), IsAdjustWindowToImage() ? Helpers::ZM_FitToScreenNoZoom : GetAutoZoomMode(), dZoom);
		if (sizeAutoZoom != m_virtualImageSize) {
			ExecuteCommand(GetAutoZoomMode() * 10 + IDM_AUTO_ZOOM_FIT_NO_ZOOM);
		} else {
			ResetZoomTo100Percents(true);
		}
	}
	return 0;
}

LRESULT CMainDlg::OnXButtonDown(UINT /*uMsg*/, WPARAM wParam, LPARAM /*lParam*/, BOOL& /*bHandled*/) {
	if (!m_pPanelMgr->IsModalPanelShown()) {
		if (HandleMouseButtonByKeymap((GET_XBUTTON_WPARAM(wParam) == XBUTTON1) ? VK_XBUTTON1 : VK_XBUTTON2)) {
			return 0;
		}
		bool bExchangeXButtons = CSettingsProvider::This().ExchangeXButtons();
		if (GET_XBUTTON_WPARAM(wParam) == XBUTTON1) {
			GotoImage(bExchangeXButtons ? POS_Next : POS_Previous);
		} else {
			GotoImage(bExchangeXButtons ? POS_Previous : POS_Next);
		}
	}
	return 0;
}

LRESULT CMainDlg::OnMouseMove(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& /*bHandled*/) {
	// Turn mouse pointer on when mouse has moved some distance
	int nOldMouseY = m_nMouseY;
	int nOldMouseX = m_nMouseX;
	m_nMouseX = GET_X_LPARAM(lParam);
	m_nMouseY = GET_Y_LPARAM(lParam);
	if (m_bSelectingText) {
		int nWord = TextWordAt(m_nMouseX, m_nMouseY, true);
		if (nWord >= 0 && nWord != m_nTextEnd) {
			m_nTextEnd = nWord;
			Invalidate(FALSE);
		}
		return 0;
	}
	if (IsFolderGridActive() && !m_pChrome->IsDragging()) {
		if (m_pFolderGrid->OnMouseMove(m_nMouseX, m_nMouseY)) this->Invalidate(FALSE);
		return 0;
	}
	if (IsStartScreenActive() && !m_pChrome->IsDragging()) {
		if (m_pStartScreen->OnMouseMove(m_nMouseX, m_nMouseY)) this->Invalidate(FALSE);
		return 0;
	}
	if (m_pChrome->IsDragging()) {
		CPoint ptScreen(m_nMouseX, m_nMouseY);
		ClientToScreen(&ptScreen);
		m_pChrome->OnDragMove(ptScreen);
		return 0;
	}
	if (m_bDragOutPending && (::GetKeyState(VK_LBUTTON) & 0x8000) != 0) {
		if (abs(m_nMouseX - m_dragOutStart.x) > ::GetSystemMetrics(SM_CXDRAG) || abs(m_nMouseY - m_dragOutStart.y) > ::GetSystemMetrics(SM_CYDRAG)) {
			m_bDragOutPending = false;
			::ReleaseCapture();
			if (m_pFileList->Current() != NULL) {
				Share::DragFile(m_hWnd, m_pFileList->Current());
			}
		}
		return 0;
	}
	m_bDragOutPending = false;
	if (m_pAnnotations->IsTransforming() || (IsDrawMode() && m_pAnnotations->GetTool() == CAnnotations::TOOL_SELECT)) {
		float fX = (float)m_nMouseX, fY = (float)m_nMouseY;
		ScreenToImage(fX, fY);
		if (m_pAnnotations->IsTransforming()) {
			m_pAnnotations->ContinueTransform(fX, fY);
			Invalidate(FALSE);
		}
		int nHandle = m_pAnnotations->HitTestSelection(fX, fY);
		::SetCursor(::LoadCursor(NULL, (nHandle == 1 || nHandle == 3) ? IDC_SIZENWSE : (nHandle == 2 || nHandle == 4) ? IDC_SIZENESW :
			(nHandle == 5) ? IDC_SIZEALL : IDC_ARROW));
		if (m_pAnnotations->IsTransforming()) return 0;
	}
	if (m_pAnnotations->IsDrawing()) {
		float fX = (float)m_nMouseX, fY = (float)m_nMouseY;
		ScreenToImage(fX, fY);
		bool bShift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
		m_pAnnotations->ContinueShape(fX, fY, bShift);
		::SetCursor(::LoadCursor(NULL, IDC_CROSS));
		Invalidate(FALSE);
		return 0;
	}
	if (m_bDraggingCompareSplit) {
		m_dCompareSplit = max(0.0, min(1.0, (double)m_nMouseX / max(1, m_clientRect.Width())));
		::SetCursor(::LoadCursor(NULL, IDC_SIZEWE));
		Invalidate(FALSE);
		return 0;
	}
	if (!m_bDragging) {
		if (m_startMouse.x == -1 && m_startMouse.y == -1) {
			m_startMouse.x = m_nMouseX;
			m_startMouse.y = m_nMouseY;
		} else {
			if (abs(m_nMouseX - m_startMouse.x) + abs(m_nMouseY - m_startMouse.y) > 50) {
				MouseOn();
			}
		}
	}

	// Do dragging or cropping when needed, else pass event to panel manager and zoom navigator
	bool bMouseCursorSet = false;
	if (m_bZoomMode) {
		int nDX = m_nMouseX - m_nCapturedX;
		double dFactor = 1 + pow(nDX * nDX, 0.8) / 1500;
		if (nDX < 0) dFactor = 1.0/dFactor;
		PerformZoom(m_dStartZoom * dFactor, false, true, false);
	} else if (m_bDragging) {
		DoDragging();
	} else if (m_pCropCtl->IsCropping()) {
		bMouseCursorSet = m_pCropCtl->DoCropping(m_nMouseX, m_nMouseY);
	} else if (!m_pPanelMgr->OnMouseMove(m_nMouseX, m_nMouseY)) {
		m_pZoomNavigatorCtl->OnMouseMove(nOldMouseX, nOldMouseY);
	}
	if (!m_bPanMouseCursorSet && !bMouseCursorSet) {
		if (!m_pPanelMgr->MouseCursorCaptured()) {
			bool bOnSplit = m_bCompareMode && !m_bDragging && !m_pCropCtl->IsCropping() && IsOnCompareSplit(m_nMouseX);
			::SetCursor(::LoadCursor(NULL, (IsDrawMode() || (m_bCropTool && m_pCurrentImage != NULL)) ? IDC_CROSS : bOnSplit ? IDC_SIZEWE : IDC_ARROW));
		}
	}

	return 0;
}

LRESULT CMainDlg::OnMouseWheel(UINT /*uMsg*/, WPARAM wParam, LPARAM lParam, BOOL& /*bHandled*/) {
	bool bCtrl = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
	int nDelta = GET_WHEEL_DELTA_WPARAM(wParam);
	if (m_pChrome->OnMouseWheel(CPoint(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)), nDelta)) {
		return 0; // side panel scrolled
	}
	if (IsFolderGridActive()) {
		if (m_pFolderGrid->OnMouseWheel(nDelta)) this->Invalidate(FALSE);
		return 0;
	}
	if (IsStartScreenActive()) {
		POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
		ScreenToClient(&point);
		bool bShift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
		if (m_pStartScreen->OnMouseWheel(point.x, point.y, bShift ? -nDelta : nDelta, bShift)) this->Invalidate(FALSE);
		return 0;
	}
	if (!bCtrl && CSettingsProvider::This().NavigateWithMouseWheel() && !m_pPanelMgr->IsModalPanelShown()) {
		DWORD now = ::GetTickCount();
		if (now - m_dwLastWheelTick > 350) m_nWheelNavAccum = 0;
		m_dwLastWheelTick = now;
		int nSteps = CoreUtils::AccumulateWheelStep(m_nWheelNavAccum, nDelta, WHEEL_DELTA);
		if (nSteps < 0) {
			GotoImage(POS_Next);
		} else if (nSteps > 0) {
			GotoImage(POS_Previous);
		}
	} else if (m_dZoom > 0 && !m_pUnsharpMaskPanelCtl->IsVisible()) {
		AnimateZoom(CSettingsProvider::This().MouseWheelZoomSpeed() * double(nDelta) / WHEEL_DELTA, true, m_bMouseOn, true);
	}
	return 0;
}

LRESULT CMainDlg::OnKeyDown(UINT /*uMsg*/, WPARAM wParam, LPARAM /*lParam*/, BOOL& /*bHandled*/) {
	bool bCtrl = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
	bool bShift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
	bool bAlt = (::GetKeyState(VK_MENU) & 0x8000) != 0;
	if (m_pPanelMgr->OnKeyDown((unsigned int)wParam, bShift, bAlt, bCtrl)) {
		return 1; // a panel has handled the key
	}
	if (IsFolderGridActive() && !bAlt) {
		std::vector<CString> selection = m_pFolderGrid->GetSelection();
		if (wParam == VK_DELETE && !selection.empty()) {
			BatchRecycle(selection);
			return 0;
		}
		if (!bCtrl && wParam >= '0' && wParam <= '5' && !selection.empty()) {
			BatchRating(selection, (int)(wParam - '0'));
			return 0;
		}
		if (bCtrl && wParam == 'C' && !selection.empty()) {
			if (CClipboard::CopyFilesToClipboard(m_hWnd, selection)) {
				CString sMessage;
				sMessage.Format(CNLS::GetString(_T("%d files copied, they can be pasted in Explorer.")), (int)selection.size());
				m_pChrome->ShowMessage(sMessage);
			}
			return 0;
		}
		if (wParam == VK_F2 && !selection.empty()) {
			BatchRename(selection);
			return 0;
		}
		CFolderGrid::EAction eAction = m_pFolderGrid->OnKey((int)wParam, bCtrl, bShift);
		if (eAction == CFolderGrid::ACTION_OPEN) {
			OpenFromFolderGrid();
			return 0;
		} else if (eAction == CFolderGrid::ACTION_CLOSE) {
			ShowFolderGrid(false);
			return 0;
		} else if (eAction == CFolderGrid::ACTION_REPAINT) {
			m_pChrome->ShowMessage(CString());
			this->Invalidate(FALSE);
			return 0;
		}
	}
	if (!bCtrl && !bAlt && IsStartScreenActive() && m_pStartScreen->OnKey((int)wParam)) {
		this->Invalidate(FALSE);
		return 0; // arrow and page keys scroll the start screen
	}
	bool bHandled = false;
	if (IsDrawMode() && m_pAnnotations->GetTool() == CAnnotations::TOOL_SELECT && m_pAnnotations->HasSelection() &&
		(wParam == VK_DELETE || wParam == VK_ESCAPE)) {
		// Del removes the selected drawing (not the file), Esc ends the selection
		if (wParam == VK_DELETE) {
			PushUndo(false);
			m_pAnnotations->DeleteSelection();
		} else {
			m_pAnnotations->ClearSelection();
		}
		Invalidate(FALSE);
		m_pChrome->Paint();
		return 1;
	}
	if (m_bTextLayer && bCtrl && !bAlt && (wParam == 'A' || wParam == 'C')) {
		// Ctrl+A selects all text of the image, Ctrl+C copies the selection (all if nothing is selected)
		if (wParam == 'A') {
			m_nTextStart = 0;
			m_nTextEnd = (int)m_textWords.size() - 1;
			Invalidate(FALSE);
		} else {
			CopySelectedImageText(true);
		}
		return 0;
	}
	if (wParam == VK_ESCAPE && CloseHelpDlg()) {
		bHandled = true;
	} else if (wParam == VK_ESCAPE && m_pCropCtl->IsCropping()) {
		bHandled = true;
		m_pCropCtl->AbortCropping();
	} else if (!bCtrl && wParam != VK_ESCAPE && m_nLastLoadError == HelpersGUI::FileLoad_NoFilesInDirectory && !m_sStartupFile.IsEmpty()) {
		// search in subfolders if initial directory has no images
		bHandled = true;
		m_pFileList->SetNavigationMode(Helpers::NM_LoopSubDirectories);
		GotoImage(POS_Next);
	} else if (!bCtrl && !bShift && !bAlt && ((wParam >= '0' && wParam <= '5') || (wParam >= VK_NUMPAD0 && wParam <= VK_NUMPAD5))) {
		// star rating as in Windows Photos and Lightroom, 0 removes it
		bHandled = true;
		SetRating((int)wParam - ((wParam >= VK_NUMPAD0) ? VK_NUMPAD0 : '0'));
	} else if (wParam >= '1' && wParam <= '9' && (!bShift || bCtrl)) {
		// Start the slideshow
		bHandled = true;
		int nValue = (int)wParam - '1' + 1;
		if (bCtrl && bShift) {
			nValue *= 10; // 1/100 seconds
		} else if (bCtrl) {
			nValue *= 100; // 1/10 seconds
		} else {
			nValue *= 1000; // seconds
		}
		StartMovieMode(1000.0/nValue);
	} else if (wParam == VK_F1) {
		bHandled = true;
		ExecuteCommand(IDM_HELP);
	} else {
		int nCommand = m_pKeyMap->GetCommandIdForKey((int)wParam, bAlt, bCtrl, bShift);
		if (nCommand > 0) {
			bHandled = true;
			ExecuteCommand(nCommand);
		}
	}

	if (!bHandled) {
		// look if any of the user commands wants to handle this key
		if (m_pFileList->Current() != NULL) {
			HandleUserCommands(CKeyMap::GetCombinedKeyCode((int)wParam, bAlt, bCtrl, bShift));
		}
	}

	return 1;
}

LRESULT CMainDlg::OnSysKeyDown(UINT /*uMsg*/, WPARAM wParam, LPARAM /*lParam*/, BOOL& /*bHandled*/) {
	if (m_pPanelMgr->IsModalPanelShown()) {
		return 1;
	}
	bool bShift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
	if (wParam == VK_F4) {
		CleanupAndTerminate();
	} else {
		int nCommand = m_pKeyMap->GetCommandIdForKey((int)wParam, true, false, bShift);
		if (nCommand > 0) {
			ExecuteCommand(nCommand);
		} else if (m_pFileList->Current() != NULL) {
			HandleUserCommands(CKeyMap::GetCombinedKeyCode((int)wParam, true, false, bShift));
		}
	}
	return 1;
}


LRESULT CMainDlg::OnGetDlgCode(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/) {
	// need to request key messages, else the dialog proc eats them all up
	return DLGC_WANTALLKEYS;
}

LRESULT CMainDlg::OnImageLoadCompleted(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& /*bHandled*/) {
	// route to JPEG provider
	m_pJPEGProvider->OnImageLoadCompleted((int)lParam);
	return 0;
}

LRESULT CMainDlg::OnDisplayedFileChangedOnDisk(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/) {
	if (CSettingsProvider::This().ReloadWhenDisplayedImageChanged() && m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage() &&
		m_pFileList != NULL && m_pFileList->CanOpenCurrentFileForReading()) {
		ExecuteCommand(IDM_RELOAD);
	}
	return 0;
}

LRESULT CMainDlg::OnActiveDirectoryFilelistChanged(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/) {
	if (CSettingsProvider::This().ReloadWhenDisplayedImageChanged() && m_pFileList != NULL && m_pFileList->CurrentFileExists()) {
		m_pFileList->Reload(NULL, false);
		Invalidate(FALSE);
	}
	return 0;
}

LRESULT CMainDlg::OnMouseHWheel(UINT /*uMsg*/, WPARAM wParam, LPARAM lParam, BOOL& /*bHandled*/) {
	// tilt wheel and horizontal touchpad scrolling: the rows of the start screen
	if (IsStartScreenActive()) {
		POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
		ScreenToClient(&point);
		if (m_pStartScreen->OnMouseWheel(point.x, point.y, GET_WHEEL_DELTA_WPARAM(wParam), true)) this->Invalidate(FALSE);
	}
	return 0;
}

LRESULT CMainDlg::OnDropFiles(UINT /*uMsg*/, WPARAM wParam, LPARAM /*lParam*/, BOOL& /*bHandled*/) {
	HDROP hDrop = (HDROP) wParam;
	if (hDrop == NULL) {
		return 0;
	}
	if (!m_pPanelMgr->IsModalPanelShown()) {
		// several files: they are shown as a list of their own (a slideshow list file in the temp folder)
		UINT nFiles = ::DragQueryFile(hDrop, 0xFFFFFFFF, NULL, 0);
		std::vector<CString> droppedFiles;
		for (UINT i = 0; i < nFiles && nFiles > 1; i++) {
			UINT nChars = ::DragQueryFile(hDrop, i, NULL, 0);
			if (nChars == 0) continue;
			CString sDropped;
			UINT nCopied = ::DragQueryFile(hDrop, i, sDropped.GetBuffer(nChars + 1), nChars + 1);
			sDropped.ReleaseBuffer(nCopied);
			DWORD nAttributes = ::GetFileAttributes(sDropped);
			if (nAttributes != INVALID_FILE_ATTRIBUTES && (nAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) droppedFiles.push_back(sDropped);
		}
		if (droppedFiles.size() > 1) {
			TCHAR sTempPath[MAX_PATH + 1] = { 0 };
			::GetTempPath(MAX_PATH, sTempPath);
			CString sListFile = CString(sTempPath) + _T("LucidViewer dropped files.txt");
			FILE* pFile = NULL;
			if (_tfopen_s(&pFile, sListFile, _T("wb")) == 0 && pFile != NULL) {
				const wchar_t bom = 0xFEFF;
				fwrite(&bom, sizeof(wchar_t), 1, pFile);
				for (const CString& sDropped : droppedFiles) {
					fwrite((LPCWSTR)sDropped, sizeof(wchar_t), sDropped.GetLength(), pFile);
					fwrite(L"\r\n", sizeof(wchar_t), 2, pFile);
				}
				fclose(pFile);
				OpenFile(sListFile, false);
				CString sMessage;
				sMessage.Format(CNLS::GetString(_T("%d dropped images, the arrow keys go through them")), (int)droppedFiles.size());
				m_pChrome->ShowMessage(sMessage);
				::DragFinish(hDrop);
				return 0;
			}
		}
		// the length is asked first, the path can be longer than MAX_PATH
		UINT nLength = ::DragQueryFile(hDrop, 0, NULL, 0);
		if (nLength > 0) {
			CString sFile;
			UINT nCopied = ::DragQueryFile(hDrop, 0, sFile.GetBuffer(nLength + 1), nLength + 1);
			sFile.ReleaseBuffer(nCopied);
			DWORD nAttributes = ::GetFileAttributes(sFile);
			if (nAttributes != INVALID_FILE_ATTRIBUTES && (nAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 && sFile.Right(1) != _T("\\")) {
				sFile += _T("\\");
			}
			if (!sFile.IsEmpty()) {
				OpenFile(sFile, false);
			}
		}
	}
	::DragFinish(hDrop); // also when the drop is ignored, the drop handle belongs to the receiver
	return 0;
}

LRESULT CMainDlg::OnTimer(UINT /*uMsg*/, WPARAM wParam, LPARAM /*lParam*/, BOOL& /*bHandled*/) {
	if (wParam == REPAINT_TIMER_EVENT_ID) {
		::KillTimer(m_hWnd, REPAINT_TIMER_EVENT_ID);
		::RedrawWindow(m_hWnd, NULL, NULL, RDW_INVALIDATE | RDW_NOERASE | RDW_FRAME | RDW_UPDATENOW);
		return 0;
	}
	if (wParam == ANIMATION_TIMER_EVENT_ID || (wParam == SLIDESHOW_TIMER_EVENT_ID && m_nCurrentTimeout > 0)) {
		// Remove all timer messages for slideshow and animation events that accumulated in the queue
		MSG msg;
		while (::PeekMessage(&msg, this->m_hWnd, WM_TIMER, WM_TIMER, PM_REMOVE)) {
			if (msg.wParam != SLIDESHOW_TIMER_EVENT_ID && msg.wParam != ANIMATION_TIMER_EVENT_ID) {
				BOOL bNotUsed;
				OnTimer(WM_TIMER, msg.wParam, msg.lParam, bNotUsed);
			}
			if (msg.wParam == SLIDESHOW_TIMER_EVENT_ID && wParam == ANIMATION_TIMER_EVENT_ID) {
				// if there are queued slideshow timer events and we process an animation event, the slideshow event has preceedence
				wParam = SLIDESHOW_TIMER_EVENT_ID;
			}
		}
		// Goto next image if no other messages to process are pending
		if (!::PeekMessage(&msg, this->m_hWnd, 0, 0, PM_NOREMOVE)) {
			int nRealDisplayTimeMs = ::GetTickCount() - m_nLastSlideShowImageTickCount;
			if (m_nCurrentTimeout > 250 && wParam == SLIDESHOW_TIMER_EVENT_ID) {
				if (m_nCurrentTimeout - nRealDisplayTimeMs > 100) {
					// restart timer
					::Sleep(m_nCurrentTimeout - nRealDisplayTimeMs);
					::KillTimer(this->m_hWnd, SLIDESHOW_TIMER_EVENT_ID);
					::SetTimer(this->m_hWnd, SLIDESHOW_TIMER_EVENT_ID, m_nCurrentTimeout, NULL);
				}
			}
			GotoImage((wParam == ANIMATION_TIMER_EVENT_ID) ? POS_NextAnimation : POS_NextSlideShow, NO_REMOVE_KEY_MSG);
			if (wParam == SLIDESHOW_TIMER_EVENT_ID && UseSlideShowTransitionEffect()) {
				AnimateTransition();
			}
			if (wParam != ANIMATION_TIMER_EVENT_ID) {
				m_nLastSlideShowImageTickCount = ::GetTickCount();
			}
		}
	} else if (wParam == ZOOM_TIMER_EVENT_ID) {
		::KillTimer(this->m_hWnd, ZOOM_TIMER_EVENT_ID);
		if (m_bTemporaryLowQ || m_bInZooming) {
			::SetTimer(this->m_hWnd, ZOOM_TEXT_TIMER_EVENT_ID, ZOOM_TEXT_TIMEOUT, NULL);
			if (m_bInZooming) m_bShowZoomFactor = true;
			m_bTemporaryLowQ = false;
			m_bInZooming = false;
			if (m_bHQResampling && m_pCurrentImage != NULL) {
				this->Invalidate(FALSE);
			}
		}
	} else if (wParam == ZOOM_TEXT_TIMER_EVENT_ID) {
		m_bShowZoomFactor = false;
		::KillTimer(this->m_hWnd, ZOOM_TEXT_TIMER_EVENT_ID);
		m_pZoomNavigatorCtl->InvalidateZoomNavigatorRect();
		CRect imageProcArea = m_pImageProcPanelCtl->PanelRect();
		this->InvalidateRect(GetZoomTextRect(imageProcArea), FALSE);
	} else if (!m_pChrome->OnTimer((int)wParam)) {
		if (!m_pCropCtl->OnTimer((int)wParam)) {
			m_pPanelMgr->OnTimer((int)wParam);
		}
	}
	return 0;
}

LRESULT CMainDlg::OnContextMenu(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& /*bHandled*/) {
	if (m_pPanelMgr->IsModalPanelShown()) {
		return 1;
	}
	int nX = GET_X_LPARAM(lParam);
	int nY = GET_Y_LPARAM(lParam);

	MouseOn();

	if (IsFolderGridActive()) {
		POINT screenPoint = { nX, nY };
		if (nX == -1 && nY == -1) ::GetCursorPos(&screenPoint);
		POINT clientPoint = screenPoint;
		ScreenToClient(&clientPoint);
		m_pFolderGrid->OnRightClick(clientPoint.x, clientPoint.y);
		this->Invalidate(FALSE);
		ShowFolderGridMenu(screenPoint);
		return 1;
	}

	if (IsStartScreenActive()) {
		POINT screenPoint = { nX, nY };
		if (nX == -1 && nY == -1) ::GetCursorPos(&screenPoint);
		POINT clientPoint = screenPoint;
		ScreenToClient(&clientPoint);
		if (m_pStartScreen->IsOverItem(clientPoint.x, clientPoint.y)) {
			CStartScreen::CResult result = m_pStartScreen->OnContextMenu(m_hWnd, clientPoint.x, clientPoint.y, screenPoint);
			HandleStartScreenAction(result.Action, result.File);
			return 1;
		}
	}

	if (m_pCropCtl->IsCropping()) {
		m_pCropCtl->ShowCropContextMenu();
		return 1;
	}

	HMENU hMenu = NULL;
	HMENU hMenuTrackPopup = LoadPreparedContextMenu(hMenu);
	if (hMenuTrackPopup == NULL) return 1;

	// 'Convert to' submenu after 'Save processed image...'
	if (m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage() && !m_bMovieMode) {
		for (int i = 0; i < ::GetMenuItemCount(hMenuTrackPopup); i++) {
			if (::GetMenuItemID(hMenuTrackPopup, i) == IDM_SAVE) {
				::InsertMenu(hMenuTrackPopup, i + 1, MF_BYPOSITION | MF_POPUP | MF_STRING,
					(UINT_PTR)Converter::CreatePresetMenu(IDM_FIRST_CONVERT_CMD), CNLS::GetString(_T("Convert to")));
				break;
			}
		}
	}

	// functions of the new user interface
	auto FindPos = [&](UINT nCommand) {
		for (int i = 0; i < ::GetMenuItemCount(hMenuTrackPopup); i++) if (::GetMenuItemID(hMenuTrackPopup, i) == nCommand) return i;
		return -1;
	};
	auto InsertString = [&](int nPos, UINT nCommand, LPCTSTR sEnglish, bool bEnabled) {
		CString sText = CNLS::GetString(sEnglish);
		CString sKey = m_pKeyMap->GetKeyStringForCommand(nCommand);
		if (!sKey.IsEmpty()) sText += _T("\t") + sKey;
		::InsertMenu(hMenuTrackPopup, nPos, MF_BYPOSITION | MF_STRING | (bEnabled ? 0 : MF_GRAYED), nCommand, sText);
	};
	bool bHasFileImage = m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage() && !m_bMovieMode;
	InsertString(0, IDM_UNDO, _T("Undo"), CanUndo());
	InsertString(1, IDM_REDO, _T("Redo"), CanRedo());
	::InsertMenu(hMenuTrackPopup, 2, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
	int nPos = FindPos(IDM_COPY_PATH);
	if (nPos >= 0) {
		InsertString(nPos + 1, IDM_OCR_COPY_TEXT, _T("Copy text from image"), m_pCurrentImage != NULL);
		InsertString(nPos + 2, IDM_SHARE, _T("Share..."), bHasFileImage);
		InsertString(nPos + 3, IDM_SHOW_METADATA, _T("Metadata..."), bHasFileImage);
		::InsertMenu(hMenuTrackPopup, nPos + 4, MF_BYPOSITION | MF_POPUP | MF_STRING | (bHasFileImage ? 0 : MF_GRAYED), (UINT_PTR)CreateRatingMenu(), CNLS::GetString(_T("Star rating")));
		bool bPinned = bHasFileImage && m_pFileList->Current() != NULL && CStartScreen::IsPinned(m_pFileList->Current());
		InsertString(nPos + 5, IDM_PIN_TO_START, bPinned ? _T("Unpin from start screen") : _T("Pin to start screen"), bHasFileImage);
		InsertString(nPos + 6, IDM_COPY_FILE, _T("Copy file"), bHasFileImage);
		InsertString(nPos + 7, IDM_COPY_TO_FOLDER, _T("Copy to folder..."), bHasFileImage);
		InsertString(nPos + 8, IDM_MOVE_TO_FOLDER, _T("Move to folder..."), bHasFileImage);
		InsertString(nPos + 9, IDM_OPEN_WITH_OTHER_APP, _T("Open with another app..."), bHasFileImage);
		InsertString(nPos + 10, IDM_FILE_PROPERTIES, _T("File properties..."), bHasFileImage);
		InsertString(nPos + 11, IDM_EDIT_TAGS, _T("Edit tags..."), bHasFileImage);
		InsertString(nPos + 12, IDM_STUDIO_EDIT, _T("Edit in Studio..."), m_pCurrentImage != NULL);
	}
	nPos = FindPos(IDM_OPEN);
	if (nPos >= 0 && m_pChrome->IsEnabled()) {
		InsertString(nPos + 1, IDM_START_SCREEN, _T("Start screen"), true);
	}
	nPos = FindPos(IDM_ABOUT);
	if (nPos > 0) {
		// the old settings sub menu is before 'About'
		InsertString(nPos - 1, IDM_SETTINGS, _T("Settings..."), true);
		InsertString(nPos, IDM_SHOW_SHORTCUTS, _T("Keyboard shortcuts..."), true);
	}

	int nMenuCmd = TrackPopupMenu(CPoint(nX, nY), hMenuTrackPopup);
	ExecuteCommand(nMenuCmd);

	::DestroyMenu(hMenu);
	return 1;
}

HMENU CMainDlg::LoadPreparedContextMenu(HMENU& hMenuRoot) {
	HMENU hMenu = ::LoadMenu(_Module.m_hInst, _T("PopupMenu"));
	hMenuRoot = hMenu;
	if (hMenu == NULL) return NULL;

	HMENU hMenuTrackPopup = ::GetSubMenu(hMenu, 0);
	HelpersGUI::TranslateMenuStrings(hMenuTrackPopup, m_pKeyMap);
	
	if (m_pEXIFDisplayCtl->IsActive()) ::CheckMenuItem(hMenuTrackPopup, IDM_SHOW_FILEINFO, MF_CHECKED);
	if (m_bShowFileName) ::CheckMenuItem(hMenuTrackPopup, IDM_SHOW_FILENAME, MF_CHECKED);
	if (m_pNavPanelCtl->IsActive()) ::CheckMenuItem(hMenuTrackPopup, IDM_SHOW_NAVPANEL, MF_CHECKED);
	if (m_bAutoContrast) ::CheckMenuItem(hMenuTrackPopup, IDM_AUTO_CORRECTION, MF_CHECKED);
	if (m_bLDC) ::CheckMenuItem(hMenuTrackPopup, IDM_LDC, MF_CHECKED);
	if (m_bKeepParams) ::CheckMenuItem(hMenuTrackPopup, IDM_KEEP_PARAMETERS, MF_CHECKED);
	HMENU hMenuNavigation = ::GetSubMenu(hMenuTrackPopup, SUBMENU_POS_NAVIGATION);
	::CheckMenuItem(hMenuNavigation,  m_pFileList->GetNavigationMode()*10 + IDM_LOOP_FOLDER, MF_CHECKED);
	HMENU hMenuOrdering = ::GetSubMenu(hMenuTrackPopup, SUBMENU_POS_DISPLAY_ORDER);
	::CheckMenuItem(hMenuOrdering,  
		(m_pFileList->GetSorting() == Helpers::FS_LastModTime) ? IDM_SORT_MOD_DATE :
		(m_pFileList->GetSorting() == Helpers::FS_CreationTime) ? IDM_SORT_CREATION_DATE :
		(m_pFileList->GetSorting() == Helpers::FS_FileName) ? IDM_SORT_NAME :
		(m_pFileList->GetSorting() == Helpers::FS_Random) ? IDM_SORT_RANDOM :
		(m_pFileList->GetSorting() == Helpers::FS_Rating) ? IDM_SORT_RATING : IDM_SORT_SIZE
		, MF_CHECKED);
	::CheckMenuItem(hMenuOrdering, m_pFileList->IsSortedAscending() ? IDM_SORT_ASCENDING : IDM_SORT_DESCENDING, MF_CHECKED);
	{
		// sorting by the EXIF date, before 'File name'
		CString sText = CNLS::GetString(_T("Date taken"));
		CString sKey = m_pKeyMap->GetKeyStringForCommand(IDM_SORT_DATE_TAKEN);
		if (!sKey.IsEmpty()) sText += _T("\t") + sKey;
		bool bDateTaken = m_pFileList->GetSorting() == Helpers::FS_DateTaken;
		if (bDateTaken) {
			// the check mark set above went to another entry
			for (UINT nId : { IDM_SORT_MOD_DATE, IDM_SORT_CREATION_DATE, IDM_SORT_NAME, IDM_SORT_RANDOM, IDM_SORT_SIZE }) ::CheckMenuItem(hMenuOrdering, nId, MF_UNCHECKED);
		}
		::InsertMenu(hMenuOrdering, IDM_SORT_NAME, MF_BYCOMMAND | MF_STRING | (bDateTaken ? MF_CHECKED : 0), IDM_SORT_DATE_TAKEN, sText);
	}
	if (m_pFileList->GetSorting() == Helpers::FS_Random) {
		::EnableMenuItem(hMenuOrdering, IDM_SORT_ASCENDING, MF_BYCOMMAND | MF_GRAYED);
		::EnableMenuItem(hMenuOrdering, IDM_SORT_DESCENDING, MF_BYCOMMAND | MF_GRAYED);
	}
	HMENU hMenuMovie = ::GetSubMenu(hMenuTrackPopup, SUBMENU_POS_MOVIE);
	if (!m_bMovieMode) ::EnableMenuItem(hMenuMovie, IDM_STOP_MOVIE, MF_BYCOMMAND | MF_GRAYED);
	HMENU hMenuZoom = ::GetSubMenu(hMenuTrackPopup, SUBMENU_POS_ZOOM);
	if (m_bSpanVirtualDesktop) ::CheckMenuItem(hMenuZoom,  IDM_SPAN_SCREENS, MF_CHECKED);
	if (m_bFullScreenMode) ::CheckMenuItem(hMenuZoom,  IDM_FULL_SCREEN_MODE, MF_CHECKED);
	if (m_bWindowBorderless) ::CheckMenuItem(hMenuZoom, IDM_HIDE_TITLE_BAR, MF_CHECKED);
	if (m_bAlwaysOnTop) ::CheckMenuItem(hMenuZoom, IDM_ALWAYS_ON_TOP, MF_CHECKED);
	if (IsAdjustWindowToImage() && IsImageExactlyFittingWindow()) ::CheckMenuItem(hMenuZoom, IDM_FIT_WINDOW_TO_IMAGE, MF_CHECKED);
	HMENU hMenuAutoZoomMode = ::GetSubMenu(hMenuTrackPopup, SUBMENU_POS_AUTOZOOMMODE);
	::CheckMenuItem(hMenuAutoZoomMode, GetAutoZoomMode() * 10 + IDM_AUTO_ZOOM_FIT_NO_ZOOM, MF_CHECKED);
	HMENU hMenuSettings = ::GetSubMenu(hMenuTrackPopup, SUBMENU_POS_SETTINGS);
	HMENU hMenuModDate = ::GetSubMenu(hMenuTrackPopup, SUBMENU_POS_MODDATE);
	HMENU hMenuUserCommands = ::GetSubMenu(hMenuTrackPopup, SUBMENU_POS_USER_COMMANDS);
	HMENU hMenuOpenWithCommands = ::GetSubMenu(hMenuTrackPopup, SUBMENU_POS_OPENWITH);
	HMENU hMenuWallpaper = ::GetSubMenu(hMenuTrackPopup, SUBMENU_POS_WALLPAPER);
	if (hMenuWallpaper != NULL) {
		::AppendMenu(hMenuWallpaper, MF_SEPARATOR, 0, NULL);
		::AppendMenu(hMenuWallpaper, MF_STRING, IDM_SET_LOCK_SCREEN, CNLS::GetString(_T("Set as lock screen")));
	}

	if (!HelpersGUI::CreateUserCommandsMenu(hMenuUserCommands)) {
		::DeleteMenu(hMenuTrackPopup, SUBMENU_POS_USER_COMMANDS + 1, MF_BYPOSITION);
		::DeleteMenu(hMenuTrackPopup, SUBMENU_POS_USER_COMMANDS, MF_BYPOSITION);
		::DeleteMenu(hMenuTrackPopup, SUBMENU_POS_USER_COMMANDS - 1, MF_BYPOSITION);
	}
	if (!m_bFullScreenMode) {
		// Transition effect and speed only available in full screen mode
		::DeleteMenu(hMenuMovie, 9, MF_BYPOSITION);
		::DeleteMenu(hMenuMovie, 9, MF_BYPOSITION);
	} else {
		::CheckMenuItem(hMenuMovie, m_eTransitionEffect + IDM_EFFECT_NONE, MF_CHECKED);
		int nIndex = (m_nTransitionTime < 180) ? 0 : (m_nTransitionTime < 375) ? 1 : (m_nTransitionTime < 750) ? 2 : (m_nTransitionTime < 1500) ? 3 : 4;
		::CheckMenuItem(hMenuMovie, nIndex + IDM_EFFECTTIME_VERY_FAST, MF_CHECKED);
	}

	if (CParameterDB::This().IsEmpty()) ::EnableMenuItem(hMenuSettings, IDM_BACKUP_PARAMDB, MF_BYCOMMAND | MF_GRAYED);
	if (CSettingsProvider::This().StoreToEXEPath()) ::EnableMenuItem(hMenuSettings, IDM_UPDATE_USER_CONFIG, MF_BYCOMMAND | MF_GRAYED);
	if (m_bFullScreenMode) ::EnableMenuItem(hMenuZoom, IDM_FIT_WINDOW_TO_IMAGE, MF_BYCOMMAND | MF_GRAYED);
	if (!m_bFullScreenMode) ::EnableMenuItem(hMenuZoom, IDM_SPAN_SCREENS, MF_BYCOMMAND | MF_GRAYED);
	if (m_bFullScreenMode) ::EnableMenuItem(hMenuZoom, IDM_HIDE_TITLE_BAR, MF_BYCOMMAND | MF_GRAYED);

	::EnableMenuItem(hMenuMovie, IDM_SLIDESHOW_START, MF_BYCOMMAND | MF_GRAYED);
	::EnableMenuItem(hMenuMovie, IDM_MOVIE_START_FPS, MF_BYCOMMAND | MF_GRAYED);

	if (!CSettingsProvider::This().AllowEditGlobalSettings()) {
		::DeleteMenu(hMenuSettings, 0, MF_BYPOSITION);
	}

	bool bCanPaste = ::IsClipboardFormatAvailable(CF_DIB);
	if (!bCanPaste) ::EnableMenuItem(hMenuTrackPopup, IDM_PASTE, MF_BYCOMMAND | MF_GRAYED);

	bool bCanDoLosslessJPEGTransform = (m_pCurrentImage != NULL) && m_pCurrentImage->GetImageFormat() == IF_JPEG && !m_pCurrentImage->IsDestructivelyProcessed();

	if (!bCanDoLosslessJPEGTransform) ::EnableMenuItem(hMenuTrackPopup, SUBMENU_POS_TRANSFORM_LOSSLESS, MF_BYPOSITION | MF_GRAYED);

	if (m_pCurrentImage == NULL) {
		::EnableMenuItem(hMenuTrackPopup, IDM_SAVE, MF_BYCOMMAND | MF_GRAYED);
		::EnableMenuItem(hMenuTrackPopup, IDM_RELOAD, MF_BYCOMMAND | MF_GRAYED);
		//::EnableMenuItem(hMenuTrackPopup, IDM_EXPLORE, MF_BYCOMMAND | MF_GRAYED);  // can still show path to an image which could not be loaded.  If file doesn't exist, nothing happens anyways
		::EnableMenuItem(hMenuTrackPopup, IDM_PRINT, MF_BYCOMMAND | MF_GRAYED);
		::EnableMenuItem(hMenuTrackPopup, IDM_COPY, MF_BYCOMMAND | MF_GRAYED);
		::EnableMenuItem(hMenuTrackPopup, IDM_COPY_FULL, MF_BYCOMMAND | MF_GRAYED);
		::EnableMenuItem(hMenuTrackPopup, IDM_COPY_PATH, MF_BYCOMMAND | MF_GRAYED);
		::EnableMenuItem(hMenuTrackPopup, IDM_SAVE_PARAM_DB, MF_BYCOMMAND | MF_GRAYED);
		::EnableMenuItem(hMenuTrackPopup, IDM_CLEAR_PARAM_DB, MF_BYCOMMAND | MF_GRAYED);
		::EnableMenuItem(hMenuTrackPopup, SUBMENU_POS_ZOOM, MF_BYPOSITION  | MF_GRAYED);
		::EnableMenuItem(hMenuTrackPopup, SUBMENU_POS_MODDATE, MF_BYPOSITION  | MF_GRAYED);
		::EnableMenuItem(hMenuTrackPopup, SUBMENU_POS_TRANSFORM, MF_BYPOSITION  | MF_GRAYED);
		::EnableMenuItem(hMenuTrackPopup, SUBMENU_POS_WALLPAPER, MF_BYPOSITION | MF_GRAYED);
	} else {
		if (m_bKeepParams || m_pCurrentImage->IsClipboardImage() ||
			CParameterDB::This().FindEntry(m_pCurrentImage->GetPixelHash()) == NULL)
			::EnableMenuItem(hMenuTrackPopup, IDM_CLEAR_PARAM_DB, MF_BYCOMMAND | MF_GRAYED);
		if (m_bKeepParams || m_pCurrentImage->IsClipboardImage())
			::EnableMenuItem(hMenuTrackPopup, IDM_SAVE_PARAM_DB, MF_BYCOMMAND | MF_GRAYED);
		if (m_pCurrentImage->IsClipboardImage()) {
			::EnableMenuItem(hMenuTrackPopup, IDM_EXPLORE, MF_BYCOMMAND | MF_GRAYED);  // cannot explore clipboard image
			::EnableMenuItem(hMenuTrackPopup, IDM_COPY_PATH, MF_BYCOMMAND | MF_GRAYED);
			::EnableMenuItem(hMenuModDate, IDM_TOUCH_IMAGE, MF_BYCOMMAND | MF_GRAYED);
			::EnableMenuItem(hMenuModDate, IDM_TOUCH_IMAGE_EXIF, MF_BYCOMMAND | MF_GRAYED);
		}
		if (m_pCurrentImage->GetEXIFReader() == NULL || !m_pCurrentImage->GetEXIFReader()->GetAcquisitionTimePresent()) {
			::EnableMenuItem(hMenuModDate, IDM_TOUCH_IMAGE_EXIF, MF_BYCOMMAND | MF_GRAYED);
		}
		int windowsVersion = Helpers::GetWindowsVersion();
		if (m_pCurrentImage->IsClipboardImage() || (windowsVersion < 600 && m_pCurrentImage->GetImageFormat() != IF_WindowsBMP) || 
			(windowsVersion < 602 && !(m_pCurrentImage->GetImageFormat() == IF_WindowsBMP || m_pCurrentImage->GetImageFormat() == IF_JPEG)) ||
			!m_pCurrentImage->IsGDIPlusFormat()) {
			::EnableMenuItem(hMenuWallpaper, IDM_SET_WALLPAPER_ORIG, MF_BYCOMMAND | MF_GRAYED);
		}
	}
	if (!HelpersGUI::CreateOpenWithCommandsMenu(hMenuOpenWithCommands) || m_pCurrentImage == NULL) {
		::DeleteMenu(hMenuTrackPopup, SUBMENU_POS_OPENWITH, MF_BYPOSITION);
	}
	if (m_bMovieMode) {
		::EnableMenuItem(hMenuTrackPopup, IDM_SAVE, MF_BYCOMMAND | MF_GRAYED);
		::EnableMenuItem(hMenuTrackPopup, IDM_RELOAD, MF_BYCOMMAND | MF_GRAYED);
		::EnableMenuItem(hMenuTrackPopup, IDM_PRINT, MF_BYCOMMAND | MF_GRAYED);
		::EnableMenuItem(hMenuTrackPopup, IDM_BATCH_COPY, MF_BYCOMMAND | MF_GRAYED);
		::EnableMenuItem(hMenuTrackPopup, IDM_SAVE_PARAMETERS, MF_BYCOMMAND | MF_GRAYED);
		::EnableMenuItem(hMenuTrackPopup, IDM_SAVE_PARAM_DB, MF_BYCOMMAND | MF_GRAYED);
		::EnableMenuItem(hMenuTrackPopup, IDM_CLEAR_PARAM_DB, MF_BYCOMMAND | MF_GRAYED);
	} else {
		// Delete the 'Stop movie' menu entry if no movie is playing
		::DeleteMenu(hMenuTrackPopup, 0, MF_BYPOSITION);
		::DeleteMenu(hMenuTrackPopup, 0, MF_BYPOSITION);
	}

	// the file name over the image and the navigation panel are only used without status bar and toolbar (full screen)
	if (m_pChrome->IsEnabled() && !m_bFullScreenMode && m_pChrome->GetShowStatusBar()) {
		::DeleteMenu(hMenuTrackPopup, IDM_SHOW_FILENAME, MF_BYCOMMAND);
	}
	bool bRemoveNavPanel = m_pChrome->IsEnabled() && !m_bFullScreenMode && m_pChrome->GetShowToolbar();

	// Toolbar, status bar and side panel after 'Show navigation panel', so the toolbar can be switched on again from here.
	// Inserted last as the code above uses fixed menu positions.
	for (int i = 0; i < ::GetMenuItemCount(hMenuTrackPopup); i++) {
		if (::GetMenuItemID(hMenuTrackPopup, i) == IDM_SHOW_NAVPANEL) {
			::InsertMenu(hMenuTrackPopup, i + 1, MF_BYPOSITION | MF_STRING | (m_pChrome->GetShowSidePanel() ? MF_CHECKED : 0),
				IDM_TOGGLE_SIDEPANEL, CNLS::GetString(_T("Information panel")));
			::InsertMenu(hMenuTrackPopup, i + 1, MF_BYPOSITION | MF_STRING | (m_pChrome->GetShowStatusBar() ? MF_CHECKED : 0),
				IDM_TOGGLE_STATUSBAR, CNLS::GetString(_T("Status bar")));
			::InsertMenu(hMenuTrackPopup, i + 1, MF_BYPOSITION | MF_STRING | (m_pChrome->GetShowToolbar() ? MF_CHECKED : 0),
				IDM_TOGGLE_TOOLBAR, CNLS::GetString(_T("Toolbar")));
			if (bRemoveNavPanel) ::DeleteMenu(hMenuTrackPopup, i, MF_BYPOSITION);
			break;
		}
	}

	return hMenuTrackPopup;
}

// Make the text edit control for renaming image colored black/white
LRESULT CMainDlg::OnCtlColorEdit(UINT /*uMsg*/, WPARAM wParam, LPARAM /*lParam*/, BOOL& /*bHandled*/) {
	HDC hDC = (HDC) wParam;
	::SetTextColor(hDC, RGB(255, 255, 255));
	::SetBkColor(hDC, RGB(0, 0, 0));
	return (LRESULT)::GetStockObject(BLACK_BRUSH);
}

LRESULT CMainDlg::OnEraseBackground(UINT /*uMsg*/, WPARAM wParam, LPARAM /*lParam*/, BOOL& bHandled) {
	// prevent erasing background
	bHandled = TRUE;
	return TRUE;
}

LRESULT CMainDlg::OnOK(WORD /*wNotifyCode*/, WORD wID, HWND /*hWndCtl*/, BOOL& /*bHandled*/) {
	// NOP
	return 0;
}

LRESULT CMainDlg::OnCancel(WORD /*wNotifyCode*/, WORD wID, HWND /*hWndCtl*/, BOOL& /*bHandled*/) {
	CleanupAndTerminate();
	return 0;
}

///////////////////////////////////////////////////////////////////////////////////
// Static helpers for being called from UI controls
///////////////////////////////////////////////////////////////////////////////////

void CMainDlg::OnExecuteCommand(void* pContext, int nParameter, CButtonCtrl & sender) {
	((CMainDlg*)pContext)->ExecuteCommand(nParameter);
}

bool CMainDlg::IsCurrentImageFitToScreen(void* pContext) {
	CMainDlg* pThis = (CMainDlg*)pContext;
	return fabs(pThis->m_dZoom - pThis->GetZoomFactorForFitToScreen(false, true)) <= 0.01;
}

///////////////////////////////////////////////////////////////////////////////////
// Private
///////////////////////////////////////////////////////////////////////////////////

void CMainDlg::InvalidateHelpDlg() {
	if (m_pHelpDlg != NULL && !m_pHelpDlg->IsDestroyed()) {
		m_pHelpDlg->Invalidate();
	}
}

bool CMainDlg::CloseHelpDlg() {
	if (m_pHelpDlg != NULL && !m_pHelpDlg->IsDestroyed()) {
		m_pHelpDlg->DestroyDialog();
		delete m_pHelpDlg;
		m_pHelpDlg = NULL;
		return true;
	}
	return false;
}

void CMainDlg::ExecuteCommand(int nCommand) {
	if (nCommand == IDM_UNDO) {
		Undo();
		return;
	}
	if (nCommand == IDM_REDO) {
		Redo();
		return;
	}
	// the state before the outermost command is saved if the command changes it (editing values, rotation)
	bool bTrack = m_nCommandDepth == 0 && !m_bUndoing && m_pCurrentImage != NULL;
	CEditState before;
	CJPEGImage* pImageBefore = m_pCurrentImage;
	size_t nUndoBefore = m_undoStack.size();
	if (bTrack) {
		CaptureState(before, false);
	}
	m_nCommandDepth++;
	ExecuteCommandInternal(nCommand);
	m_nCommandDepth--;
	if (bTrack && m_pCurrentImage != NULL && m_pCurrentImage == pImageBefore && m_undoStack.size() == nUndoBefore) {
		CEditState after;
		CaptureState(after, false);
		if (!IsSameEditState(before, after)) {
			CUndoEntry entry;
			entry.Kind = UNDO_EDIT;
			entry.File = CurrentFileName(false);
			entry.State = before;
			PushUndoEntry(entry);
		}
	}
}

void CMainDlg::ExecuteCommandInternal(int nCommand) {
	if (nCommand >= IDM_CROPMODE_FREE && nCommand <= IDM_CROPMODE_USER) {
		m_nCropModeCommand = nCommand;
	}
	CSettingsProvider& sp = CSettingsProvider::This();
	InvalidateHelpDlg();
	switch (nCommand) {
		case IDM_HELP:
			// the old help window listed the shortcuts of the old version, the shortcut page shows the current ones
			MouseOn();
			if (SettingsEditor::EditShortcuts(m_hWnd)) {
				ApplyChangedSettings(std::vector<CString>(), true);
			}
			break;
		case IDM_HELP + 100000:
			if (m_pHelpDlg == NULL || m_pHelpDlg->IsDestroyed()) {
				delete m_pHelpDlg;
				m_pHelpDlg = new CHelpDlg(this);
				m_pHelpDlg->Create(m_hWnd);
				m_pHelpDlg->ShowWindow(SW_SHOWNORMAL);
			}
			else CloseHelpDlg();
			MouseOn();
			break;
		case IDM_TOGGLE:
			if (m_pFileList->FileMarkedForToggle()) {
				GotoImage(POS_Toggle);
			}
			break;
		case IDM_MARK_FOR_TOGGLE:
			if (m_pFileList->Current() != NULL && m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage()) {
				m_pFileList->MarkCurrentFile();
			}
			break;
		case IDM_MINIMIZE:
			this->ShowWindow(SW_MINIMIZE);
			break;
		case IDM_OPEN:
			OpenFileWithDialog(false, false);
			break;
		case IDM_EXPLORE:
			if (m_pCurrentImage != NULL && m_pCurrentImage->IsClipboardImage()) {
				// don't try to "Explore" path if clipboard image
				break;
			}
			// otherwise, allowed even for invalid file loads
			ExploreFile();
			break;
		case IDM_SAVE:
		case IDM_SAVE_SCREEN:
		case IDM_SAVE_ALLOW_NO_PROMPT:
			if (m_pCurrentImage != NULL) {
				if (nCommand == IDM_SAVE_ALLOW_NO_PROMPT && sp.SaveWithoutPrompt() && !m_pCurrentImage->IsClipboardImage()) {
					SaveImageNoPrompt(CurrentFileName(false), true);
				} else {
					SaveImage(nCommand != IDM_SAVE_SCREEN);
				}
			}
			break;
		case IDM_RELOAD:
			ReloadImage(false);
			break;
		case IDM_PRINT:
			if (m_pCurrentImage != NULL) {
				StopAnimation(); // stop any running animation
				if (m_pPrintImage->Print(this->m_hWnd, m_pCurrentImage, *m_pImageProcParams, CreateDefaultProcessingFlags(), m_pFileList->Current())) {
					this->Invalidate(FALSE);
				}
			}
			break;
		case IDM_COPY:
			if (m_pCurrentImage != NULL && HasTransparency() &&
				m_transparencyBackup.size() == (size_t)m_pCurrentImage->OrigWidth() * m_pCurrentImage->OrigHeight() * 4 &&
				m_transparencyMask.size() == (size_t)m_pCurrentImage->OrigWidth() * m_pCurrentImage->OrigHeight()) {
				// removed background: the whole image with transparency, so it can be pasted into documents and chats
				HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
				bool bCopied = CClipboard::CopyTransparentImageToClipboard(m_hWnd, &m_transparencyBackup[0], &m_transparencyMask[0],
					m_pCurrentImage->OrigWidth(), m_pCurrentImage->OrigHeight());
				::SetCursor(hOldCursor);
				m_pChrome->ShowMessage(CNLS::GetString(bCopied ? _T("The image was copied with transparency.") : _T("The image could not be copied to the clipboard.")));
			} else if (m_pCurrentImage != NULL) {
				CClipboard::CopyImageToClipboard(this->m_hWnd, m_pCurrentImage, m_pFileList->Current());
			}
			break;
		case IDM_COPY_FULL:
			if (m_pCurrentImage != NULL) {
				CClipboard::CopyFullImageToClipboard(this->m_hWnd, m_pCurrentImage, *m_pImageProcParams, CreateDefaultProcessingFlags(), m_pFileList->Current());
				this->Invalidate(FALSE);
			}
			break;
		case IDM_COPY_PATH:
			if (m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage()) {
				CClipboard::CopyPathToClipboard(this->m_hWnd, m_pCurrentImage, m_pFileList->Current());
			}
			break;
		case IDM_COPY_FILE:
			if (m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage() && m_pFileList->Current() != NULL) {
				m_pChrome->ShowMessage(CNLS::GetString(CClipboard::CopyFileToClipboard(m_hWnd, m_pFileList->Current()) ?
					_T("The file was copied, it can be pasted in Explorer, a mail or a chat.") : _T("The file could not be copied to the clipboard.")));
			}
			break;
		case IDM_COPY_TO_FOLDER:
		case IDM_MOVE_TO_FOLDER:
			CopyOrMoveToFolder(nCommand == IDM_MOVE_TO_FOLDER);
			break;
		case IDM_FILE_PROPERTIES:
			ShowFileProperties();
			break;
		case IDM_OPEN_WITH_OTHER_APP:
			OpenWithOtherApp();
			break;
		case IDM_FOLDER_GRID:
			ShowFolderGrid(!IsFolderGridActive());
			break;
		case IDM_TIMELINE:
			if (m_pFileList != NULL && m_pCurrentImage != NULL) {
				HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
				m_pFileList->SetSorting(Helpers::FS_DateTaken, true);
				::SetCursor(hOldCursor);
				ShowFolderGrid(true);
			}
			break;
		case IDM_SEARCH_PHOTOS:
			SearchPhotos();
			break;
		case IDM_DUPLICATE_FILE:
			DuplicateFile();
			break;
		case IDM_COPY_FILE_NAME:
			if (HasFileImage()) {
				LPCTSTR sTitle = m_pFileList->CurrentFileTitle();
				if (sTitle != NULL && CClipboard::CopyTextToClipboard(m_hWnd, sTitle)) {
					m_pChrome->ShowMessage(CString(CNLS::GetString(_T("Copied"))) + _T(": ") + sTitle);
				}
			}
			break;
		case IDM_GOTO_IMAGE:
			GotoImageNumber();
			break;
		case IDM_COPY_BASE64:
			CopyAsDataUri();
			break;
		case IDM_SET_LOCK_SCREEN:
			SetAsLockScreen();
			break;
		case IDM_PICK_COLOR:
			if (m_pCurrentImage != NULL) {
				m_bPickColor = !m_bPickColor;
				m_pChrome->ShowMessage(CNLS::GetString(m_bPickColor ? _T("Click on the image to copy the color, Esc cancels.") : _T("Color picker off")));
			}
			break;
		case IDM_SORT_DATE_TAKEN:
			if (m_pFileList != NULL) {
				HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
				m_pFileList->SetSorting(Helpers::FS_DateTaken, true); // oldest first, as in a photo album
				::SetCursor(hOldCursor);
				m_pChrome->ShowMessage(CNLS::GetString(_T("Sorted by date taken")));
				Invalidate(FALSE);
				m_pChrome->Paint();
			}
			break;
		case IDM_EDIT_TAGS:
			EditTags();
			break;
		case IDM_FILTER_BY_TAG:
			FilterByTag();
			break;
		case IDM_SHOW_ON_MAP:
			// location features removed in this build
			break;
		case IDM_STUDIO_EDIT:
			OpenInStudio();
			break;
		case IDM_STUDIO_COLLAGE: {
			std::vector<std::wstring> files;
			Studio::RunCollage(m_hWnd, files);
			break;
		}
		case IDM_OPEN_IN_NEW_WINDOW:
			if (m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage() && m_pFileList->Current() != NULL) {
				TCHAR sExe[MAX_PATH + 1] = { 0 };
				::GetModuleFileName(NULL, sExe, MAX_PATH);
				CString sParameters = CString(_T("\"")) + m_pFileList->Current() + _T("\" /newwindow");
				::ShellExecute(m_hWnd, _T("open"), sExe, sParameters, NULL, SW_SHOWNORMAL);
			}
			break;
		case IDM_CHECK_FOR_UPDATES:
			// offline build: no update check
			::MessageBox(m_hWnd, _T("Bu \u00e7evrimd\u0131\u015f\u0131 s\u00fcr\u00fcmde g\u00fcncelleme kontrol\u00fc yok. Program internete ba\u011flanmaz."),
				_T(APP_TITLE), MB_OK | MB_ICONINFORMATION);
			break;
		case IDM_PASTE:
			if (::IsClipboardFormatAvailable(CF_DIB)) {
				GotoImage(POS_Clipboard);
			}
			break;
		case IDM_BATCH_COPY:
			if (m_pCurrentImage != NULL) {
				BatchCopy();
			}
			break;
		case IDM_RENAME:
			m_pImageProcPanelCtl->EnterRenameCurrentFile();
			break;
		case IDM_MOVE_TO_RECYCLE_BIN:
		case IDM_MOVE_TO_RECYCLE_BIN_CONFIRM:
		case IDM_MOVE_TO_RECYCLE_BIN_CONFIRM_PERMANENT_DELETE:
			MouseOn();
			if (m_pCurrentImage != NULL && m_pFileList != NULL && !m_pCurrentImage->IsClipboardImage() && sp.AllowFileDeletion()) {
				LPCTSTR currentFileName = CurrentFileName(false);
				bool noConfirmation = nCommand == IDM_MOVE_TO_RECYCLE_BIN ||
					(nCommand == IDM_MOVE_TO_RECYCLE_BIN_CONFIRM_PERMANENT_DELETE && CFileList::DriveHasRecycleBin(currentFileName));
				// with a recycle bin the file can be restored: Enter confirms (default button), Esc cancels
				bool bHasRecycleBin = CFileList::DriveHasRecycleBin(currentFileName);
				LPCTSTR sQuestion = bHasRecycleBin ? _T("Move the current image to the recycle bin?") : _T("Do you really want to delete the current image file on disk?");
				if (noConfirmation || ConfirmDelete(m_hWnd, CString(CNLS::GetString(sQuestion)) + _T("\n\n") + currentFileName + _T("\n\n") +
						CNLS::GetString(_T("Enter or Del: delete, Esc: cancel")), bHasRecycleBin)) {
					CFileList* fileListOfDeletedImage = m_pFileList;
					CString sDeletedFile = currentFileName;
					GotoImage(POS_AwayFromCurrent, NO_REQUEST);
					if (m_pFileList->DeleteFile(sDeletedFile)) {
						if (bHasRecycleBin) {
							CUndoEntry entry;
							entry.Kind = UNDO_DELETE;
							entry.File = sDeletedFile;
							PushUndoEntry(entry);
						}
						fileListOfDeletedImage->Reload(NULL, false);
						m_pFileList->DeleteHistory(true);
						Invalidate();
						GotoImage(POS_Current);
					} else {
						Invalidate();
						if (m_pFileList->Current() == NULL) GotoImage(POS_First);
						else GotoImage(POS_Previous);
					}
				}
			}
			break;
		case IDM_SHOW_FILEINFO:
			if (m_pChrome->IsEnabled()) {
				// in window mode the information is on the side panel, the overlay over the image is only used in full screen mode
				if (m_pChrome->IsSidePanelExpanded() && !m_pChrome->IsEditTabShown()) {
					m_pChrome->SetSidePanelCollapsed(true);
				} else {
					m_pChrome->ShowSideTab(CWindowChrome::TAB_INFO);
				}
				Invalidate(FALSE);
				break;
			}
			m_pEXIFDisplayCtl->SetActive(!m_pEXIFDisplayCtl->IsActive());
			m_pNavPanelCtl->GetNavPanel()->GetBtnShowInfo()->SetActive(m_pEXIFDisplayCtl->IsActive());
			break;
		case IDM_SHOW_FILENAME:
			m_bShowFileName = !m_bShowFileName;
			this->Invalidate(FALSE);
			break;
		case IDM_SHOW_NAVPANEL:
			m_pNavPanelCtl->SetActive(!m_pNavPanelCtl->IsActive());
			break;
		case IDM_NEXT:
			GotoImage(POS_Next);
			break;
		case IDM_PREV:
			GotoImage(POS_Previous);
			break;
		case IDM_FIRST:
			GotoImage(POS_First);
			break;
		case IDM_LAST:
			GotoImage(POS_Last);
			break;
		case IDM_LOOP_FOLDER:
		case IDM_LOOP_RECURSIVELY:
		case IDM_LOOP_SIBLINGS:
			m_pFileList->SetNavigationMode(
				(nCommand == IDM_LOOP_FOLDER) ? Helpers::NM_LoopDirectory :
				(nCommand == IDM_LOOP_RECURSIVELY) ? Helpers::NM_LoopSubDirectories : 
				Helpers::NM_LoopSameDirectoryLevel);
			break;
		case IDM_SORT_MOD_DATE:
		case IDM_SORT_CREATION_DATE:
		case IDM_SORT_NAME:
		case IDM_SORT_RANDOM:
		case IDM_SORT_SIZE:
			m_pFileList->SetSorting(
				(nCommand == IDM_SORT_CREATION_DATE) ? Helpers::FS_CreationTime : 
				(nCommand == IDM_SORT_MOD_DATE) ? Helpers::FS_LastModTime : 
				(nCommand == IDM_SORT_RANDOM) ? Helpers::FS_Random : 
				(nCommand == IDM_SORT_SIZE) ? Helpers::FS_FileSize : Helpers::FS_FileName, m_pFileList->IsSortedAscending());
			if (m_pEXIFDisplayCtl->IsActive() || m_bShowFileName) {
				this->Invalidate(FALSE);
			}
			break;
		case IDM_SORT_RATING:
			// most stars first
			m_pFileList->SetSorting(Helpers::FS_Rating, false);
			m_pChrome->ShowMessage(CNLS::GetString(_T("Sorted by star rating")));
			Invalidate(FALSE);
			m_pChrome->Paint();
			break;
		case IDM_RATING_FILTER_0:
		case IDM_RATING_FILTER_1:
		case IDM_RATING_FILTER_2:
		case IDM_RATING_FILTER_3:
		case IDM_RATING_FILTER_4:
		case IDM_RATING_FILTER_5:
			if (m_pFileList != NULL && m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage()) {
				int nOldMin = CFileList::GetMinRating();
				int nMin = nCommand - IDM_RATING_FILTER_0;
				CString sCurrent = m_pFileList->Current() != NULL ? m_pFileList->Current() : _T("");
				HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
				CFileList::SetMinRating(nMin);
				m_pFileList->Reload(sCurrent, false);
				::SetCursor(hOldCursor);
				if (m_pFileList->Size() == 0) {
					// nothing to show, the filter is not used
					CFileList::SetMinRating(nOldMin);
					m_pFileList->Reload(sCurrent, false);
					m_pChrome->ShowMessage(CNLS::GetString(_T("No image of this folder has so many stars.")));
				} else {
					CString sMessage;
					if (nMin == 0) {
						sMessage.Format(CNLS::GetString(_T("All %d images are shown")), m_pFileList->Size());
					} else {
						sMessage.Format(CNLS::GetString(_T("%d images with %d stars or more are shown")), m_pFileList->Size(), nMin);
					}
					m_pChrome->ShowMessage(sMessage);
					if (m_pFileList->Current() == NULL || sCurrent.CompareNoCase(m_pFileList->Current()) != 0) {
						GotoImage(POS_Current); // the shown image was filtered out, the first of the list is shown
					}
				}
				Invalidate(FALSE);
				m_pChrome->Paint();
			}
			break;
		case IDM_SORT_ASCENDING:
		case IDM_SORT_DESCENDING:
			m_pFileList->SetSorting(m_pFileList->GetSorting(), nCommand == IDM_SORT_ASCENDING);
			if (m_pEXIFDisplayCtl->IsActive() || m_bShowFileName) {
				this->Invalidate(FALSE);
			}
			break;
		case IDM_STOP_MOVIE:
			StopMovieMode();
			break;
		case IDM_SLIDESHOW_RESUME:
			StartMovieMode(m_dMovieFPS);
			break;
		case IDM_SLIDESHOW_1:
		case IDM_SLIDESHOW_2:
		case IDM_SLIDESHOW_3:
		case IDM_SLIDESHOW_4:
		case IDM_SLIDESHOW_5:
		case IDM_SLIDESHOW_7:
		case IDM_SLIDESHOW_10:
		case IDM_SLIDESHOW_20:
			StartMovieMode(1.0/(nCommand - IDM_SLIDESHOW_START));
			break;
		case IDM_EFFECT_NONE:
		case IDM_EFFECT_BLEND:
		case IDM_EFFECT_SLIDE_RL:
		case IDM_EFFECT_SLIDE_LR:
		case IDM_EFFECT_SLIDE_TB:
		case IDM_EFFECT_SLIDE_BT:
		case IDM_EFFECT_ROLL_RL:
		case IDM_EFFECT_ROLL_LR:
		case IDM_EFFECT_ROLL_TB:
		case IDM_EFFECT_ROLL_BT:
		case IDM_EFFECT_SCROLL_RL:
		case IDM_EFFECT_SCROLL_LR:
		case IDM_EFFECT_SCROLL_TB:
		case IDM_EFFECT_SCROLL_BT:
			m_eTransitionEffect = (Helpers::ETransitionEffect)(nCommand - IDM_EFFECT_NONE);
			break;
		case IDM_EFFECTTIME_VERY_FAST:
		case IDM_EFFECTTIME_FAST:
		case IDM_EFFECTTIME_NORMAL:
		case IDM_EFFECTTIME_SLOW:
		case IDM_EFFECTTIME_VERY_SLOW:
			m_nTransitionTime = 125 * (1 << (nCommand - IDM_EFFECTTIME_VERY_FAST));
			break;
		case IDM_MOVIE_5_FPS:
		case IDM_MOVIE_10_FPS:
		case IDM_MOVIE_25_FPS:
		case IDM_MOVIE_30_FPS:
		case IDM_MOVIE_50_FPS:
		case IDM_MOVIE_100_FPS:
			StartMovieMode(nCommand - IDM_MOVIE_START_FPS);
			break;
		case IDM_SAVE_PARAM_DB:
			if (m_pCurrentImage != NULL && !m_bMovieMode && !m_bKeepParams) {
				CParameterDBEntry newEntry;
				EProcessingFlags procFlags = CreateProcessingFlags(m_bHQResampling, m_bAutoContrast, false, m_bLDC, false, m_bLandscapeMode);
				newEntry.InitFromProcessParams(*m_pImageProcParams, procFlags, m_pCurrentImage->IsAnimation() ? CRotationParams(m_nRotation) : CRotationParams(m_pCurrentImage->GetRotationParams(), m_nRotation));
				if ((m_bUserZoom || m_bUserPan) && !m_pCurrentImage->IsCropped()) {
					newEntry.InitGeometricParams(m_pCurrentImage->OrigSize(), m_dZoom, m_offsets, 
						m_bAutoFitWndToImage ? CMultiMonitorSupport::GetMonitorRect(m_hWnd).Size() : m_clientRect.Size(), m_bAutoFitWndToImage);
				}
				newEntry.SetHash(m_pCurrentImage->GetPixelHash());
				if (CParameterDB::This().AddEntry(newEntry)) {
					// these parameters need to be updated when image is reused from cache
					m_pCurrentImage->SetInitialParameters(*m_pImageProcParams, procFlags, m_nRotation, m_dZoom, m_offsets);
					m_pCurrentImage->SetIsInParamDB(true);
					m_pImageProcPanelCtl->ShowHideSaveDBButtons();
				}
			}
			break;
		case IDM_CLEAR_PARAM_DB:
			if (m_pCurrentImage != NULL && !m_bMovieMode && !m_bKeepParams) {
				if (CParameterDB::This().DeleteEntry(m_pCurrentImage->GetPixelHash())) {
					// restore initial parameters and realize the parameters
					EProcessingFlags procFlags = GetDefaultProcessingFlags(m_bLandscapeMode);
					m_pCurrentImage->RestoreInitialParameters(m_pFileList->Current(), 
						GetDefaultProcessingParams(), procFlags, 0, -1, CPoint(0, 0), CSize(0, 0), CSize(0, 0));
					*m_pImageProcParams = GetDefaultProcessingParams();
					// Sunset and night shot detection may has changed this
					m_pImageProcParams->LightenShadows = m_pCurrentImage->GetInitialProcessParams().LightenShadows;
					InitFromProcessingFlags(procFlags, m_bHQResampling, m_bAutoContrast, m_bAutoContrastSection, m_bLDC, m_bLandscapeMode);
					m_nRotation = m_pCurrentImage->GetInitialRotation();
					m_nUserRotation = 0;
					m_dZoom = -1;
					m_pCurrentImage->SetIsInParamDB(false);
					m_pImageProcPanelCtl->ShowHideSaveDBButtons();
					if (fabs(m_pCurrentImage->GetRotationParams().FreeRotation) > 0.009) {
						ReloadImage(false); // free rotation cannot be restored, needs reload
					}
					this->Invalidate(FALSE);
				}
			}
			break;
		case IDM_ROTATE_90:
		case IDM_ROTATE_270:
			if (m_pCurrentImage != NULL) {
				uint32 nRotationDelta = (nCommand == IDM_ROTATE_90) ? 90 : 270;
				m_nRotation = (m_nRotation + nRotationDelta) % 360;
				m_nUserRotation = (m_nUserRotation + nRotationDelta) % 360;
				m_pCurrentImage->Rotate(nRotationDelta);
				if (!IsAdjustWindowToImage()) m_dZoom = -1;
				m_bUserZoom = false;
				m_bUserPan = false;
				AdjustWindowToImage(false);
				this->Invalidate(FALSE);
			}
			break;
		case IDM_ROTATE:
			m_pCropCtl->AbortCropping();
			GetRotationPanelCtl()->SetVisible(true);
			break;
		case IDM_CHANGESIZE:
			if (m_pCurrentImage != NULL) {
				MouseOn();
				CResizeDlg dlgResize(m_pCurrentImage->OrigSize());
				if (dlgResize.DoModal(m_hWnd) == IDOK) {
					HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
					PushUndo(true);
					m_pCurrentImage->ResizeOriginalPixels(dlgResize.GetFilter(), dlgResize.GetNewSize());
					::SetCursor(hOldCursor);
					m_pImageProcPanelCtl->ShowHideSaveDBButtons();
					this->Invalidate(FALSE);
				}
			}
			break;
		case IDM_PERSPECTIVE:
			m_pCropCtl->AbortCropping();
			GetTiltCorrectionPanelCtl()->SetVisible(true);
			break;
		case IDM_MIRROR_H:
		case IDM_MIRROR_V:
			if (m_pCurrentImage != NULL) {
				PushUndo(true);
				m_pCurrentImage->Mirror(nCommand == IDM_MIRROR_H);
				m_pImageProcPanelCtl->ShowHideSaveDBButtons();
				this->Invalidate(FALSE);
			}
			break;
		case IDM_ROTATE_90_LOSSLESS:
		case IDM_ROTATE_90_LOSSLESS_CONFIRM:
		case IDM_ROTATE_270_LOSSLESS:
		case IDM_ROTATE_270_LOSSLESS_CONFIRM:
		case IDM_ROTATE_180_LOSSLESS:
		case IDM_MIRROR_H_LOSSLESS:
		case IDM_MIRROR_V_LOSSLESS:
			if (m_pCurrentImage != NULL && m_pCurrentImage->GetImageFormat() == IF_JPEG) {
				bool bCanTransformWithoutCrop = m_pCurrentImage->CanUseLosslessJPEGTransformations();
				bool bAskIfToCrop = !(bCanTransformWithoutCrop ||sp.CropWithoutPromptLosslessJPEG());
				bool bPerformTransformation = true;
				bool bCrop = false;
				MouseOn();
				if (bAskIfToCrop) {
					bCrop = IDYES == ::MessageBox(m_hWnd, CString(CNLS::GetString(_T("Image width and height must be dividable by the JPEG block size (8 or 16) for lossless transformations!"))) + _T("\n") +
						CNLS::GetString(_T("The transformation can be applied if the image is cropped to the next matching size but this will remove some border pixels.")) + _T("\n") +
						CNLS::GetString(_T("Crop the image and apply transformation? Cropping cannot be undone!")) + _T("\n\n") +
						CNLS::GetString(_T("Note: Set the key 'CropWithoutPromptLosslessJPEG=true' in the INI file to always crop without showing this message.")), 
						CNLS::GetString(_T("Lossless JPEG transformations")), MB_YESNO | MB_ICONEXCLAMATION | MB_DEFBUTTON2);
				}
				if (!bAskIfToCrop || bCrop) {
					if (!bAskIfToCrop && (nCommand == IDM_ROTATE_90_LOSSLESS_CONFIRM || nCommand == IDM_ROTATE_270_LOSSLESS_CONFIRM)) {
						LPCTSTR sConfirmMsg = (nCommand == IDM_ROTATE_90_LOSSLESS_CONFIRM) ?
							CNLS::GetString(_T("Rotate current file on disk lossless by 90 deg (W/H must be multiple of 16)")) :
							CNLS::GetString(_T("Rotate current file on disk lossless by 270 deg (W/H must be multiple of 16)"));
						bPerformTransformation = IDYES == ::MessageBox(m_hWnd, 
							sConfirmMsg, CNLS::GetString(_T("Confirm")), MB_YESNOCANCEL | MB_ICONWARNING);
					}
					if (bPerformTransformation) {
						CJPEGLosslessTransform::EResult eResult =
							CJPEGLosslessTransform::PerformTransformation(m_pFileList->Current(), m_pFileList->Current(), HelpersGUI::CommandIdToLosslessTransformation(nCommand), bCrop || sp.CropWithoutPromptLosslessJPEG());
						if (eResult != CJPEGLosslessTransform::Success) {
							::MessageBox(m_hWnd, CString(CNLS::GetString(_T("Performing the lossless transformation failed!"))) +
								_T("\n") + CNLS::GetString(_T("Reason:")) + _T(" ") + HelpersGUI::LosslessTransformationResultToString(eResult),
								CNLS::GetString(_T("Lossless JPEG transformations")), MB_OK | MB_ICONWARNING);
						} else {
							if (!m_bUndoing && !(bCrop || (!bCanTransformWithoutCrop && sp.CropWithoutPromptLosslessJPEG()))) {
								CUndoEntry entry;
								entry.Kind = UNDO_LOSSLESS;
								entry.File = m_pFileList->Current();
								entry.Command = (nCommand == IDM_ROTATE_90_LOSSLESS || nCommand == IDM_ROTATE_90_LOSSLESS_CONFIRM) ? IDM_ROTATE_270_LOSSLESS :
									(nCommand == IDM_ROTATE_270_LOSSLESS || nCommand == IDM_ROTATE_270_LOSSLESS_CONFIRM) ? IDM_ROTATE_90_LOSSLESS : nCommand;
								PushUndoEntry(entry);
							}
							ReloadImage(false); // reload current image
						}
					}
				}
			}
			break;
		case IDM_AUTO_CORRECTION:
			m_bAutoContrastSection = false;
			m_bAutoContrast = !m_bAutoContrast;
			this->Invalidate(FALSE);
			break;
		case IDM_AUTO_CORRECTION_SECTION:
			m_bAutoContrast = true;
			m_bAutoContrastSection = !m_bAutoContrastSection;
			this->Invalidate(FALSE);
			break;
		case IDM_LDC:
			m_bLDC = !m_bLDC;
			this->Invalidate(FALSE);
			break;
		case IDM_LANDSCAPE_MODE:
			m_bLandscapeMode = !m_bLandscapeMode;
			m_pNavPanelCtl->GetNavPanel()->GetBtnLandscapeMode()->SetActive(m_bLandscapeMode);
			if (m_bLandscapeMode) {
				*m_pImageProcParams = _SetLandscapeModeParams(true, *m_pImageProcParams);
				if (m_pCurrentImage != NULL) {
					m_pImageProcParams->LightenShadows *= m_pCurrentImage->GetLightenShadowFactor();
				}
				m_bLDC = true;
				m_bAutoContrast = true;
			} else {
				EProcessingFlags eProcFlags = GetDefaultProcessingFlags(false);
				CImageProcessingParams ipa = GetDefaultProcessingParams();
				if (m_pCurrentImage != NULL) {
					m_pCurrentImage->GetFileParams(m_pFileList->Current(), eProcFlags, ipa);
				}
				m_bLDC = GetProcessingFlag(eProcFlags, PFLAG_LDC);
				m_bAutoContrast = GetProcessingFlag(eProcFlags, PFLAG_AutoContrast);
				*m_pImageProcParams = ipa;
			}
			this->Invalidate(FALSE);
			break;
		case IDM_KEEP_PARAMETERS:
			m_bKeepParams = !m_bKeepParams;
			m_pNavPanelCtl->GetNavPanel()->GetBtnKeepParams()->SetActive(m_bKeepParams);
			if (m_bKeepParams) {
				*m_pImageProcParamsKept = *m_pImageProcParams;
				m_eProcessingFlagsKept = CreateProcessingFlags(m_bHQResampling, m_bAutoContrast, false, m_bLDC, m_bKeepParams, m_bLandscapeMode);
				m_dZoomKept = (m_bUserZoom || IsAdjustWindowToImage()) ? m_dZoom : -1;
				m_offsetKept = m_bUserPan ? m_offsets : CPoint(0, 0);
			}
			m_pImageProcPanelCtl->ShowHideSaveDBButtons();
			break;
		case IDM_SAVE_PARAMETERS:
			SaveParameters();
			break;
		case IDM_FIT_TO_SCREEN:
		case IDM_FIT_TO_SCREEN_NO_ENLARGE:
			ResetZoomToFitScreen(false, nCommand == IDM_FIT_TO_SCREEN, true);
			break;
		case IDM_FILL_WITH_CROP:
			ResetZoomToFitScreen(true, true, true);
			break;
		case IDM_TOGGLE_FIT_TO_SCREEN_100_PERCENTS:
		case IDM_TOGGLE_FILL_WITH_CROP_100_PERCENTS:
			if (fabs(m_dZoom - 1) < 0.01) {
				ResetZoomToFitScreen(nCommand == IDM_TOGGLE_FILL_WITH_CROP_100_PERCENTS, true, true);
			} else {
				ResetZoomTo100Percents(m_bMouseOn);
			}
			break;
		case IDM_SPAN_SCREENS:
			if (m_bFullScreenMode && CMultiMonitorSupport::IsMultiMonitorSystem()) {
				m_dZoom = -1.0;
				this->Invalidate(FALSE);
				if (m_bSpanVirtualDesktop) {
					this->SetWindowPlacement(&m_storedWindowPlacement);
				} else {
					this->GetWindowPlacement(&m_storedWindowPlacement);
					CRect rectAllScreens = CMultiMonitorSupport::GetVirtualDesktop();
					this->SetWindowPos(HWND_TOP, &rectAllScreens, SWP_NOZORDER);
				}
				m_bSpanVirtualDesktop = !m_bSpanVirtualDesktop;
				this->GetClientRect(&m_clientRect);
			}
			break;
		case IDM_FULL_SCREEN_MODE:
			m_bFullScreenMode = !m_bFullScreenMode;
			m_pChrome->SyncBorderSize();
			m_dZoomAtResizeStart = 1.0;
			if (!m_bFullScreenMode) {
				CRect windowRect;

				// restore hidden title bar if enabled
				SetCurrentWindowStyle();

				HICON hIconSmall = (HICON)::LoadImage(_Module.GetResourceInstance(), MAKEINTRESOURCE(IDR_MAINFRAME), 
					IMAGE_ICON, ::GetSystemMetrics(SM_CXSMICON), ::GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
				SetIcon(hIconSmall, FALSE);
				CRect defaultWindowRect = CMultiMonitorSupport::GetDefaultWindowRect();
				double dZoom = -1;
				windowRect = sp.ExplicitWindowRect() ?
					defaultWindowRect :
					Helpers::GetWindowRectMatchingImageSize(
						m_hWnd,
						CSize(MIN_WND_WIDTH, MIN_WND_HEIGHT),
						defaultWindowRect.Size(),
						dZoom, m_pCurrentImage, false, true, m_bWindowBorderless);
				this->SetWindowPos(HWND_TOP, windowRect.left, windowRect.top, windowRect.Width(), windowRect.Height(), SWP_NOZORDER | SWP_NOCOPYBITS);
				this->MouseOn();
				m_bSpanVirtualDesktop = false;
			} else {
				if (!IsZoomed() && sp.ExplicitWindowRect()) {
					// Save the old window rect to be able to restore it
					CRect rect;
					GetWindowRect(&rect);
					CMultiMonitorSupport::SetDefaultWindowRect(rect);
				}
				HMONITOR hMonitor = ::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST);
				MONITORINFO monitorInfo;
				monitorInfo.cbSize = sizeof(MONITORINFO);
				if (::GetMonitorInfo(hMonitor, &monitorInfo)) {
					CRect monitorRect(&(monitorInfo.rcMonitor));
					this->SetWindowLongW(GWL_STYLE, WS_VISIBLE);
					this->SetWindowPos(HWND_TOP, monitorRect.left, monitorRect.top, monitorRect.Width(), monitorRect.Height(), SWP_NOZORDER | SWP_NOCOPYBITS);
				}
				this->MouseOn();
			}
			m_dZoom = -1;
			StartLowQTimer(ZOOM_TIMEOUT);
			this->SetWindowPos(NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOCOPYBITS | SWP_FRAMECHANGED);
			break;
		case IDM_HIDE_TITLE_BAR:
			if (!m_bFullScreenMode) {
				// only available when full screen mode is not active

				m_bWindowBorderless = !m_bWindowBorderless;
				m_pChrome->SyncBorderSize();
				SetCurrentWindowStyle();

				// get the size of the border to shift the window pos downwards
				int windowCaptionHeight = Helpers::GetWindowCaptionSize();
				double dZoom = -1;
				CRect windowRect = Helpers::GetWindowRectMatchingImageSize(
					m_hWnd, CSize(MIN_WND_WIDTH, MIN_WND_HEIGHT), HUGE_SIZE, dZoom, m_pCurrentImage, false, true, m_bWindowBorderless);

				// don't try to adjust for an image that isn't loaded!
				if (m_pCurrentImage != NULL)
				{
					// this is the new top to move it to so that the experience seems seamless
					int newTop;
					int t = m_pCurrentImage->OrigHeight();

					// these are experimental values figured out through trial and error
					// it appears if the caption size is odd, and just using /2,
					// it causes the window to shift up one pixel at a time when going between borderless and not borderless repeatedly
					// in other cases, it shifts downwards depending on rounding errors resizing the window and image... hard to hunt down but it's as good as it can get right now
					if (windowCaptionHeight % 2 == 0) {
						newTop = m_bWindowBorderless ?
							windowRect.top + (windowCaptionHeight / 2) :
							windowRect.top - (windowCaptionHeight / 2);
					} else {
						newTop = m_bWindowBorderless ?
							windowRect.top + (windowCaptionHeight / 2) :
							windowRect.top - (windowCaptionHeight / 2) + 1;
					}

					// tell the window the Frame has changed, not sure if it makes a difference
					this->SetWindowPos(HWND_TOP, windowRect.left, newTop, windowRect.Width(), windowRect.Height(), SWP_NOZORDER | SWP_NOCOPYBITS | SWP_FRAMECHANGED);

					// don't auto adjust unless auto is selected in options
					if (IsAdjustWindowToImage() && !(m_bAutoFitWndToImage && !IsImageExactlyFittingWindow())) {
						AdjustWindowToImage(false);
						this->Invalidate(FALSE);
					}

					StartLowQTimer(ZOOM_TIMEOUT);  // trigger a redraw as if zoom changed (might not be necessary)
				} else {
					m_pChrome->UpdateFrame(); // shows or hides toolbar, status bar and side panel
				}
			}

			break;
		case IDM_ALWAYS_ON_TOP:
			ToggleAlwaysOnTop();

			break;
		case IDM_FIT_WINDOW_TO_IMAGE:
			// Note: If auto fit is on but the window size does not match the image size (due to manual window resizing), restore window to image
			if (!(m_bAutoFitWndToImage && !IsImageExactlyFittingWindow()))
				m_bAutoFitWndToImage = !m_bAutoFitWndToImage;
			AdjustWindowToImage(false);
			break;
		case IDM_ZOOM_400:
			AnimateZoom(4.0, false, m_bMouseOn, true);
			break;
		case IDM_ZOOM_200:
			AnimateZoom(2.0, false, m_bMouseOn, true);
			break;
		case IDM_ZOOM_100:
			ResetZoomTo100Percents(m_bMouseOn);
			break;
		case IDM_ZOOM_50:
			AnimateZoom(0.5, false, m_bMouseOn, true);
			break;
		case IDM_ZOOM_25:
			AnimateZoom(0.25, false, m_bMouseOn, true);
			break;
		case IDM_ZOOM_INC:
		case IDM_ZOOM_DEC:
			AnimateZoom((nCommand == IDM_ZOOM_INC) ? 1 : -1, true, m_bMouseOn, true);
			break;
		case IDM_ZOOM_MODE:
			m_bZoomModeOnLeftMouse = !m_bZoomModeOnLeftMouse;
			m_pNavPanelCtl->GetNavPanel()->GetBtnZoomMode()->SetActive(m_bZoomModeOnLeftMouse);
			break;
		case IDM_AUTO_ZOOM_FIT_NO_ZOOM:
		case IDM_AUTO_ZOOM_FILL_NO_ZOOM:
		case IDM_AUTO_ZOOM_FIT:
		case IDM_AUTO_ZOOM_FILL:
			{
				Helpers::EAutoZoomMode eAutoZoomMode = (Helpers::EAutoZoomMode)((nCommand - IDM_AUTO_ZOOM_FIT_NO_ZOOM) / 10);
				if (m_eAutoZoomModeFullscreen == m_eAutoZoomModeWindowed)
					m_eAutoZoomModeFullscreen = m_eAutoZoomModeWindowed = eAutoZoomMode;
				else if (m_bFullScreenMode)
					m_eAutoZoomModeFullscreen = eAutoZoomMode;
				else
					m_eAutoZoomModeWindowed = eAutoZoomMode;
				m_dZoom = -1.0;
				m_offsets = CPoint(0, 0);
				this->Invalidate(FALSE);
				AdjustWindowToImage(false);
				break;
			}
		case IDM_EDIT_USER_CONFIG:
			ExecuteCommandInternal(IDM_SETTINGS); // the settings window has all settings of the user INI file
			break;
		case IDM_EDIT_GLOBAL_CONFIG:
			EditINIFile(true);
			break;
		case IDM_UPDATE_USER_CONFIG:
			if (::MessageBox(m_hWnd, CString(CNLS::GetString(_T("Update user settings with new settings from settings template file?"))) + _T('\n') +
				CNLS::GetString(_T("All existing user settings will be preserved.")), _T(APP_TITLE), MB_YESNOCANCEL | MB_ICONQUESTION) == IDYES) {
				CSettingsProvider::This().UpdateUserSettings();
			}
			break;
		case IDM_MANAGE_OPEN_WITH_MENU:
			{
				CManageOpenWithDlg dlgManageOpenWithMenu;
				dlgManageOpenWithMenu.DoModal();
			}
			break;
		case IDM_SET_AS_DEFAULT_VIEWER:
			SetAsDefaultViewer();
			break;
		case IDM_BACKUP_PARAMDB:
			CParameterDB::This().BackupParamDB(m_hWnd);
			break;
		case IDM_RESTORE_PARAMDB:
			CParameterDB::This().RestoreParamDB(m_hWnd);
			break;
		case IDM_ABOUT:
			{
				MouseOn();
				HMODULE hMod = ::LoadLibrary(_T("RICHED32.DLL"));
				CAboutDlg dlgAbout;
				dlgAbout.DoModal();
				::FreeLibrary(hMod);
			}
			break;
		case IDM_EXIT:
			if (ConfirmDiscardEdits()) {
				CleanupAndTerminate();
			}
			break;
		case IDM_DEFAULT_ESC:
			if (m_bTextLayer) {
				EndTextLayer();
			} else if (m_bPickColor) {
				m_bPickColor = false;
				m_pChrome->ShowMessage(CNLS::GetString(_T("Color picker off")));
			} else if (m_bStartScreen && m_pCurrentImage != NULL) {
				// back to the image
				m_bStartScreen = false;
				this->Invalidate(FALSE);
			} else if (m_bMovieMode) {
				if (m_bAutoExit)
					CleanupAndTerminate();
				else
					StopMovieMode(); // stop any running movie/slideshow
			} else if (m_bIsAnimationPlaying) {
				if (m_bAutoExit)
					CleanupAndTerminate();
				else
					StopAnimation(); // stop any running animation
			} else if (m_bCompareMode) {
				ExecuteCommandInternal(IDM_COMPARE_BEFORE_AFTER); // leaves the comparison
			} else if (m_bCropTool) {
				ExecuteCommandInternal(IDM_TOGGLE_CROP_TOOL);
			} else if (IsDrawMode()) {
				m_pAnnotations->SetTool(CAnnotations::TOOL_NONE);
				m_pChrome->Paint();
			} else if (m_bFullScreenMode && !m_bAutoExit) {
				// full screen is left first, also if Esc closes the window (EscapeClosesWindow)
				ExecuteCommandInternal(IDM_FULL_SCREEN_MODE);
			} else if (!m_pChrome->IsEnabled() || CSettingsProvider::This().EscapeClosesWindow()) {
				CleanupAndTerminate();
			}
			break;
		case IDM_ZOOM_SEL:
			ZoomToSelection();
			break;
		case IDM_CROP_SEL:
			if (m_pCurrentImage != NULL) {
				PushUndo(true);
				m_pCurrentImage->Crop(m_pCropCtl->GetImageCropRect(false));
				m_pImageProcPanelCtl->ShowHideSaveDBButtons();
				this->Invalidate(FALSE);
				AdjustWindowToImage(false);
			}
			break;
		case IDM_LOSSLESS_CROP_SEL:
			m_pCropCtl->CropLossless();
			break;
		case IDM_COPY_SEL:
			if (m_pCurrentImage != NULL) {
				CClipboard::CopyFullImageToClipboard(this->m_hWnd, m_pCurrentImage, *m_pImageProcParams, 
					CreateDefaultProcessingFlags(),
					m_pCropCtl->GetImageCropRect(false), NULL);
				this->Invalidate(FALSE);
			}
			break;
		case IDM_CROPMODE_FREE:
			m_pCropCtl->SetCropMode(CCropCtl::CM_Free);

			break;
		case IDM_CROPMODE_FIXED_SIZE:
			{
				CCropSizeDlg dlgSetCropSize;
				dlgSetCropSize.DoModal();
			}
			m_pCropCtl->SetCropMode(CCropCtl::CM_FixedSize);
			break;
		case IDM_CROPMODE_5_4:
			m_pCropCtl->SetCropRectAR(CSize(5, 4)); // 1.25
			break;
		case IDM_CROPMODE_4_3:
			m_pCropCtl->SetCropRectAR(CSize(4, 3)); // 1.333333333333333333
			break;
		case IDM_CROPMODE_7_5:
			m_pCropCtl->SetCropRectAR(CSize(7, 5)); // 1.4
			break;
		case IDM_CROPMODE_3_2:
			m_pCropCtl->SetCropRectAR(CSize(3, 2)); // 1.5
			break;
		case IDM_CROPMODE_16_9:
			m_pCropCtl->SetCropRectAR(CSize(16, 9)); // 1.777777777777777778
			break;
		case IDM_CROPMODE_16_10:
			m_pCropCtl->SetCropRectAR(CSize(16, 10)); // 1.6
			break;
		case IDM_CROPMODE_1_1:
			m_pCropCtl->SetCropRectAR(CSize(1, 1));
			break;
		case IDM_CROPMODE_USER:
			m_pCropCtl->SetCropRectAR(sp.UserCropAspectRatio());
			break;
		case IDM_CROPMODE_IMAGE:
			m_pCropCtl->SetCropMode(CCropCtl::CM_FixedAspectRatioImage);
			break;
		case IDM_TOUCH_IMAGE:
		case IDM_TOUCH_IMAGE_EXIF:
			if (m_pCurrentImage != NULL) {
				LPCTSTR strFileName = CurrentFileName(false);
				bool bOk;
				if (nCommand == IDM_TOUCH_IMAGE_EXIF) {
					bOk = EXIFHelpers::SetModificationDateToEXIF(strFileName, m_pCurrentImage);
				} else {
					SYSTEMTIME st;
					::GetSystemTime(&st);  // gets current time
					bOk = EXIFHelpers::SetModificationDate(strFileName, st);
				}
				if (bOk) {
					m_pFileList->ModificationTimeChanged();
					if (m_pEXIFDisplayCtl->IsActive()) {
						this->Invalidate(FALSE);
					}
				}
			}
			break;
		case IDM_TOUCH_IMAGE_EXIF_FOLDER:
			if (m_pCurrentImage != NULL && m_pFileList->CurrentDirectory() != NULL) {
				MouseOn();
				EXIFHelpers::EXIFResult result = EXIFHelpers::SetModificationDateToEXIFAllFiles(m_pFileList->CurrentDirectory());
				TCHAR buff1[128];
				_stprintf_s(buff1, 128, CNLS::GetString(_T("Number of JPEG files in folder: %d")), result.NumberOfSucceededFiles + result.NumberOfFailedFiles);
				TCHAR buff2[256];
				_stprintf_s(buff2, 256, CNLS::GetString(_T("EXIF date successfully set on %d images, failed on %d images")), result.NumberOfSucceededFiles, result.NumberOfFailedFiles);
				::MessageBox(m_hWnd, CString(buff1) + _T('\n') + buff2, _T(APP_TITLE), MB_OK | MB_ICONINFORMATION);
				m_pFileList->Reload();
				if (m_pEXIFDisplayCtl->IsActive()) {
					this->Invalidate(FALSE);
				}
			}
			break;
		case IDM_CONTRAST_CORRECTION_INC:
		case IDM_CONTRAST_CORRECTION_DEC:
			if (m_bAutoContrast) {
				double dInc = (nCommand == IDM_CONTRAST_CORRECTION_INC) ? 0.05 : -0.05;
				m_pImageProcParams->ContrastCorrectionFactor = max(0.0, min(1.0, m_pImageProcParams->ContrastCorrectionFactor + dInc));
				this->Invalidate(FALSE);
			}
			break;
		case IDM_COLOR_CORRECTION_INC:
		case IDM_COLOR_CORRECTION_DEC:
			if (m_bAutoContrast) {
				double dInc = (nCommand == IDM_COLOR_CORRECTION_INC) ? 0.05 : -0.05;
				m_pImageProcParams->ColorCorrectionFactor = max(-0.5, min(0.5, m_pImageProcParams->ColorCorrectionFactor + dInc));
				this->Invalidate(FALSE);
			}
			break;
		case IDM_CONTRAST_INC:
		case IDM_CONTRAST_DEC:
			AdjustContrast((nCommand == IDM_CONTRAST_INC)? CONTRAST_INC : -CONTRAST_INC);
			break;
		case IDM_GAMMA_INC:
		case IDM_GAMMA_DEC:
			AdjustGamma((nCommand == IDM_GAMMA_INC)? 1.0/GAMMA_FACTOR : GAMMA_FACTOR);
			break;
		case IDM_LDC_SHADOWS_INC:	
		case IDM_LDC_SHADOWS_DEC:
		case IDM_LDC_HIGHLIGHTS_INC:
		case IDM_LDC_HIGHLIGHTS_DEC:
			AdjustLDC((nCommand == IDM_LDC_HIGHLIGHTS_INC || nCommand == IDM_LDC_HIGHLIGHTS_DEC) ? DARKEN_HIGHLIGHTS : BRIGHTEN_SHADOWS,
				(nCommand == IDM_LDC_SHADOWS_INC || nCommand == IDM_LDC_HIGHLIGHTS_INC) ? LDC_INC : -LDC_INC);
			break;
		case IDM_TOGGLE_RESAMPLING_QUALITY:
			m_bHQResampling = !m_bHQResampling;
			this->Invalidate(FALSE);
			break;
		case IDM_TOGGLE_MONITOR:
			ToggleMonitor();
			break;
		case IDM_EXCHANGE_PROC_PARAMS:
			ExchangeProcessingParams();
			break;
		case IDM_PAN_UP:
		case IDM_PAN_DOWN:
		case IDM_PAN_RIGHT:
		case IDM_PAN_LEFT:
			PerformPan((nCommand == IDM_PAN_LEFT) ? PAN_STEP : (nCommand == IDM_PAN_RIGHT) ? -PAN_STEP : 0,
				(nCommand == IDM_PAN_UP) ? PAN_STEP : (nCommand == IDM_PAN_DOWN) ? -PAN_STEP : 0, false);
			break;
		case IDM_SHARPEN_INC:
		case IDM_SHARPEN_DEC:
			AdjustSharpen((nCommand == IDM_SHARPEN_INC) ? SHARPEN_INC : -SHARPEN_INC);
			break;
		case IDM_CONTEXT_MENU:
			BOOL bNotUsed;
			OnContextMenu(0, 0, (m_nMouseX & 0xFFFF) | ((m_nMouseY & 0xFFFF) << 16), bNotUsed);
			break;
		case IDM_SET_WALLPAPER_ORIG:
			if (m_pFileList->Current() != NULL && m_pCurrentImage != NULL) {
				SetDesktopWallpaper::SetFileAsWallpaper(*m_pCurrentImage, m_pFileList->Current());
			}
			break;
		case IDM_SET_WALLPAPER_DISPLAY:
			if (m_pCurrentImage != NULL) {
				SetDesktopWallpaper::SetProcessedImageAsWallpaper(*m_pCurrentImage);
			}
			break;
		case IDM_TOGGLE_TOOLBAR:
			m_pChrome->SetShowToolbar(!m_pChrome->GetShowToolbar());
			Invalidate(FALSE);
			break;
		case IDM_TOGGLE_STATUSBAR:
			m_pChrome->SetShowStatusBar(!m_pChrome->GetShowStatusBar());
			Invalidate(FALSE);
			break;
		case IDM_TOGGLE_SIDEPANEL:
			// closing keeps the narrow strip with the tabs and shortcuts
			if (!m_pChrome->GetShowSidePanel()) {
				m_pChrome->SetShowSidePanel(true);
				m_pChrome->SetSidePanelCollapsed(false);
			} else {
				m_pChrome->SetSidePanelCollapsed(!m_pChrome->GetSidePanelCollapsed());
			}
			Invalidate(FALSE);
			break;
		case IDM_TOGGLE_EDITPANEL:
			if (m_pChrome->IsEnabled()) {
				// the sliders are on the edit tab of the side panel, the panel over the image is not needed
				m_pImageProcPanelCtl->SetPinned(false);
				m_pChrome->ShowSideTab(m_pChrome->IsEditTabShown() ? CWindowChrome::TAB_INFO : CWindowChrome::TAB_EDIT);
				Invalidate(FALSE);
			} else {
				m_pImageProcPanelCtl->SetPinned(!m_pImageProcPanelCtl->IsPinned());
			}
			m_pChrome->Paint();
			break;
		case IDM_TOGGLE_SIDEPANEL_COLLAPSED:
			if (!m_pChrome->GetShowSidePanel()) {
				m_pChrome->SetShowSidePanel(true);
				m_pChrome->SetSidePanelCollapsed(false);
			} else {
				m_pChrome->SetSidePanelCollapsed(!m_pChrome->GetSidePanelCollapsed());
			}
			Invalidate(FALSE);
			break;
		case IDM_COMPARE_BEFORE_AFTER:
			SetCompareMode(!m_bCompareMode);
			break;
		case IDM_SHOW_METADATA:
			if (m_pChrome->IsEnabled()) {
				m_pChrome->ShowMetadata();
			}
			break;
		case IDM_METADATA_CHOOSE_FIELDS:
			if (m_pChrome->IsEnabled()) {
				m_pChrome->ShowMetadata();
				if (Metadata::ChooseFields(m_hWnd, GetMetadata())) m_pChrome->Paint();
			}
			break;
		case IDM_METADATA_COPY:
			{
				CString sText = Metadata::ToText(GetMetadata());
				if (!sText.IsEmpty() && ::OpenClipboard(m_hWnd)) {
					::EmptyClipboard();
					size_t nBytes = (sText.GetLength() + 1) * sizeof(TCHAR);
					HGLOBAL hText = ::GlobalAlloc(GMEM_MOVEABLE, nBytes);
					if (hText != NULL) {
						memcpy(::GlobalLock(hText), (LPCTSTR)sText, nBytes);
						::GlobalUnlock(hText);
						::SetClipboardData(CF_UNICODETEXT, hText);
					}
					ExcludeFromCloudClipboard();
					::CloseClipboard();
					m_pChrome->ShowMessage(CNLS::GetString(_T("The metadata was copied to the clipboard.")));
				}
			}
			break;
		case IDM_METADATA_REMOVE_LOCATION:
		case IDM_METADATA_REMOVE_ALL:
			if (GetMetadataFileName() != NULL) {
				bool bLocationOnly = nCommand == IDM_METADATA_REMOVE_LOCATION;
				if (IDYES == ::MessageBox(m_hWnd, CNLS::GetString(bLocationOnly ? _T("Remove the GPS location from the file?") :
					_T("Remove all editable metadata (description, camera, location and others) from the file? The orientation is kept.")),
					CNLS::GetString(_T("Confirm")), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2)) {
					CString sFile = GetMetadataFileName(), sError;
					CUndoEntry undo;
					undo.Kind = UNDO_METADATA;
					undo.File = sFile;
					for (const Metadata::CEntry& entry : GetMetadata()) {
						if (entry.Writable && entry.Present && !entry.EditValue.IsEmpty() && (!bLocationOnly || entry.Group == Metadata::GROUP_LOCATION)) {
							undo.Metadata.push_back({ entry.Key, entry.EditValue });
						}
					}
					// Windows can not write the location of PNG and WebP files back, the whole file is kept for undo
					std::shared_ptr<std::vector<char>> pBackup;
					for (const Metadata::CEntry& entry : GetMetadata()) {
						if (entry.Embedded && entry.Present && entry.Group == Metadata::GROUP_LOCATION) {
							pBackup = std::make_shared<std::vector<char>>();
							if (!Metadata::ReadFileData(sFile, *pBackup)) pBackup.reset();
							break;
						}
					}
					int nRemoved = Metadata::Remove(sFile, GetMetadata(), bLocationOnly, sError);
					if (nRemoved > 0 && pBackup) {
						CUndoEntry fileUndo;
						fileUndo.Kind = UNDO_FILE;
						fileUndo.File = sFile;
						fileUndo.FileData = pBackup;
						PushUndoEntry(fileUndo);
					} else if (nRemoved > 0 && !undo.Metadata.empty()) {
						PushUndoEntry(undo);
					}
					if (nRemoved < 0) {
						m_pChrome->ShowMessage(sError);
					} else {
						CString sMessage;
						sMessage.Format(CNLS::GetString(_T("%d metadata values were removed.")), nRemoved);
						m_pChrome->ShowMessage(sMessage);
					}
					AfterMetadataChanged();
				}
			}
			break;
		case IDM_START_SCREEN:
			if (m_pFolderGrid != NULL) ShowFolderGrid(false);
			if (m_pStartScreen == NULL && m_pChrome->IsEnabled()) {
				m_pStartScreen = new CStartScreen(m_hWnd);
				m_pStartScreen->SetPinShortcut(m_pKeyMap->GetKeyStringForCommand(IDM_PIN_TO_START));
			}
			if (m_pStartScreen != NULL) {
				if (IsStartScreenActive() && m_pCurrentImage != NULL) {
					m_bStartScreen = false;
				} else {
					m_bStartScreen = true;
					StopMovieMode();
					m_pStartScreen->Reload();
				}
				this->Invalidate(FALSE);
			}
			break;
		case IDM_PIN_TO_START:
			if (m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage() && m_pFileList != NULL && m_pFileList->Current() != NULL) {
				CString sFile = m_pFileList->Current();
				bool bPin = !CStartScreen::IsPinned(sFile);
				CStartScreen::SetPinned(sFile, bPin);
				m_pChrome->ShowMessage(CNLS::GetString(bPin ? _T("Pinned to the start screen") : _T("Removed from the start screen")));
			}
			break;
		case IDM_SHOW_SHORTCUTS:
			if (SettingsEditor::EditShortcuts(m_hWnd)) {
				ApplyChangedSettings(std::vector<CString>(), true);
			}
			break;
		case IDM_SHOW_SHORTCUTS + 100000:
			{
				// the shortcuts are read from the key map, changed shortcuts are shown correctly
				struct { int Command; LPCTSTR Text; } entries[] = {
					{ IDM_OPEN, _T("Open image...") }, { IDM_SAVE, _T("Save processed image...") }, { IDM_CONVERT_MENU, _T("Convert to") },
					{ IDM_PREV, _T("Previous image") }, { IDM_NEXT, _T("Next image") }, { IDM_FULL_SCREEN_MODE, _T("Full screen mode") },
					{ IDM_TOGGLE_TOOLBAR, _T("Toolbar") }, { IDM_TOGGLE_SIDEPANEL, _T("Information panel") }, { IDM_SHOW_FILEINFO, _T("Information") },
					{ IDM_TOGGLE_EDITPANEL, _T("Edit image (brightness, contrast, colors)") }, { IDM_COMPARE_BEFORE_AFTER, _T("Compare before and after editing") },
					{ IDM_TOGGLE_DRAWPANEL, _T("Draw and write on the image") }, { IDM_UNDO, _T("Undo") }, { IDM_REDO, _T("Redo") },
					{ IDM_OCR_COPY_TEXT, _T("Copy text from image") }, { IDM_CHANGESIZE, _T("Resize image...") }, { IDM_SHOW_METADATA, _T("Metadata...") },
					{ IDM_MOVE_TO_RECYCLE_BIN_CONFIRM, _T("Move to recycle bin") }, { IDM_EXIT, _T("Exit") },
				};
				CString sText;
				for (auto& entry : entries) {
					CString sKey = m_pKeyMap->GetKeyStringForCommand(entry.Command);
					if (!sKey.IsEmpty()) {
						sText += sKey + _T("\t") + CNLS::GetString(entry.Text) + _T("\n");
					}
				}
				sText += CString(_T("0 - 5\t")) + CNLS::GetString(_T("Rating (keys 1 to 5, 0 removes it)")) + _T("\n");
				sText += CString(_T("Del, Del\t")) + CNLS::GetString(_T("Move to recycle bin without the question")) + _T("\n");
				sText += CString(_T("Ctrl + ")) + CNLS::GetString(_T("drag")) + _T("\t") + CNLS::GetString(_T("Select the area to crop")) + _T("\n");
				::MessageBox(m_hWnd, sText, CNLS::GetString(_T("Keyboard shortcuts")), MB_OK | MB_ICONINFORMATION);
			}
			break;
		case IDM_AUTO_ENHANCE:
			{
				// both on: switch both off, otherwise switch both on
				bool bOn = !(m_bAutoContrast && m_bLDC);
				m_bAutoContrast = bOn;
				m_bAutoContrastSection = false;
				m_bLDC = bOn;
				Invalidate(FALSE);
				m_pChrome->Paint();
			}
			break;
		case IDM_REMOVE_BACKGROUND:
			if (m_pCurrentImage != NULL && m_pCurrentImage->OriginalPixels() != NULL) {
				if (!BackgroundRemoval::IsModelAvailable()) {
					BackgroundRemoval::ShowModelMissing(m_hWnd);
					break;
				}
				HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
				std::vector<uint8> alpha;
				std::wstring sError;
				// the original pixels may show the checker board of a previous removal, the backup has the colors
				const void* pPixels = m_transparencyBackup.empty() ? m_pCurrentImage->OriginalPixels() : &m_transparencyBackup[0];
				int nChannels = m_transparencyBackup.empty() ? m_pCurrentImage->OriginalChannels() : 4;
				bool bSuccess = BackgroundRemoval::ComputeMask(pPixels, m_pCurrentImage->OrigWidth(), m_pCurrentImage->OrigHeight(), nChannels, alpha, sError);
				::SetCursor(hOldCursor);
				if (!bSuccess) {
					m_pChrome->ShowMessage(sError.c_str());
				} else {
					PushUndo(true);
					ApplyTransparencyMask(alpha);
					m_pChrome->ShowSideTab(CWindowChrome::TAB_DRAW);
					CString sMessage;
					CString sCopyKey = m_pKeyMap->GetKeyStringForCommand(IDM_COPY);
					sMessage.Format(CNLS::GetString(_T("Background removed. Save it with 'Save as transparent PNG' or copy it with %s.")),
						sCopyKey.IsEmpty() ? _T("Ctrl+C") : (LPCTSTR)sCopyKey);
					m_pChrome->ShowMessage(sMessage);
				}
			}
			break;
		case IDM_SCREENSHOT:
			ScreenCapture::Start(ScreenCapture::MODE_CAPTURE, 0);
			break;
		case IDM_SCREENSHOT_DELAY_3:
			ScreenCapture::Start(ScreenCapture::MODE_CAPTURE, 3);
			break;
		case IDM_SCREENSHOT_DELAY_5:
			ScreenCapture::Start(ScreenCapture::MODE_CAPTURE, 5);
			break;
		case IDM_SCREENSHOT_TEXT:
			ScreenCapture::Start(ScreenCapture::MODE_TEXT, 0);
			break;
		case IDM_SCREENSHOT_TRAY:
			ScreenCapture::StartTray();
			break;
		case IDM_COMMAND_PALETTE: {
			MouseOn();
			int nCmd = CommandPalette::Show(m_hWnd, m_pKeyMap);
			if (nCmd > 0 && nCmd != IDM_COMMAND_PALETTE) {
				ExecuteCommand(nCmd);
			}
			break;
		}
		case IDM_ANIM_PLAY_PAUSE:
			if (m_pCurrentImage != NULL && m_pCurrentImage->IsAnimation()) {
				if (m_bIsAnimationPlaying) StopAnimation();
				else StartAnimation();
				m_pChrome->Paint();
			}
			break;
		case IDM_ANIM_PREV_FRAME:
			if (m_pCurrentImage != NULL && m_pCurrentImage->IsAnimation() && m_pCurrentImage->NumberOfFrames() > 1) {
				StopAnimation();
				GotoImage(POS_StepPrevFrame, KEEP_PARAMETERS);
				m_pChrome->Paint();
			}
			break;
		case IDM_ANIM_NEXT_FRAME:
			if (m_pCurrentImage != NULL && m_pCurrentImage->IsAnimation() && m_pCurrentImage->NumberOfFrames() > 1) {
				StopAnimation();
				GotoImage(POS_StepNextFrame, KEEP_PARAMETERS);
				m_pChrome->Paint();
			}
			break;
		case IDM_ANIM_SPEED:
			if (m_pCurrentImage != NULL && m_pCurrentImage->IsAnimation()) {
				if (m_dAnimationSpeed < 0.75) m_dAnimationSpeed = 1.0;
				else if (m_dAnimationSpeed < 1.5) m_dAnimationSpeed = 2.0;
				else m_dAnimationSpeed = 0.5;
				if (m_bIsAnimationPlaying) AdjustAnimationFrameTime();
				m_pChrome->Paint();
			}
			break;
		case IDM_ANIM_SAVE_FRAME:
			SaveCurrentAnimationFrame();
			break;
		case IDM_FIND_SIMILAR:
			if (m_pFileList != NULL && m_pFileList->Size() > 1) {
				MouseOn();
				CDuplicatesDlg dlgSimilar(this);
				dlgSimilar.DoModal();
			}
			break;
		case IDM_TOGGLE_FILMSTRIP:
			m_pChrome->SetShowFilmstrip(!m_pChrome->GetShowFilmstrip());
			Invalidate(FALSE);
			break;
		case IDM_TOGGLE_COMPACT_TOOLBAR:
			if (!CSettingsProvider::This().ClassicUI()) {
				m_pChrome->SetCompactToolbar(!m_pChrome->IsCompactToolbar());
				Invalidate(FALSE);
			}
			break;
		case IDM_TOGGLE_CLASSIC_UI: {
			bool bClassic = !CSettingsProvider::This().ClassicUI();
			CSettingsProvider::This().SaveClassicUI(bClassic);
			m_pChrome->ApplySettings();
			m_pChrome->ShowMessage(CNLS::GetString(bClassic ? _T("Classic interface enabled.") : _T("Modern interface enabled.")));
			Invalidate(FALSE);
			break;
		}
		case IDM_THEME_AUTO:
		case IDM_THEME_DARK:
		case IDM_THEME_LIGHT: {
			CSettingsProvider::EChromeThemeMode eMode = (nCommand == IDM_THEME_AUTO) ? CSettingsProvider::THEME_AUTO :
				(nCommand == IDM_THEME_DARK) ? CSettingsProvider::THEME_DARK : CSettingsProvider::THEME_LIGHT;
			CSettingsProvider::This().SaveChromeThemeMode(eMode);
			ApplyThemeChange();
			break;
		}
		case IDM_ACCENT_SYSTEM:
			CSettingsProvider::This().SaveAccentColor(ThemePresets::ACCENT_SYSTEM);
			ApplyThemeChange();
			break;
		case IDM_ACCENT_FIRST + 0:
		case IDM_ACCENT_FIRST + 1:
		case IDM_ACCENT_FIRST + 2:
		case IDM_ACCENT_FIRST + 3:
		case IDM_ACCENT_FIRST + 4:
		case IDM_ACCENT_FIRST + 5:
		case IDM_ACCENT_FIRST + 6:
		case IDM_ACCENT_FIRST + 7:
			CSettingsProvider::This().SaveAccentColor(ThemePresets::ACCENTS[nCommand - IDM_ACCENT_FIRST].Key);
			ApplyThemeChange();
			break;
		case IDM_TONE_FIRST + 0:
		case IDM_TONE_FIRST + 1:
		case IDM_TONE_FIRST + 2:
			CSettingsProvider::This().SaveBackgroundTone(ThemePresets::TONE_KEYS[nCommand - IDM_TONE_FIRST]);
			ApplyThemeChange();
			break;
		case IDM_PRESET_VIVID:
		case IDM_PRESET_BW:
		case IDM_PRESET_WARM:
		case IDM_PRESET_COOL:
			if (m_pCurrentImage != NULL && m_pImageProcParams != NULL) {
				PushUndo(false);
				*m_pImageProcParams = GetDefaultImageProcessingParams();
				if (nCommand == IDM_PRESET_VIVID) {
					m_pImageProcParams->Contrast = 0.14;
					m_pImageProcParams->Saturation = 1.38;
					if (m_pImageProcParams->Sharpen < 0.25) m_pImageProcParams->Sharpen = 0.25;
				} else if (nCommand == IDM_PRESET_BW) {
					m_pImageProcParams->Saturation = 0.0;
					m_pImageProcParams->Contrast = 0.18;
				} else if (nCommand == IDM_PRESET_WARM) {
					m_pImageProcParams->YellowBlue = -0.26;
					m_pImageProcParams->Saturation = 1.12;
					m_pImageProcParams->Exposure = 0.08;
				} else if (nCommand == IDM_PRESET_COOL) {
					m_pImageProcParams->YellowBlue = 0.24;
					m_pImageProcParams->Contrast = 0.08;
					m_pImageProcParams->Saturation = 1.06;
				}
				OnImageProcessingChanged();
				m_pChrome->Paint();
			}
			break;
		case IDM_SAVE_TRANSPARENT:
			if (m_pCurrentImage != NULL && HasTransparency() && m_pCurrentImage->OriginalPixels() != NULL) {
				LPCTSTR sCurrent = m_pFileList->Current();
				CString sProposal = (sCurrent != NULL && !m_pCurrentImage->IsClipboardImage()) ? CString(sCurrent) : CString(_T("image"));
				int nDot = sProposal.ReverseFind(_T('.'));
				if (nDot > sProposal.ReverseFind(_T('\\'))) sProposal = sProposal.Left(nDot);
				sProposal += _T("_transparent.png");
				CString sFileName;
				int nFilterIndex = 1;
				if (HelpersGUI::ShowFileDialog(m_hWnd, true, _T("PNG (*.png)|*.png|"), _T("png"), sProposal, NULL, nFilterIndex, sFileName)) {
					HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
					bool bSuccess = CAnnotations::SaveTransparentPNG(sFileName, &m_transparencyBackup[0], &m_transparencyMask[0],
						m_pCurrentImage->OrigWidth(), m_pCurrentImage->OrigHeight());
					::SetCursor(hOldCursor);
					m_pFileList->Reload();
					m_bTransparencySaved = bSuccess;
					if (bSuccess) m_nSavedChangeCount = m_pCurrentImage->GetChangeCount();
					m_pChrome->ShowMessage(CNLS::GetString(bSuccess ? _T("The transparent image was saved.") : _T("Error writing file to disk!")));
				}
			}
			break;
		case IDM_UNDO_TRANSPARENCY:
			if (HasTransparency()) PushUndo(true);
			ClearTransparency(true);
			Invalidate(FALSE);
			m_pChrome->Paint();
			break;
		case IDM_EXPORT:
			if (m_pCurrentImage != NULL) {
				MouseOn();
				CExportDlg dlgExport(this);
				if (dlgExport.DoModal()) {
					m_pFileList->Reload();
					m_pChrome->ShowMessage(CNLS::GetString(_T("The image was exported.")));
				}
				Invalidate(FALSE);
			}
			break;
		case IDM_SHARE:
			if (m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage() && m_pFileList->Current() != NULL) {
				if (!Share::ShareFile(m_hWnd, m_pFileList->Current())) {
					m_pChrome->ShowMessage(CNLS::GetString(_T("The share window of Windows is not available.")));
				}
			}
			break;
		case IDM_TOGGLE_CROP_TOOL:
			m_bCropTool = !m_bCropTool;
			if (m_bCropTool) {
				m_pChrome->ShowMessage(CNLS::GetString(_T("Drag on the image to select the area to crop.")));
			}
			m_pChrome->Paint();
			break;
		case IDM_OCR_COPY_TEXT:
			// the first time the words are marked on the image to select them, again copies the selection or all text
			if (m_bTextLayer) {
				CopySelectedImageText(true);
				EndTextLayer();
			} else {
				ShowTextLayer();
			}
			break;
		case IDM_TOGGLE_DRAWPANEL:
			if (m_pChrome->IsEnabled()) {
				if (!m_pChrome->IsDrawTabShown() && m_pAnnotations->GetTool() == CAnnotations::TOOL_NONE) {
					m_pAnnotations->SetTool(CAnnotations::TOOL_PEN); // the draw button starts drawing
				}
				m_pChrome->ShowSideTab(m_pChrome->IsDrawTabShown() ? CWindowChrome::TAB_INFO : CWindowChrome::TAB_DRAW);
				Invalidate(FALSE);
			}
			break;
		case IDM_ANNOTATION_UNDO:
			m_pAnnotations->Undo();
			Invalidate(FALSE);
			m_pChrome->Paint();
			break;
		case IDM_ANNOTATION_CLEAR:
			PushUndo(false);
			m_pAnnotations->Clear();
			Invalidate(FALSE);
			m_pChrome->Paint();
			break;
		case IDM_ANNOTATION_APPLY:
			if (m_pCurrentImage != NULL && !m_pAnnotations->IsEmpty()) PushUndo(true);
			ApplyAnnotations();
			break;
		case IDM_SIGNATURE_DRAW:
			if (CAnnotations::DrawSignature(m_hWnd)) {
				m_pChrome->ShowMessage(CNLS::GetString(_T("The signature was saved.")));
				m_pChrome->Paint();
			}
			break;
		case IDM_SIGNATURE_SAVE:
			m_pChrome->ShowMessage(CNLS::GetString(m_pAnnotations->SaveSignature() ? _T("The pen strokes were saved as signature.") :
				_T("Write your signature with the pen first.")));
			break;
		case IDM_SIGNATURE_INSERT:
			if (m_pCurrentImage != NULL && !m_pAnnotations->HasSignature() && !CAnnotations::DrawSignature(m_hWnd)) {
				break;
			}
			if (m_pCurrentImage != NULL) PushUndo(false);
			if (m_pCurrentImage != NULL && m_pAnnotations->InsertSignature(m_pCurrentImage->OrigWidth() / 2.0f,
				m_pCurrentImage->OrigHeight() / 2.0f, m_pCurrentImage->OrigWidth() / 4.0f)) {
				// the signature is selected: it can be moved and resized at once
				m_pAnnotations->SetTool(CAnnotations::TOOL_SELECT);
				m_pAnnotations->SelectLastGroup();
				if (!m_pChrome->IsDrawTabShown()) m_pChrome->ShowSideTab(CWindowChrome::TAB_DRAW);
				m_pChrome->ShowMessage(CNLS::GetString(_T("Drag the signature to move it, drag a corner to resize it.")));
				Invalidate(FALSE);
				m_pChrome->Paint();
			}
			break;
		case IDM_SETTINGS:
			{
				MouseOn();
				SettingsEditor::CResult result;
				if (SettingsEditor::Show(m_hWnd, result)) {
					ApplyChangedSettings(result.ChangedKeys, result.KeyMapChanged);
				}
			}
			break;
		case IDM_RESET_PROCESSING:
			ResetImageProcessing();
			break;
		case IDM_UNSHARP_MASK:
			if (m_pCurrentImage != NULL) {
				m_pUnsharpMaskPanelCtl->SetVisible(true);
			}
			break;
		case IDM_CONVERT_MENU:
			ShowConvertMenuAndExecute();
			break;
		case IDM_EXPLORER_CONVERT_MENU:
			{
				bool bRegistered = Converter::IsExplorerMenuRegistered();
				bool bSuccess = bRegistered ? Converter::UnregisterExplorerMenu() : Converter::RegisterExplorerMenu();
				m_pChrome->ShowMessage(CNLS::GetString(!bSuccess ? _T("The Explorer context menu could not be changed.") :
					bRegistered ? _T("'Convert to' was removed from the Explorer context menu.") : _T("'Convert to' was added to the Explorer context menu.")));
			}
			break;
	}
	if (nCommand >= IDM_FIRST_FOLDER_CONVERT_CMD && nCommand <= IDM_LAST_FOLDER_CONVERT_CMD && m_pFileList != NULL) {
		// a separate converter process shows the progress, the viewer stays usable
		size_t nPreset = nCommand - IDM_FIRST_FOLDER_CONVERT_CMD;
		if (nPreset < Converter::GetPresets().size()) {
			TCHAR sExe[MAX_PATH];
			::GetModuleFileName(NULL, sExe, MAX_PATH);
			CString sFolder = m_pFileList->CurrentDirectory();
			sFolder.TrimRight(_T('\\'));
			CString sParameters;
			sParameters.Format(_T("/convert:%s \"%s\""), (LPCTSTR)Converter::GetPresets()[nPreset].Id, (LPCTSTR)sFolder);
			::ShellExecute(m_hWnd, _T("open"), sExe, sParameters, NULL, SW_SHOWNORMAL);
		}
	}
	if (nCommand >= IDM_FIRST_CONVERT_CMD && nCommand <= IDM_LAST_CONVERT_CMD) {
		StartConversion(nCommand - IDM_FIRST_CONVERT_CMD);
	}
	if (nCommand >= IDM_FIRST_USER_CMD && nCommand <= IDM_LAST_USER_CMD) {
		ExecuteUserCommand(HelpersGUI::FindUserCommand(nCommand - IDM_FIRST_USER_CMD));
	}
	if (nCommand >= IDM_FIRST_OPENWITH_CMD && nCommand <= IDM_LAST_OPENWITH_CMD) {
		ExecuteUserCommand(HelpersGUI::FindOpenWithCommand(nCommand - IDM_FIRST_OPENWITH_CMD));
	}
}

// Setting window styles have gotten out of hand with the addition of no title bar
// instead of each call trying to figure out the logic, consolidate it to one function
LONG CMainDlg::SetCurrentWindowStyle() {
	if (!m_bWindowBorderless) {
		return this->SetWindowLongW(GWL_STYLE, this->GetWindowLongW(GWL_STYLE) | WS_OVERLAPPEDWINDOW | WS_VISIBLE);
	} else {
		return this->SetWindowLongW(GWL_STYLE, this->GetWindowLongW(GWL_STYLE) & ~WS_OVERLAPPEDWINDOW | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_VISIBLE);  // lose resizing
		// just doing (& ~WS_CAPTION) leads to having a sliver of white bar on top but allows for resizing
	}
}


void CMainDlg::ExploreFile() {
	ITEMIDLIST* pidl = ILCreateFromPath(CurrentFileName(false));
	if (pidl) {
		// https://docs.microsoft.com/en-us/windows/win32/api/shlobj_core/nf-shlobj_core-shopenfolderandselectitems
		SHOpenFolderAndSelectItems(pidl, 0, 0, 0);
		ILFree(pidl);
	}
}

bool CMainDlg::OpenFileWithDialog(bool bFullScreen, bool bAfterStartup) {
	StopMovieMode();
	StopAnimation();
	MouseOn();
	LPCTSTR sFileEndings = CFileList::GetSupportedFileEndings();
	CString sFilter = CString(CNLS::GetString(_T("Images"))) + _T(" (") + sFileEndings + _T(")|") + sFileEndings + _T("|") +
		CNLS::GetString(_T("All Files")) + _T("|*.*|");
	CString sFileName;
	int nFilterIndex = 1;
	LPCTSTR sCurrent = m_pFileList->Current();
	if (HelpersGUI::ShowFileDialog(this->m_hWnd, false, sFilter, _T("jpg"), (sCurrent != NULL) ? sCurrent : m_pFileList->CurrentDirectory(),
		NULL, nFilterIndex, sFileName)) {
		m_isBeforeFileSelected = false;
		OpenFile(sFileName, bAfterStartup);
		return true;
	}
	m_isBeforeFileSelected = false;
	return false;
}

void CMainDlg::OpenFile(LPCTSTR sFileName, bool bAfterStartup) {
	if (m_pFolderGrid != NULL) ShowFolderGrid(false); // an image is opened: the grid of the old folder is closed
	if (!ConfirmDiscardEdits()) {
		return;
	}
	StopMovieMode();
	StopAnimation();
	// recreate file list based on image opened
	Helpers::ESorting eOldSorting = m_pFileList->GetSorting();
	bool oOldAscending = m_pFileList->IsSortedAscending();
	delete m_pFileList;
	m_sStartupFile = sFileName;
	m_bStartScreen = false;
	m_bRecordRecent = true;
	m_pFileList = new CFileList(m_sStartupFile, *m_pDirectoryWatcher, eOldSorting, oOldAscending, CSettingsProvider::This().WrapAroundFolder());
	// free current image and all read ahead images
	InitParametersForNewImage();
	m_pJPEGProvider->NotifyNotUsed(m_pCurrentImage);
	m_pJPEGProvider->ClearAllRequests();
	m_pCurrentImage = m_pJPEGProvider->RequestImage(m_pFileList, CJPEGProvider::FORWARD,
		m_pFileList->Current(), 0, CreateProcessParams(!m_bFullScreenMode && (bAfterStartup || IsAdjustWindowToImage())),
		m_bOutOfMemoryLastImage, m_bExceptionErrorLastImage);
	m_nLastLoadError = GetLoadErrorAfterOpenFile();
	if (bAfterStartup) CheckIfApplyAutoFitWndToImage(false);
	AfterNewImageLoaded(true, false, false);
	if (m_pCurrentImage != NULL && m_pCurrentImage->IsAnimation()) {
		StartAnimation();
	}
	m_startMouse.x = m_startMouse.y = -1;
	m_sSaveDirectory = _T("");
	MouseOff();
	this->Invalidate(FALSE);
}

bool CMainDlg::SaveImage(bool bFullSize) {
	if (m_bMovieMode) {
		return false;
	}

	MouseOn();

	CString sCurrentFile;
	if (m_sSaveDirectory.GetLength() == 0) {
		sCurrentFile = CurrentFileName(false);
	} else {
		sCurrentFile = m_sSaveDirectory + CurrentFileName(true);
	}
	int nIndexPoint = sCurrentFile.ReverseFind(_T('.'));
	if (nIndexPoint > 0) {
		sCurrentFile = sCurrentFile.Left(nIndexPoint);
		sCurrentFile += _T("_proc");
	}

	CString sExtension = m_sSaveExtension;
	if (sExtension.IsEmpty()) {
		sExtension = CSettingsProvider::This().DefaultSaveFormat();
	}
	// formats that can be written by "Save as"
	CString sFilter = CString(_T("JPEG (*.jpg;*.jpeg)|*.jpg;*.jpeg|BMP (*.bmp)|*.bmp|PNG (*.png)|*.png|TIFF (*.tiff;*.tif)|*.tiff;*.tif|WEBP (*.webp)|*.webp|WEBP lossless (*.webp)|*.webp|QOI (*.qoi)|*.qoi|")) +
		CNLS::GetString(_T("All Files")) + _T("|*.*|");
	int nFilterIndex = 1;
	if (sExtension.CompareNoCase(_T("bmp")) == 0) {
		nFilterIndex = 2;
	} else if (sExtension.CompareNoCase(_T("png")) == 0) {
		nFilterIndex = 3;
	} else if (sExtension.CompareNoCase(_T("tiff")) == 0 || sExtension.CompareNoCase(_T("tif")) == 0) {
		nFilterIndex = 4;
	} else if (sExtension.CompareNoCase(_T("webp")) == 0) {
		nFilterIndex = m_bUseLosslessWEBP ? 6 : 5;
	} else if (sExtension.CompareNoCase(_T("qoi")) == 0) {
		nFilterIndex = 7;
	}
	CString sFileName;
	if (HelpersGUI::ShowFileDialog(m_hWnd, true, sFilter, sExtension, sCurrentFile + _T(".") + sExtension,
		bFullSize ? NULL : CNLS::GetString(_T("Save as (in screen size/resolution)")), nFilterIndex, sFileName)) {
		m_sSaveDirectory = sFileName;
		m_bUseLosslessWEBP = nFilterIndex == 6;
		m_sSaveExtension = m_sSaveDirectory.Right(m_sSaveDirectory.GetLength() - m_sSaveDirectory.ReverseFind(_T('.')) - 1);
		m_sSaveDirectory = m_sSaveDirectory.Left(m_sSaveDirectory.ReverseFind(_T('\\')) + 1);
		return SaveImageNoPrompt(sFileName, bFullSize);
	}
	return false;
}

bool CMainDlg::SaveImageNoPrompt(LPCTSTR sFileName, bool bFullSize) {
	if (m_bMovieMode) {
		return false;
	}
	// the drawings become part of the saved image
	if (!m_pAnnotations->IsEmpty()) {
		ApplyAnnotations();
		UpdateWindow(); // creates the DIB with the drawings for saving in screen size
	}

	MouseOn();

	HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));	

	if (CSaveImage::SaveImage(sFileName, m_pCurrentImage, *m_pImageProcParams, 
		CreateDefaultProcessingFlags(), bFullSize, m_bUseLosslessWEBP)) {
		m_nSavedChangeCount = m_pCurrentImage->GetChangeCount();
		m_pFileList->Reload(); // maybe image is stored to current directory - needs reload
		::SetCursor(hOldCursor);
		Invalidate();
		return true;
	} else {
		::SetCursor(hOldCursor);
		::MessageBox(m_hWnd, CNLS::GetString(_T("Error saving file")), 
			CNLS::GetString(_T("Error writing file to disk!")), MB_ICONSTOP | MB_OK);
		return false;
	}
}

void CMainDlg::BatchCopy() {
	if (m_bMovieMode) {
		return;
	}
	MouseOn();

	CBatchCopyDlg dlgBatchCopy(*m_pFileList);
	dlgBatchCopy.DoModal();
	this->Invalidate(FALSE);
}

void CMainDlg::SetAsDefaultViewer() {
	if (m_bMovieMode) {
		return;
	}
	MouseOn();

	if (Helpers::GetWindowsVersion() >= 602) {
		// Windows 8 or later: the default app is chosen in the settings of Windows. A registration of the setup for
		// all users is used as it is, a second one for the user would list Lucid Viewer twice.
		CFileExtensionsRegistrationWindows8 registry;
		bool bForAllUsers = CFileExtensionsRegistrationWindows8::IsRegisteredForAllUsers();
		if (bForAllUsers || registry.RegisterApp()) {
			registry.OpenDefaultAppsSettings(bForAllUsers);
		} else {
			CString sError = CNLS::GetString(_T("Error while writing the following registry key"));
			sError += _T(":\n");
			sError += registry.GetLastFailedRegistryKey();
			::MessageBox(m_hWnd, sError, CNLS::GetString(_T("Error")), MB_OK | MB_ICONERROR);
		}
	} else {
		CFileExtensionsDlg dlgSetAsDefaultViewer;
		dlgSetAsDefaultViewer.DoModal();
	}
	Invalidate(FALSE);
}


void CMainDlg::HandleUserCommands(uint32 virtualKeyCode) {
	if (::GetFileAttributes(CurrentFileName(false)) == INVALID_FILE_ATTRIBUTES) {
		return; // file does not exist
	}

	// iterate over user command list
	std::list<CUserCommand*>::iterator iter;
	std::list<CUserCommand*> & userCmdList = CSettingsProvider::This().UserCommandList();
	for (iter = userCmdList.begin( ); iter != userCmdList.end( ); iter++ ) {
		if ((*iter)->GetKeyCode() == virtualKeyCode) {
			ExecuteUserCommand(*iter);
			return;
		}
	}
	// iterate over open with command list
	std::list<CUserCommand*> & openWithCmdList = CSettingsProvider::This().OpenWithCommandList();
	for (iter = openWithCmdList.begin( ); iter != openWithCmdList.end( ); iter++ ) {
		if ((*iter)->GetKeyCode() == virtualKeyCode) {
			ExecuteUserCommand(*iter);
			return;
		}
	}
}

void CMainDlg::ExecuteUserCommand(CUserCommand* pUserCommand) {
	MouseOn();
	LPCTSTR sCurrentFileName = CurrentFileName(false);
	if (pUserCommand != NULL && pUserCommand->CanExecute(this->m_hWnd, sCurrentFileName)) {
		bool bReloadCurrent = false;
		// First go to next, then execute the command and reload current file.
		// Otherwise we get into troubles when the current image was deleted or moved.
		CFileList* oldFileList = m_pFileList;
		if (pUserCommand->MoveToNextAfterCommand()) {
			// don't send a request if we reload all, it would be canceled anyway later
			GotoImage(POS_AwayFromCurrent, pUserCommand->NeedsReloadAll() ? NO_REQUEST : 0);
		}
		if (pUserCommand->Execute(this->m_hWnd, sCurrentFileName)) {
			if (pUserCommand->NeedsReloadAll() || pUserCommand->NeedsReloadFileList()) {
				m_pFileList->Reload(NULL, false);
				if (oldFileList != m_pFileList) {
					// If GotoImage(POS_AwayFromCurrent) changed the file list, the old file list also needs to be reloaded
					oldFileList->Reload(NULL, false);
				}
				m_pFileList->DeleteHistory(true);
			}
			if (pUserCommand->NeedsReloadAll()) {
				m_pJPEGProvider->NotifyNotUsed(m_pCurrentImage);
				m_pJPEGProvider->ClearAllRequests();
				m_pCurrentImage = NULL;
				bReloadCurrent = true;
			} else {
				if (pUserCommand->NeedsReloadFileList()) {
					bReloadCurrent = m_pFileList->Current() == NULL; // needs "reload" in this case
					Invalidate();
				}
				if (pUserCommand->NeedsReloadCurrent() && !pUserCommand->MoveToNextAfterCommand()) {
					bReloadCurrent = true;
				}
			}
			if (bReloadCurrent) {
				ReloadImage(false);
			}
		}
	}
}

void CMainDlg::StartDragging(int nX, int nY, bool bDragWithZoomNavigator) {
	m_startMouse.x = m_startMouse.y = -1;
	m_bDragging = true;
	if (bDragWithZoomNavigator) {
		m_pZoomNavigatorCtl->StartDragging(nX, nY);
	}
	m_nCapturedX = nX;
	m_nCapturedY = nY;
	SetCursorForMoveSection();
	m_pNavPanelCtl->StartNavPanelAnimation(true, true);
}

void CMainDlg::DoDragging() {
	if (m_bDragging && m_pCurrentImage != NULL) {
		int nXDelta = m_nMouseX - m_nCapturedX;
		int nYDelta = m_nMouseY - m_nCapturedY;
		if (!m_bDoDragging && (nXDelta != 0 || nYDelta != 0)) {
			m_bDoDragging = true;
		}
		if (m_pZoomNavigatorCtl->IsDragging()) {
			m_pZoomNavigatorCtl->DoDragging(nXDelta, nYDelta);
		} else {
			if (PerformPan(nXDelta, nYDelta, false)) {
				m_nCapturedX = m_nMouseX;
				m_nCapturedY = m_nMouseY;
			}
		}
	}
}

void CMainDlg::EndDragging() {
	if (!m_bDoDragging && !m_pZoomNavigatorCtl->IsPointInZoomNavigatorThumbnail(CPoint(m_nMouseX, m_nMouseY))) {
		if (!GetNavPanelCtl()->IsVisible()) {
			MouseOn();
			GetNavPanelCtl()->ShowNavPanelTemporary();
		} else {
			GetNavPanelCtl()->HideNavPanelTemporary();
		}
	}
	m_bDragging = false;
	m_bDoDragging = false;
	m_pZoomNavigatorCtl->EndDragging();
	if (m_pCurrentImage != NULL) {
		m_pCurrentImage->VerifyDIBPixelsCreated();
	}
	if (m_DIBOffsets != CPoint(0, 0)) {
		Invalidate(FALSE);
	} else {
		this->InvalidateRect(m_pNavPanelCtl->PanelRect(), FALSE);
	}
	SetCursorForMoveSection();
}

void CMainDlg::GotoImage(EImagePosition ePos) {
	GotoImage(ePos, 0);
}

void CMainDlg::GotoImage(EImagePosition ePos, int nFlags) {
	if ((ePos == POS_Next || ePos == POS_Previous || ePos == POS_First || ePos == POS_Last || ePos == POS_Toggle) && !ConfirmDiscardEdits()) {
		return;
	}
	// Timer handling for slideshows
	if (ePos == POS_Next || ePos == POS_NextSlideShow) {
		if (m_nCurrentTimeout > 0) {
			StartSlideShowTimer(m_nCurrentTimeout);
		}
		StopAnimation();
	} else if (ePos != POS_NextAnimation) {
		StopMovieMode();
		StopAnimation();
	}

	m_pCropCtl->CancelCropping(); // cancel any running crop

	// solving a specific "edge" case, pun intended
	// (doesn't happen with first image, because we would be at frame 0 already)
	// if wraparound = false,
	// if we are at the last image,
	// if we're at the last index of a multi-framed image (not animation)
	// don't wrap around to index 0
	bool bNoWrapAroundEdgeFrame = !CSettingsProvider::This().WrapAroundFolder() &&
		(m_pCurrentImage == NULL ? false : m_pCurrentImage->NumberOfFrames() > 1 && !m_pCurrentImage->IsAnimation());

	int nFrameIndex = 0;
	bool bCheckIfSameImage = true;
	m_pFileList->SetCheckpoint();
	CFileList* pOldFileList = m_pFileList;
	int nOldFrameIndex = (m_pCurrentImage == NULL) ? 0 : m_pCurrentImage->FrameIndex();
	CJPEGProvider::EReadAheadDirection eDirection = CJPEGProvider::FORWARD;
	switch (ePos) {
		case POS_First:
			m_pFileList->First();
			break;
		case POS_Last:
			m_pFileList->Last();
			break;
		case POS_Next:
		case POS_NextAnimation:
			{
				bool bGotoNextImage = true;
				nFrameIndex = Helpers::GetFrameIndex(m_pCurrentImage, true, ePos == POS_NextAnimation, bGotoNextImage);
				if (bGotoNextImage)
					m_pFileList = m_pFileList->Next();
				else
					bNoWrapAroundEdgeFrame = false; // the "next" operation didn't request going to the next image (next frame index is not current one)
				break;
			}
		case POS_StepNextFrame:
			if (m_pCurrentImage != NULL && m_pCurrentImage->NumberOfFrames() > 1) {
				nFrameIndex = (m_pCurrentImage->FrameIndex() + 1) % m_pCurrentImage->NumberOfFrames();
				bNoWrapAroundEdgeFrame = false;
			}
			break;
		case POS_StepPrevFrame:
			if (m_pCurrentImage != NULL && m_pCurrentImage->NumberOfFrames() > 1) {
				nFrameIndex = (m_pCurrentImage->FrameIndex() + m_pCurrentImage->NumberOfFrames() - 1) % m_pCurrentImage->NumberOfFrames();
				bNoWrapAroundEdgeFrame = false;
			}
			break;
		case POS_NextSlideShow:
			m_pFileList = m_pFileList->Next();
			break;
		case POS_Previous:
			{
				bool bGotoPrevImage;
				nFrameIndex = Helpers::GetFrameIndex(m_pCurrentImage, false, false, bGotoPrevImage);
				if (bGotoPrevImage) m_pFileList = m_pFileList->Prev();
				eDirection = CJPEGProvider::BACKWARD;
				bNoWrapAroundEdgeFrame = false; // previous image at edge is not a wraparound
				break;
			}
		case POS_Toggle:
			m_pFileList->ToggleBetweenMarkedAndCurrentFile();
			eDirection = CJPEGProvider::TOGGLE;
			break;
		case POS_Current:
		case POS_Clipboard:
			bCheckIfSameImage = false; // do something even when not moving iterator on filelist
			break;
		case POS_AwayFromCurrent:
			m_pFileList = m_pFileList->AwayFromCurrent();
			break;
	}

	if (bCheckIfSameImage && (m_pFileList == pOldFileList && (nOldFrameIndex == nFrameIndex || bNoWrapAroundEdgeFrame) && !m_pFileList->ChangedSinceCheckpoint())) {
		if (m_bMovieMode && m_bAutoExit) {
			CleanupAndTerminate();
		} else {
			if (CSettingsProvider::This().FlashWindowAlert()) {
				// Flash window to notify user
				FlashWindow(TRUE);  // https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-flashwindow
			}

			if (CSettingsProvider::This().BeepSoundAlert()) {
				// Use the system's default beep sound
				MessageBeep(0xFFFFFFFF);  // https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-messagebeep
			}

			return; // not placed on a new image, don't do anything
		}
	}

	if (ePos != POS_Current && ePos != POS_NextAnimation && ePos != POS_StepNextFrame && ePos != POS_StepPrevFrame && ePos != POS_Clipboard && ePos != POS_AwayFromCurrent) {
		MouseOff();
	}

	if (nFlags & KEEP_PARAMETERS) {
		if (!(m_bUserZoom || IsAdjustWindowToImage())) {
			m_dZoom = -1;
		}
	} else {
		InitParametersForNewImage();
	}
	m_pJPEGProvider->NotifyNotUsed(m_pCurrentImage);
	if (ePos == POS_Current || ePos == POS_AwayFromCurrent) {
		m_pJPEGProvider->ClearRequest(m_pCurrentImage, ePos == POS_AwayFromCurrent);
	}
	m_pCurrentImage = NULL;

	// do not perform a new image request if flagged
	if (nFlags & NO_REQUEST) {
		return;
	}

	CProcessParams procParams = CreateProcessParams(false);
	if (nFlags & KEEP_PARAMETERS) {
		procParams.ProcFlags = SetProcessingFlag(procParams.ProcFlags, PFLAG_KeepParams, true);
	}
	if (ePos == POS_Clipboard) {
		m_pCurrentImage = CClipboard::PasteImageFromClipboard(m_hWnd, procParams.ImageProcParams, procParams.ProcFlags);
		if (m_pCurrentImage != NULL) {
			m_pCurrentImage->SetFileDependentProcessParams(_T("_cbrd_"), &procParams);
			m_nLastLoadError = HelpersGUI::FileLoad_Ok;
		} else {
			m_nLastLoadError = HelpersGUI::FileLoad_PasteFromClipboardFailed;
		}
	} else {
		m_pCurrentImage = m_pJPEGProvider->RequestImage(m_pFileList, (ePos == POS_AwayFromCurrent) ? CJPEGProvider::NONE : eDirection,  
			m_pFileList->Current(), nFrameIndex, procParams,
			m_bOutOfMemoryLastImage, m_bExceptionErrorLastImage);
		m_nLastLoadError = (m_pCurrentImage == NULL) ? ((m_pFileList->Current() == NULL) ? HelpersGUI::FileLoad_NoFilesInDirectory : HelpersGUI::FileLoad_LoadError) : HelpersGUI::FileLoad_Ok;
	}
	double minimalDisplayTime = CSettingsProvider::This().MinimalDisplayTime();
	bool bSynchronize = (nFlags & KEEP_PARAMETERS) == 0;
	AfterNewImageLoaded(bSynchronize, false, minimalDisplayTime > 0);

	// if it is an animation (GIF, APNG, WebP) start playback automatically unless stepping manually
	if (m_pCurrentImage != NULL && m_pCurrentImage->IsAnimation()) {
		if (m_bIsAnimationPlaying) {
			AdjustAnimationFrameTime();
		} else if (ePos != POS_StepNextFrame && ePos != POS_StepPrevFrame) {
			StartAnimation();
		}
		if (m_pChrome != NULL) m_pChrome->Paint();
	}

	// Sleep if a minimal display time is defined
	double currentTime = Helpers::GetExactTickCount();
	if (ePos == POS_Next || ePos == POS_Previous) {
		double imageTime = currentTime - m_dLastImageDisplayTime;
		if (minimalDisplayTime > 0 && (imageTime < minimalDisplayTime)) ::Sleep((int)(minimalDisplayTime - imageTime));
	}
	m_dLastImageDisplayTime = Helpers::GetExactTickCount();

	// Do that now when using a minimal display time, as it has been skipped in AfterNewImageLoaded() to avoid wrong display during the ::Sleep()
	if (minimalDisplayTime > 0 && bSynchronize && !m_bIsAnimationPlaying) {
		AdjustWindowToImage(false);
	}

	// If a huge photo does not yet have a matching pre-rendered DIB (e.g. rapid skipping or window size changed),
	// show a fast preview first and refine to high quality on the next frame so navigation stays instant.
	if (m_pCurrentImage != NULL && m_bHQResampling && !m_pCurrentImage->IsAnimation() &&
		!m_clientRect.IsRectEmpty() && !IsImageExactlyFittingWindow() &&
		(__int64)m_pCurrentImage->OrigWidth() * m_pCurrentImage->OrigHeight() > 4 * (__int64)m_clientRect.Width() * m_clientRect.Height()) {
		CSize expectedSize = Helpers::GetVirtualImageSize(m_pCurrentImage->OrigSize(), m_clientRect.Size(),
			IsAdjustWindowToImage() ? Helpers::ZM_FitToScreenNoZoom : (m_isUserFitToScreen ? m_autoZoomFitToScreen : GetAutoZoomMode()), m_dZoom);
		CSize expectedClip(min(m_clientRect.Width(), expectedSize.cx), min(m_clientRect.Height(), expectedSize.cy));
		if (m_pCurrentImage->DIBWidth() != expectedClip.cx || m_pCurrentImage->DIBHeight() != expectedClip.cy) {
			StartLowQTimer(25);
		}
	}

	if (((nFlags & NO_UPDATE_WINDOW) == 0) && !(ePos == POS_NextSlideShow && UseSlideShowTransitionEffect())) {
		this->Invalidate(FALSE);
		// this will force to wait until really redrawn, preventing to process images but do not show them
		this->UpdateWindow();
	}

	// remove key messages accumulated so far
	if (!(nFlags & NO_REMOVE_KEY_MSG)) {
		MSG msg;
		while (::PeekMessage(&msg, this->m_hWnd, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE));
	}
}

void CMainDlg::ReloadImage(bool keepParameters, bool updateWindow) {
	int flags = keepParameters ? KEEP_PARAMETERS : 0;
	GotoImage(CMainDlg::POS_Current, updateWindow ? flags : flags | NO_UPDATE_WINDOW);
}

void CMainDlg::AdjustLDC(int nMode, double dInc) {
	if (nMode == BRIGHTEN_SHADOWS) {
		m_pImageProcParams->LightenShadows = min(1.0, max(0.0, m_pImageProcParams->LightenShadows + dInc));
	} else {
		m_pImageProcParams->DarkenHighlights = min(1.0, max(0.0, m_pImageProcParams->DarkenHighlights + dInc));
	}
	this->Invalidate(FALSE);
}

void CMainDlg::AdjustGamma(double dFactor) {
	m_pImageProcParams->Gamma *= dFactor;
	m_pImageProcParams->Gamma = min(2.0, max(0.5, m_pImageProcParams->Gamma));
	this->Invalidate(FALSE);
}

void CMainDlg::AdjustContrast(double dInc) {
	m_pImageProcParams->Contrast += dInc;
	m_pImageProcParams->Contrast = min(0.5, max(-0.5, m_pImageProcParams->Contrast));
	this->Invalidate(FALSE);
}

void CMainDlg::AdjustSharpen(double dInc) {
	m_pImageProcParams->Sharpen += dInc;
	m_pImageProcParams->Sharpen = min(0.5, max(0.0, m_pImageProcParams->Sharpen));
	this->Invalidate(FALSE);
}

// returns true on success, false if nothing was done
bool CMainDlg::PerformZoom(double dValue, bool bExponent, bool bZoomToMouse, bool bAdjustWindowToImage) {
	double dOldZoom = m_dZoom;
	m_bUserZoom = true;
	m_isUserFitToScreen = false;
	if (bExponent) {
		m_dZoom = m_dZoom * pow(m_dZoomMult, dValue);
	} else {
		m_dZoom = dValue;
	}

	if (m_pCurrentImage == NULL) {
		m_dZoom = max(Helpers::ZoomMin, min(Helpers::ZoomMax, m_dZoom));
		return true;
	}

	double dZoomMin = max(0.0001, min(Helpers::ZoomMin, GetZoomFactorForFitToScreen(false, false) * 0.5));
	m_dZoom = max(dZoomMin, min(Helpers::ZoomMax, m_dZoom));

	// always try to snap to 100%... aka if within 1% of 100%, snap exactly to it
	if (!m_bZoomFrame && abs(m_dZoom - 1.0) < 0.01) {
		m_dZoom = 1.0;
	}

	// only pause on some percent if enabled
	double pauseAtZoom = CSettingsProvider::This().ZoomPauseFactor();
	if (pauseAtZoom != 0 && !m_bZoomFrame) {
		// snap to zoom factor... aka if within 1% of the set zoom factor, snap exactly to it
		// skip it if the zoom factor is 100% since it's already checked above - save one expensive calculation of abs()
		if (pauseAtZoom != 1 && abs(m_dZoom - pauseAtZoom) < 0.01) {
			m_dZoom = pauseAtZoom;
		}

		if ((dOldZoom - pauseAtZoom) * (m_dZoom - pauseAtZoom) <= 0 && m_bInZooming && !m_bZoomMode) {
			// make a stop at 100 % (or whatever % is configured)
			m_dZoom = pauseAtZoom;
		}
	}

	// Never create images more than 65535 pixels wide or high - the basic processing cannot handle it
	int nOldXSize = (int)(m_pCurrentImage->OrigWidth() * dOldZoom + 0.5);
	int nOldYSize = (int)(m_pCurrentImage->OrigHeight() * dOldZoom + 0.5);
	int nNewXSize = (int)(m_pCurrentImage->OrigWidth() * m_dZoom + 0.5);
	int nNewYSize = (int)(m_pCurrentImage->OrigHeight() * m_dZoom + 0.5);
	if (nNewXSize > 65535 || nNewYSize > 65535) {
		double dFac = 65535.0/max(nNewXSize, nNewYSize);
		m_dZoom = m_dZoom*dFac;
		nNewXSize = (int)(m_pCurrentImage->OrigWidth() * m_dZoom + 0.5);
		nNewYSize = (int)(m_pCurrentImage->OrigHeight() * m_dZoom + 0.5);
	}

#ifdef DEBUG
	CString a; a.Format(_T("dZoom dOldZoom: %f %f\n"), m_dZoom, dOldZoom);
	::OutputDebugString(a);
#endif

	// because we've increased/decreased to the maximum zoom allowed,
	// only actually perform the zoom if the old and new dimensions differ
	// the float arithmetic doesn't always come up with the same answer, but the new sizes can be directly compared
	if (nNewXSize == nOldXSize && nNewYSize == nOldYSize) {
		// because there's rounding errors, it is possible to get stuck zooming out from fractional zoom,
		// due to the new/old size being the same, but the zoom factor still changing
		// hence, only reset the zoom value IF when zooming out (aka, it is getting smaller)
		//
		// when zooming in, do not set the old zoom value so that it can "escape" the initial few steps where
		// the zoom ratio has changed, but the size is still the same, due to rounding errors
		if (bExponent && dValue < 0) {
			// zooming out
			// NOTE: this gets triggered on pauseAtZoom
			m_dZoom = dOldZoom;  // restore previous zoom value
		}
		// zooming in does not require restoring the previous zoom value
		// because the code which checks the 65535 will re-scale the zoom factor to ensure it never exceeds 65535

		return false; // then do nothing
	}


	if (bZoomToMouse) {
		// zoom to mouse
		int nCenterX = m_bZoomMode ? m_nCapturedX : m_nMouseX;
		int nCenterY = m_bZoomMode ? m_nCapturedY : m_nMouseY;
		int nOldX = nOldXSize/2 - m_clientRect.Width()/2 + nCenterX - m_offsets.x;
		int nOldY = nOldYSize/2 - m_clientRect.Height()/2 + nCenterY - m_offsets.y;
		double dFac = m_dZoom/dOldZoom;
		m_offsets.x = Helpers::RoundToInt(nNewXSize/2 - m_clientRect.Width()/2 + nCenterX - nOldX*dFac);
		m_offsets.y = Helpers::RoundToInt(nNewYSize/2 - m_clientRect.Height()/2 + nCenterY - nOldY*dFac);
	} else {
		// zoom to center
		m_offsets.x = (int) (m_offsets.x*m_dZoom/dOldZoom);
		m_offsets.y = (int) (m_offsets.y*m_dZoom/dOldZoom);
	}

	m_bInZooming = true;
	StartLowQTimer(ZOOM_TIMEOUT);
	if (fabs(dOldZoom - m_dZoom) > 0.0001 || m_bZoomMode) {
		this->Invalidate(FALSE);
		InvalidateHelpDlg();
		if (bAdjustWindowToImage) {
			AdjustWindowToImage(false);
		}
	}

	return true;
}

static CMainDlg* s_pZoomAnimationDlg = NULL;
static UINT_PTR s_nZoomAnimationTimer = 0;
static const DWORD ZOOM_ANIMATION_MS = 160;

bool CMainDlg::AnimateZoom(double dValue, bool bExponent, bool bZoomToMouse, bool bAdjustWindowToImage) {
	// the zoom mode (Ctrl + drag) and slide shows zoom at once
	if (!CSettingsProvider::This().SmoothAnimations() || m_pCurrentImage == NULL || m_bZoomMode || m_bMovieMode) {
		StopZoomAnimation();
		return PerformZoom(dValue, bExponent, bZoomToMouse, bAdjustWindowToImage);
	}
	double dShownZoom = m_dZoom;
	CPoint shownOffsets = m_offsets;
	bool bWasRunning = m_bZoomAnimation && m_pZoomAnimImage == m_pCurrentImage;
	if (bWasRunning) m_dZoom = m_dZoomTo; // fast wheel turns add up
	bool bChanged = PerformZoom(dValue, bExponent, false, false);
	double dTarget = m_dZoom;
	m_dZoom = dShownZoom;
	m_offsets = shownOffsets;
	if (!bChanged || fabs(dTarget - dShownZoom) < 1e-9) {
		return bChanged;
	}
	m_dZoomFrom = dShownZoom;
	m_dZoomTo = dTarget;
	m_bZoomAnimToMouse = bZoomToMouse;
	m_bZoomAnimAdjust = bAdjustWindowToImage; // a window following the image size grows with the frames
	m_nZoomAnimStart = ::GetTickCount();
	m_pZoomAnimImage = m_pCurrentImage;
	if (!m_bZoomAnimation) {
		m_bZoomAnimation = true;
		s_pZoomAnimationDlg = this;
		s_nZoomAnimationTimer = ::SetTimer(NULL, 0, 10, ZoomAnimationTimer);
	}
	ZoomAnimationStep();
	return true;
}

void CMainDlg::ZoomAnimationStep() {
	if (!m_bZoomAnimation) return;
	if (m_pCurrentImage == NULL || m_pCurrentImage != m_pZoomAnimImage || m_dZoomFrom <= 0 || m_dZoomTo <= 0) {
		StopZoomAnimation();
		return;
	}
	double t = min(1.0, (double)(::GetTickCount() - m_nZoomAnimStart) / ZOOM_ANIMATION_MS);
	double dEase = 1.0 - pow(1.0 - t, 3.0);
	// the zoom changes by the same factor in each part of the time
	double dZoom = t >= 1.0 ? m_dZoomTo : m_dZoomFrom * pow(m_dZoomTo / m_dZoomFrom, dEase);
	m_bZoomFrame = true;
	PerformZoom(dZoom, false, m_bZoomAnimToMouse, m_bZoomAnimAdjust);
	m_bZoomFrame = false;
	if (t >= 1.0) {
		m_dZoom = m_dZoomTo;
		StopZoomAnimation();
		this->Invalidate(FALSE);
	}
}

void CMainDlg::StopZoomAnimation() {
	if (!m_bZoomAnimation) return;
	m_bZoomAnimation = false;
	if (s_pZoomAnimationDlg == this) {
		::KillTimer(NULL, s_nZoomAnimationTimer);
		s_pZoomAnimationDlg = NULL;
	}
}

void CALLBACK CMainDlg::ZoomAnimationTimer(HWND, UINT, UINT_PTR, DWORD) {
	if (s_pZoomAnimationDlg != NULL) {
		s_pZoomAnimationDlg->ZoomAnimationStep();
	} else {
		::KillTimer(NULL, s_nZoomAnimationTimer);
	}
}

bool CMainDlg::PerformPan(int dx, int dy, bool bAbsolute) {
	if ((m_virtualImageSize.cx > 0 && m_virtualImageSize.cx > m_clientRect.Width()) ||
		(m_virtualImageSize.cy > 0 && m_virtualImageSize.cy > m_clientRect.Height())) {
		if (bAbsolute) {
			m_offsets = CPoint(dx, dy);
		} else {
			m_offsets = CPoint(m_offsets.x + dx, m_offsets.y + dy);
		}
		m_bUserPan = true;

		this->Invalidate(FALSE);
		return true;
	}
	return false;
}

void CMainDlg::ZoomToSelection() {
	CRect zoomRect(m_pCropCtl->GetImageCropRect(false));
	if (zoomRect.Width() > 0 && zoomRect.Height() > 0 && m_pCurrentImage != NULL) {
		float fZoom;
		CPoint offsets;
		Helpers::GetZoomParameters(fZoom, offsets, m_pCurrentImage->OrigSize(), m_clientRect.Size(), zoomRect);
		if (fZoom > 0) {
			// if PerformZoom returns false, the zoom rect was invalid, don't move the offsets
			if (PerformZoom(fZoom, false, m_bMouseOn, false)) {
				m_offsets = offsets;
				m_bUserPan = true;
			}
		}
	}
}

double CMainDlg::GetZoomFactorForFitToScreen(bool bFillWithCrop, bool bAllowEnlarge) {
	if (m_pCurrentImage != NULL) {
		double dZoom;
		Helpers::GetImageRect(m_pCurrentImage->OrigWidth(), m_pCurrentImage->OrigHeight(), 
			m_clientRect.Width(), m_clientRect.Height(), true, bFillWithCrop, false, dZoom);
		double dZoomMax = bAllowEnlarge ? Helpers::ZoomMax : max(1.0, m_dZoomAtResizeStart);
		return max(0.0001, min(dZoomMax, dZoom));
	} else {
		return 1.0;
	}
}

void CMainDlg::ResetZoomToFitScreen(bool bFillWithCrop, bool bAllowEnlarge, bool bAdjustWindowSize) {
	m_isUserFitToScreen = false;
	if (m_pCurrentImage != NULL) {
		if (bAdjustWindowSize && !m_bFullScreenMode && !IsZoomed() && m_bAutoFitWndToImage) {
			m_dZoom = bAllowEnlarge ? Helpers::ZoomMax : 1;
			CRect wndRect = Helpers::GetWindowRectMatchingImageSize(m_hWnd, CSize(MIN_WND_WIDTH, MIN_WND_HEIGHT), HUGE_SIZE, m_dZoom, m_pCurrentImage, false, true, m_bWindowBorderless);
			if (m_dZoom <= 1) {
				m_dZoom = -1;
			}
			m_bResizeForNewImage = true;
			this->SetWindowPos(HWND_TOP, wndRect.left, wndRect.top, wndRect.Width(), wndRect.Height(), SWP_NOZORDER | SWP_NOCOPYBITS);
			this->GetClientRect(&m_clientRect);
			m_bResizeForNewImage = false;
			this->Invalidate(FALSE);
		} else {
			double dOldZoom = m_dZoom;
			m_dZoom = GetZoomFactorForFitToScreen(bFillWithCrop, bAllowEnlarge);
			if (bAllowEnlarge && !IsAdjustWindowToImage()) {
				m_isUserFitToScreen = true;
				m_dZoom = -1;
				m_autoZoomFitToScreen = bFillWithCrop ? Helpers::ZM_FillScreen : Helpers::ZM_FitToScreen;
			}
			m_bUserZoom = m_dZoom > 1.0;
			m_bUserPan = false;
			if (fabs(dOldZoom - m_dZoom) > 0.01) {
				this->Invalidate(FALSE);
			}
		}
	}
}

void CMainDlg::ResetZoomTo100Percents(bool bZoomToMouse) {
	if (m_pCurrentImage != NULL && fabs(m_dZoom - 1) > 0.01) {
		// the current design (unless changed) cursor always shows in windowed mode, so always zoom to cursor when not fullscreen
		PerformZoom(1.0, false, bZoomToMouse || !m_bFullScreenMode, true);
	}
}

CProcessParams CMainDlg::CreateProcessParams(bool bNoProcessingAfterLoad) {
	int nClientWidth = m_clientRect.Width();
	int nClientHeight = m_clientRect.Height();
	if (nClientWidth == 0 && nClientHeight == 0) {
		CRect rect = CMultiMonitorSupport::GetMonitorRect(m_hWnd);
		nClientWidth = rect.Width();
		nClientHeight = rect.Height();
	}
	Helpers::EAutoZoomMode eAutoZoomMode = GetAutoZoomMode();
	if (IsAdjustWindowToImage() && !bNoProcessingAfterLoad) {
		CSize maxClientSize = Helpers::GetMaxClientSize(m_hWnd);
		nClientWidth = maxClientSize.cx;
		nClientHeight = maxClientSize.cy;
		eAutoZoomMode = Helpers::ZM_FitToScreenNoZoom;
	}
	if (m_bKeepParams) {
		double dOldLightenShadows = m_pImageProcParamsKept->LightenShadows;
		*m_pImageProcParamsKept = *m_pImageProcParams;
		// when last image was detected as sunset or nightshot, do not take this value for next image
		if (m_bCurrentImageIsSpecialProcessing && m_pImageProcParams->LightenShadows == m_dCurrentInitialLightenShadows) {
			m_pImageProcParamsKept->LightenShadows = dOldLightenShadows;
		}
		m_eProcessingFlagsKept = CreateProcessingFlags(m_bHQResampling, m_bAutoContrast, false, m_bLDC, m_bKeepParams, m_bLandscapeMode);
		m_dZoomKept = (m_bUserZoom || IsAdjustWindowToImage()) ? m_dZoom : -1;
		m_offsetKept = m_bUserPan ? m_offsets : CPoint(0, 0);
		if (m_isUserFitToScreen && !IsAdjustWindowToImage()) { eAutoZoomMode = m_autoZoomFitToScreen; }

		return CProcessParams(nClientWidth, nClientHeight,
			CMultiMonitorSupport::GetMonitorRect(m_hWnd).Size(),
			CRotationParams(0),
			m_nUserRotation,
			m_dZoomKept,
			eAutoZoomMode,
			m_offsetKept,
			_SetLandscapeModeParams(m_bLandscapeMode, *m_pImageProcParamsKept), 
			SetProcessingFlag(_SetLandscapeModeFlags(m_eProcessingFlagsKept), PFLAG_NoProcessingAfterLoad, bNoProcessingAfterLoad));
	} else {
		m_isUserFitToScreen = false;
		CSettingsProvider& sp = CSettingsProvider::This();
		return CProcessParams(nClientWidth, nClientHeight, 
			CMultiMonitorSupport::GetMonitorRect(m_hWnd).Size(),
			CRotationParams(0), 0, -1, eAutoZoomMode, CPoint(0, 0),
			_SetLandscapeModeParams(m_bLandscapeMode, GetDefaultProcessingParams()),
			SetProcessingFlag(_SetLandscapeModeFlags(GetDefaultProcessingFlags(m_bLandscapeMode)), PFLAG_NoProcessingAfterLoad, bNoProcessingAfterLoad));
	}
}

void CMainDlg::ResetParamsToDefault() {
	CSettingsProvider& sp = CSettingsProvider::This();
	m_nRotation = 0;
	m_nUserRotation = 0;
	m_dZoom = m_dZoomMult = -1.0;
	m_offsets = CPoint(0, 0);
	m_bUserZoom = false;
	m_bUserPan = false;
	*m_pImageProcParams = GetDefaultProcessingParams();
	InitFromProcessingFlags(GetDefaultProcessingFlags(m_bLandscapeMode), m_bHQResampling, m_bAutoContrast, m_bAutoContrastSection, m_bLDC, m_bLandscapeMode);
}

void CMainDlg::StartSlideShowTimer(int nMilliSeconds) {
	m_nCurrentTimeout = nMilliSeconds;
	::SetTimer(this->m_hWnd, SLIDESHOW_TIMER_EVENT_ID, nMilliSeconds, NULL);
	m_pNavPanelCtl->EndNavPanelAnimation();
	m_nLastSlideShowImageTickCount = ::GetTickCount();
}

void CMainDlg::StopSlideShowTimer(void) {
	if (m_nCurrentTimeout > 0) {
		m_nCurrentTimeout = 0;
		::KillTimer(this->m_hWnd, SLIDESHOW_TIMER_EVENT_ID);
	}
}

void CMainDlg::StartMovieMode(double dFPS) {
	// if more than this number of frames are requested per seconds, it is considered to be a movie
	const double cdFPSMovie = 4.9;

	m_dMovieFPS = dFPS;

	// Save processing flags at the time movie mode starts
	if (!m_bMovieMode) {
		m_eProcFlagsBeforeMovie = CreateDefaultProcessingFlags(m_bKeepParams);
	}
	// Keep parameters during movie mode
	if (!m_bKeepParams && dFPS > cdFPSMovie) {
		ExecuteCommand(IDM_KEEP_PARAMETERS);
	}
	// Turn off high quality resamping and auto corrections when requested to play many frames per second
	if (dFPS > cdFPSMovie) {
		m_bProcFlagsTouched = true;
		m_bHQResampling = false;
		m_bAutoContrastSection = false;
		m_bAutoContrast = false;
		m_bLDC = false;
		m_bLandscapeMode = false;
	}
	m_bMovieMode = true;
	StartSlideShowTimer(Helpers::RoundToInt(1000.0/dFPS));
	AfterNewImageLoaded(false, false, false);
	Invalidate(FALSE);
}

void CMainDlg::StopMovieMode() {
	if (m_bMovieMode) {
		// undo changes done on processing parameters due to movie mode
		if (!GetProcessingFlag(m_eProcFlagsBeforeMovie, PFLAG_KeepParams)) {
			if (m_bKeepParams) {
				ExecuteCommand(IDM_KEEP_PARAMETERS);
			}
		}
		if (m_bProcFlagsTouched) {
			if (GetProcessingFlag(m_eProcFlagsBeforeMovie, PFLAG_AutoContrast)) {
				m_bAutoContrast = true;
			}
			if (GetProcessingFlag(m_eProcFlagsBeforeMovie, PFLAG_LDC)) {
				m_bLDC = true;
			}
			if (GetProcessingFlag(m_eProcFlagsBeforeMovie, PFLAG_HighQualityResampling)) {
				m_bHQResampling = true;
			}
			if (GetProcessingFlag(m_eProcFlagsBeforeMovie, PFLAG_LandscapeMode)) {
				m_bLandscapeMode = true;
			}
		}
		m_bMovieMode = false;
		m_bProcFlagsTouched = false;
		StopSlideShowTimer();
		AfterNewImageLoaded(false, false, false);
		this->Invalidate(FALSE);
	}
}

void CMainDlg::StartLowQTimer(int nTimeout) {
	m_bTemporaryLowQ = true;
	::KillTimer(this->m_hWnd, ZOOM_TIMER_EVENT_ID);
	::SetTimer(this->m_hWnd, ZOOM_TIMER_EVENT_ID, nTimeout, NULL);
}

void CMainDlg::MouseOff() {
	if (m_bMouseOn) {
		if (m_nMouseY < m_clientRect.bottom - m_pImageProcPanelCtl->PanelRect().Height() && 
			!m_bInTrackPopupMenu && !m_pNavPanelCtl->PanelRect().PtInRect(CPoint(m_nMouseX, m_nMouseY))) {
			if (m_bFullScreenMode) {
				// cursor only hides when in full screen mode
				while (::ShowCursor(FALSE) >= 0);
			}
			m_startMouse.x = m_startMouse.y = -1;
			m_bMouseOn = false;
		}
		this->InvalidateRect(m_pNavPanelCtl->PanelRect(), FALSE);
	}
}

void CMainDlg::MouseOn() {
	if (!m_bMouseOn) {
		::ShowCursor(TRUE);
		m_bMouseOn = true;
		if (m_pNavPanelCtl != NULL) { // can be called very early
			this->InvalidateRect(m_pNavPanelCtl->PanelRect(), FALSE);
		}
	}
}

void CMainDlg::InitParametersForNewImage() {
	if (!m_bKeepParams) {
		ResetParamsToDefault();
	} else if (!(m_bUserZoom || IsAdjustWindowToImage())) {
		m_dZoom = -1;
	}

	m_bAutoContrastSection = false;
	*m_pImageProcParams2 = GetNoProcessingParams();
	m_eProcessingFlags2 = PFLAG_HighQualityResampling;

	if (!m_bIsAnimationPlaying) {
		m_bInZooming = m_bTemporaryLowQ = m_bShowZoomFactor = false;
	}
}

void CMainDlg::ExchangeProcessingParams() {
	bool bOldAutoContrastSection = m_bAutoContrastSection;
	CImageProcessingParams tempParams = *m_pImageProcParams;
	EProcessingFlags tempFlags = CreateDefaultProcessingFlags();
	*m_pImageProcParams = *m_pImageProcParams2;
	InitFromProcessingFlags(m_eProcessingFlags2, m_bHQResampling, m_bAutoContrast, m_bAutoContrastSection, m_bLDC, m_bLandscapeMode);
	*m_pImageProcParams2 = tempParams;
	m_eProcessingFlags2 = tempFlags;
	m_bAutoContrastSection = bOldAutoContrastSection; // this flag cannot be exchanged this way
	this->Invalidate(FALSE);
}

void CMainDlg::AfterNewImageLoaded(bool bSynchronize, bool bAfterStartup, bool noAdjustWindow) {
	StopZoomAnimation();
	m_bStartScreen = false;
	if (m_bRecordRecent && m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage() && m_pFileList != NULL && m_pFileList->Current() != NULL) {
		CStartScreen::AddRecent(m_pFileList->Current());
		m_bRecordRecent = false;
	}
	m_pAnnotations->Clear(); // drawings belong to the image they were made on
	EndTextLayer(); // the words belong to the image they were read from
	m_nSavedChangeCount = (m_pCurrentImage != NULL) ? m_pCurrentImage->GetChangeCount() : 0;
	m_sMetadataFile.Empty(); // the file could have been changed
	// undo entries of editing belong to the previous image, the file operations stay
	auto RemoveEdits = [](std::vector<CUndoEntry>& stack) {
		stack.erase(std::remove_if(stack.begin(), stack.end(), [](const CUndoEntry& e) { return e.Kind == UNDO_EDIT; }), stack.end());
	};
	RemoveEdits(m_undoStack);
	RemoveEdits(m_redoStack);
	m_bEditPending = false;
	ClearTransparency(false);
	UpdateWindowTitle();
	InvalidateHelpDlg();
	m_pDirectoryWatcher->SetCurrentFile(CurrentFileName(false));
	if (!m_bIsAnimationPlaying) m_pNavPanelCtl->HideNavPanelTemporary();
	m_pPanelMgr->AfterNewImageLoaded();
	m_pCropCtl->AbortCropping();
	if (m_pCurrentImage != NULL) m_pCropCtl->SetImageSize(m_pCurrentImage->OrigSize()); // inform CropCtl of the image size for CropImageAR
	m_pPrintImage->ClearOffsets();
	if (bSynchronize) {
		// after loading an image, the per image processing parameters must be synchronized with
		// the current processing parameters
		bool bLastWasSpecialProcessing = m_bCurrentImageIsSpecialProcessing;
		bool bLastWasInParamDB = m_bCurrentImageInParamDB;
		m_bCurrentImageInParamDB = false;
		m_bCurrentImageIsSpecialProcessing = false;
		if (m_pCurrentImage != NULL) {
			m_dCurrentInitialLightenShadows = m_pCurrentImage->GetInitialProcessParams().LightenShadows;
			m_bCurrentImageInParamDB = m_pCurrentImage->IsInParamDB();
			m_bCurrentImageIsSpecialProcessing = m_pCurrentImage->GetLightenShadowFactor() != 1.0f;
			if (!m_bKeepParams) {
				m_bHQResampling = GetProcessingFlag(m_pCurrentImage->GetInitialProcessFlags(), PFLAG_HighQualityResampling);
				m_bAutoContrast = GetProcessingFlag(m_pCurrentImage->GetInitialProcessFlags(), PFLAG_AutoContrast);
				m_bLDC = GetProcessingFlag(m_pCurrentImage->GetInitialProcessFlags(), PFLAG_LDC);

				m_nRotation = m_pCurrentImage->GetInitialRotation();
				m_dZoom = m_pCurrentImage->GetInititialZoom();
				m_offsets = m_pCurrentImage->GetInitialOffsets();

				if (m_pCurrentImage->HasZoomStoredInParamDB()) {
					m_bUserZoom = m_bUserPan = true;
				}

				*m_pImageProcParams = m_pCurrentImage->GetInitialProcessParams();
			} else if (m_bCurrentImageIsSpecialProcessing && m_bKeepParams) {
				// set this factor, no matter if we keep parameters
				m_pImageProcParams->LightenShadows = m_pCurrentImage->GetInitialProcessParams().LightenShadows;
			} else if (bLastWasSpecialProcessing && m_bKeepParams) {
				// take kept value when last was special processing as the special processing value is not usable
				m_pImageProcParams->LightenShadows = m_pImageProcParamsKept->LightenShadows;
			}
			if (m_bKeepParams) {
				m_nRotation = m_pCurrentImage->GetInitialRotation() + m_nUserRotation;
			}
		}
		if (!bAfterStartup && !m_bIsAnimationPlaying && !noAdjustWindow) {
			AdjustWindowToImage(false);
		}
	}
}

bool CMainDlg::IsAdjustWindowToImage() {
	return !m_bFullScreenMode && !::IsZoomed(m_hWnd) && m_bAutoFitWndToImage;
}

bool CMainDlg::IsImageExactlyFittingWindow() {
	return (m_pCurrentImage != NULL) && m_pCurrentImage->DIBWidth() == m_clientRect.Width() && m_pCurrentImage->DIBHeight() == m_clientRect.Height();
}

void CMainDlg::AdjustWindowToImage(bool bAfterStartup) {
	if (IsAdjustWindowToImage() && (m_pCurrentImage != NULL || bAfterStartup)) {
		// window size shall be adjusted to image size (at least keep aspect ratio)
		double dZoom = m_dZoom;
		CRect windowRect = Helpers::GetWindowRectMatchingImageSize(m_hWnd, CSize(MIN_WND_WIDTH, MIN_WND_HEIGHT), HUGE_SIZE, dZoom, m_pCurrentImage, bAfterStartup, dZoom < 0, m_bWindowBorderless);
		CRect defaultRect = CMultiMonitorSupport::GetDefaultWindowRect();
		if (bAfterStartup && CSettingsProvider::This().ExplicitWindowRect()) {
			windowRect = CRect(defaultRect.TopLeft(), windowRect.Size());
		}
		CRect currentRect;
		this->GetWindowRect(&currentRect);
		if (!bAfterStartup && currentRect == windowRect) {
			return;
		}
		m_bResizeForNewImage = true;
		this->Invalidate(FALSE);
		this->SetWindowPos(HWND_TOP, windowRect.left, windowRect.top, windowRect.Width(), windowRect.Height(), SWP_NOZORDER | SWP_NOCOPYBITS);
		this->GetClientRect(&m_clientRect);
		m_bResizeForNewImage = false;
		// the invalidation of the resize can get lost with the custom window frame (rotating an image), repaint again shortly after
		this->RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_NOERASE | RDW_UPDATENOW);
		this->SetTimer(REPAINT_TIMER_EVENT_ID, 150);
	}
}

void CMainDlg::CheckIfApplyAutoFitWndToImage(bool bInInitDialog) {
	if (CSettingsProvider::This().AutoFullScreen()) {
		if (!Helpers::CanDisplayImageWithoutResize(m_hWnd, m_pCurrentImage)) {
			if (!bInInitDialog) {
				ExecuteCommand(IDM_FULL_SCREEN_MODE);
			}
			m_bFullScreenMode = true;
			m_bTemporaryLowQ = false;
			MouseOff();
		} else {
			m_bAutoFitWndToImage = true;
		}
	}
}

void CMainDlg::SaveParameters() {
	if (m_bMovieMode) {
		return;
	}

	EProcessingFlags eFlags = CreateDefaultProcessingFlags(m_bKeepParams);
	CString sText = HelpersGUI::GetINIFileSaveConfirmationText(*m_pImageProcParams, eFlags,
		m_pFileList->GetNavigationMode(), m_pFileList->GetSorting(), m_pFileList->IsSortedAscending(), GetAutoZoomMode(), m_pNavPanelCtl->IsActive(),
		m_bShowFileName, m_pEXIFDisplayCtl->IsActive(), m_eTransitionEffect);

	if (IDYES == HelpersGUI::AskToSave(m_hWnd, CNLS::GetString(_T("Confirm save default parameters")), sText, false)) {
		CSettingsProvider::This().SaveSettings(*m_pImageProcParams, eFlags, m_pFileList->GetNavigationMode(), m_pFileList->GetSorting(), m_pFileList->IsSortedAscending(),
			m_eAutoZoomModeWindowed, m_eAutoZoomModeFullscreen, m_pNavPanelCtl->IsActive(), m_bShowFileName, m_pEXIFDisplayCtl->IsActive(), m_eTransitionEffect);
	}
}

CRect CMainDlg::ScreenToDIB(const CSize& sizeDIB, const CRect& rect) {
	int nOffsetX = (sizeDIB.cx - m_clientRect.Width())/2;
	int nOffsetY = (sizeDIB.cy - m_clientRect.Height())/2;

	CRect rectDIB = CRect(rect.left + nOffsetX, rect.top + nOffsetY, rect.right + nOffsetX, rect.bottom + nOffsetY);
	
	CRect rectClipped;
	rectClipped.IntersectRect(rectDIB, CRect(0, 0, sizeDIB.cx, sizeDIB.cy));
	return rectClipped;
}

bool CMainDlg::ScreenToImage(float & fX, float & fY) {
	if (m_pCurrentImage == NULL) {
		return false;
	}
	int nOffsetX = (m_pCurrentImage->DIBWidth() - m_clientRect.Width())/2;
	int nOffsetY = (m_pCurrentImage->DIBHeight() - m_clientRect.Height())/2;

	fX += nOffsetX;
	fY += nOffsetY;

	m_pCurrentImage->DIBToOrig(fX, fY);

	return true;
}

bool CMainDlg::ImageToScreen(float & fX, float & fY) {
	if (m_pCurrentImage == NULL) {
		return false;
	}
	m_pCurrentImage->OrigToDIB(fX, fY);

	int nOffsetX = (m_pCurrentImage->DIBWidth() - m_clientRect.Width())/2;
	int nOffsetY = (m_pCurrentImage->DIBHeight() - m_clientRect.Height())/2;

	fX -= nOffsetX;
	fY -= nOffsetY;

	return true;
}

/// <summary>
/// Get current filename/filepath
/// </summary>
/// <param name="bFileTitle">If true, returns only the filename part.  If false, returns complete filepath</param>
/// <returns>Returns the filename either just the title or full filepath</returns>
LPCTSTR CMainDlg::CurrentFileName(bool bFileTitle) {
	if (m_pCurrentImage != NULL && m_pCurrentImage->IsClipboardImage()) {
		return CNLS::GetString(_T("Clipboard Image"));
	}

	if (m_pFileList != NULL) {
		return bFileTitle ? m_pFileList->CurrentFileTitle() : m_pFileList->Current();
	} else {
		return NULL;
	}
}

void CMainDlg::SetCursorForMoveSection() {
	if (!m_pCropCtl->IsCropping()) {
		if (m_pZoomNavigatorCtl->IsPointInZoomNavigatorThumbnail(CPoint(m_nMouseX, m_nMouseY)) || m_bDragging) {
			::SetCursor(::LoadCursor(NULL, IDC_SIZEALL));
			m_bPanMouseCursorSet = true;
		} else if (m_bPanMouseCursorSet) {
			::SetCursor(::LoadCursor(NULL, IDC_ARROW));
			m_bPanMouseCursorSet = false;
		}
	}
}

void CMainDlg::ToggleMonitor() {
	if (CMultiMonitorSupport::IsMultiMonitorSystem() && !m_bSpanVirtualDesktop) {
		int nMaxMonitorIdx = ::GetSystemMetrics(SM_CMONITORS);
		if (m_nMonitor == -1) {
			// index unknown, search
			for (int i = 0; i < nMaxMonitorIdx; i++) {
				if (m_monitorRect == CMultiMonitorSupport::GetMonitorRect(i)) {
					m_nMonitor = i;
					break;
				}
			}
		}
		m_dZoom = -1.0;
		this->Invalidate(FALSE);
		m_nMonitor = (m_nMonitor + 1) % nMaxMonitorIdx;
		m_monitorRect = CMultiMonitorSupport::GetMonitorRect(m_nMonitor);
		SetWindowPos(HWND_TOP, &m_monitorRect, SWP_NOZORDER);
		this->GetClientRect(&m_clientRect);
	}
}

CRect CMainDlg::GetZoomTextRect(CRect imageProcessingArea) {
	int nZoomTextRectBottomOffset = (m_clientRect.Width() < HelpersGUI::ScaleToScreen(800)) ? 25 : ZOOM_TEXT_RECT_OFFSET;
	int nStartX = imageProcessingArea.right - HelpersGUI::ScaleToScreen(ZOOM_TEXT_RECT_WIDTH + ZOOM_TEXT_RECT_OFFSET);
	if (m_pImageProcPanelCtl->IsVisible()) {
		nStartX = max(nStartX, m_pImageProcPanelCtl->GetUnsharpMaskButtonRect().right);
	}
	int nEndX = nStartX + HelpersGUI::ScaleToScreen(ZOOM_TEXT_RECT_WIDTH);
	if (m_pImageProcPanelCtl->IsVisible()) {
		nEndX = min(nEndX, imageProcessingArea.right - 2);
	}
	return CRect(nStartX, 
		imageProcessingArea.bottom - HelpersGUI::ScaleToScreen(ZOOM_TEXT_RECT_HEIGHT + nZoomTextRectBottomOffset), 
		nEndX, imageProcessingArea.bottom - HelpersGUI::ScaleToScreen(nZoomTextRectBottomOffset));
}

void CMainDlg::EditINIFile(bool bGlobalINI) {
	LPCTSTR sINIFileName = bGlobalINI ? CSettingsProvider::This().GetGlobalINIFileName() : CSettingsProvider::This().GetUserINIFileName();
	if (!bGlobalINI) {
		if (!CSettingsProvider::This().ExistsUserINI()) {
			// No user INI file, ask if global INI shall be copied
			if (IDYES == ::MessageBox(m_hWnd, CNLS::GetString(_T("No user INI file exists yet. Create user INI file from INI file template?")), _T(APP_TITLE), MB_YESNO | MB_ICONQUESTION)) {
				CSettingsProvider::This().CopyUserINIFromTemplate();
			} else {
				return;
			}
		}
	}

	Helpers::EIniEditor iniEditor = CSettingsProvider::This().IniEditor();
	CString command;
	LPCTSTR argument;
	if (iniEditor == Helpers::INI_Notepad) {
		command = Helpers::SystemProgramPath(_T("notepad.exe"));
		argument = sINIFileName;
	} else if (iniEditor == Helpers::INI_System) {
		command = sINIFileName;
		argument = NULL;
	} else {
		command = CSettingsProvider::This().CustomIniEditor();
		command.Replace(_T("%exepath%"), CSettingsProvider::This().GetEXEPath());	
		argument = sINIFileName;
	}
	::ShellExecute(m_hWnd, _T("open"), command, argument, NULL, SW_SHOW);
}

void CMainDlg::UpdateWindowTitle() {
	bool bShowFullPathInTitle  = CSettingsProvider::This().ShowFullPathInTitle();
	LPCTSTR sCurrentFileName = CurrentFileName(!bShowFullPathInTitle);

	if (sCurrentFileName == NULL || m_pCurrentImage == NULL) {
		this->SetWindowText(_T(APP_TITLE));
	} else {
		CString sWindowText =  sCurrentFileName;
		sWindowText += Helpers::GetMultiframeIndex(m_pCurrentImage);
		if (CSettingsProvider::This().ShowEXIFDateInTitle()) {
			CEXIFReader* pEXIF = m_pCurrentImage->GetEXIFReader();
			CRawMetadata* pRawMetadata = m_pCurrentImage->GetRawMetadata();
			if (pEXIF != NULL && pEXIF->GetAcquisitionTime().wYear > 1600) {
				sWindowText += " - " + Helpers::SystemTimeToString(pEXIF->GetAcquisitionTime());
			} else if (pRawMetadata != NULL && pRawMetadata->GetAcquisitionTime().wYear > 1985) {
				sWindowText += " - " + Helpers::SystemTimeToString(pRawMetadata->GetAcquisitionTime());
			}
		}
		sWindowText += " - " + CString(APP_TITLE);
		this->SetWindowText(sWindowText);
	}
}

bool CMainDlg::PrepareForModalPanel() {
	m_pImageProcPanelCtl->SetVisible(false);
	bool bOldShowNavPanel = m_pNavPanelCtl->IsActive();
	m_pNavPanelCtl->SetActive(false);
	StopSlideShowTimer();
	StopMovieMode();
	StopAnimation();
	return bOldShowNavPanel;
}

int CMainDlg::TrackPopupMenu(CPoint pos, HMENU hMenu) {
	m_bInTrackPopupMenu = true;
	int nMenuCmd = ::TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_RIGHTBUTTON | TPM_NONOTIFY | TPM_RETURNCMD,
		pos.x, pos.y, 0, this->m_hWnd, NULL);
	m_bInTrackPopupMenu = false;
	return nMenuCmd;
}

///////////////////////////////////////////////////////////////////////////////////
// Menu bar, toolbar and conversion
///////////////////////////////////////////////////////////////////////////////////

bool CMainDlg::IsToolbarShown() { return m_pChrome != NULL && m_pChrome->IsToolbarShown(); }
bool CMainDlg::IsStatusBarShown() { return m_pChrome != NULL && m_pChrome->IsStatusBarShown(); }
bool CMainDlg::IsSidePanelShown() { return m_pChrome != NULL && m_pChrome->IsSidePanelShown(); }

// Entries of the menu bar menus: a command is copied from the context menu, MENUBAR_SUBMENU(cmd) copies the
// sub menu of the context menu containing the command, negative values are entries that are not in the context menu
#define MENUBAR_SUBMENU(cmd) ((cmd) | 0x40000000)
enum {
	MBAR_SEPARATOR = -1, MBAR_CONVERT = -2, MBAR_TOOLBAR = -3, MBAR_STATUSBAR = -4, MBAR_SIDEPANEL = -5,
	MBAR_EDITPANEL = -6, MBAR_EXPLORER_MENU = -7, MBAR_FIRST_IMAGE = -8, MBAR_LAST_IMAGE = -9, MBAR_HELP = -10,
	MBAR_COMPARE = -11, MBAR_RESET = -12, MBAR_UNSHARP = -13, MBAR_COLLAPSE = -14, MBAR_RESIZE = -15, MBAR_SETTINGS = -16, MBAR_OCR = -17, MBAR_SHARE = -18, MBAR_EXPORT = -19, MBAR_FILMSTRIP = -20, MBAR_SIMILAR = -21, MBAR_REMOVE_BACKGROUND = -22, MBAR_CONVERT_FOLDER = -23, MBAR_SHORTCUTS = -24, MBAR_METADATA = -25, MBAR_SCREENSHOT = -26, MBAR_UNDO = -27, MBAR_RATING = -28, MBAR_START = -29, MBAR_PIN = -30,
	MBAR_COPY_FILE = -31, MBAR_COPY_TO_FOLDER = -32, MBAR_MOVE_TO_FOLDER = -33, MBAR_UPDATES = -34,
	MBAR_PROPERTIES = -35, MBAR_OPEN_WITH_OTHER = -36, MBAR_NEW_WINDOW = -37,
	MBAR_COPY_NAME = -38, MBAR_DUPLICATE = -39, MBAR_DATA_URI = -40, MBAR_TAGS = -41, MBAR_MAP = -42, MBAR_GOTO = -43,
	MBAR_TAG_FILTER = -44, MBAR_PICK_COLOR = -45, MBAR_GRID = -46, MBAR_TIMELINE = -47, MBAR_SEARCH = -48,
	MBAR_COMPACT_TOOLBAR = -49, MBAR_CLASSIC_UI = -50, MBAR_THEME = -51
};

static const int s_menuBarFile[] = { IDM_OPEN, MBAR_START, MENUBAR_SUBMENU(IDM_FIRST_OPENWITH_CMD), MBAR_OPEN_WITH_OTHER, MBAR_NEW_WINDOW, IDM_SAVE, MBAR_EXPORT, MBAR_CONVERT, MBAR_SHARE, MBAR_METADATA, MBAR_TAGS, MBAR_PIN, IDM_RELOAD, MBAR_SEPARATOR,
	IDM_EXPLORE, IDM_COPY_PATH, MBAR_COPY_FILE, MBAR_COPY_NAME, MBAR_DATA_URI, MBAR_DUPLICATE, MBAR_COPY_TO_FOLDER, MBAR_MOVE_TO_FOLDER, MBAR_PROPERTIES, IDM_PRINT, IDM_BATCH_COPY, MENUBAR_SUBMENU(IDM_TOUCH_IMAGE), MENUBAR_SUBMENU(IDM_SET_WALLPAPER_ORIG), MBAR_SEPARATOR, IDM_EXIT };
static const int s_menuBarEdit[] = { MBAR_UNDO, MBAR_SEPARATOR, IDM_COPY, IDM_COPY_FULL, IDM_PASTE, MBAR_SEPARATOR, MENUBAR_SUBMENU(IDM_ROTATE_90), MENUBAR_SUBMENU(IDM_ROTATE_90_LOSSLESS),
	MBAR_EDITPANEL, MBAR_COMPARE, MBAR_RESET, MBAR_UNSHARP, MBAR_RESIZE, MBAR_OCR, MBAR_REMOVE_BACKGROUND, MBAR_SEPARATOR, IDM_AUTO_CORRECTION, IDM_LDC, IDM_KEEP_PARAMETERS, MBAR_SEPARATOR, IDM_SAVE_PARAM_DB, IDM_CLEAR_PARAM_DB };
static const int s_menuBarView[] = { MBAR_GRID, MBAR_TIMELINE, MBAR_SEPARATOR, MBAR_TOOLBAR, MBAR_COMPACT_TOOLBAR, MBAR_STATUSBAR, MBAR_FILMSTRIP, MBAR_SIDEPANEL, MBAR_COLLAPSE, MBAR_SEPARATOR, MBAR_THEME, MBAR_CLASSIC_UI, MBAR_SEPARATOR, IDM_SHOW_FILEINFO, IDM_SHOW_FILENAME, IDM_SHOW_NAVPANEL,
	MBAR_SEPARATOR, MENUBAR_SUBMENU(IDM_FIT_TO_SCREEN), MENUBAR_SUBMENU(IDM_AUTO_ZOOM_FIT_NO_ZOOM) };
static const int s_menuBarNavigate[] = { IDM_NEXT, IDM_PREV, MBAR_FIRST_IMAGE, MBAR_LAST_IMAGE, MBAR_GOTO, MBAR_SEPARATOR, MENUBAR_SUBMENU(IDM_LOOP_FOLDER),
	MENUBAR_SUBMENU(IDM_SORT_MOD_DATE), MBAR_RATING, MBAR_TAG_FILTER, MENUBAR_SUBMENU(IDM_SLIDESHOW_START), IDM_STOP_MOVIE };
static const int s_menuBarTools[] = { MBAR_SEARCH, MBAR_SEPARATOR, MBAR_SCREENSHOT, MBAR_SEPARATOR, MBAR_CONVERT, MBAR_CONVERT_FOLDER, MBAR_EXPLORER_MENU, MBAR_SEPARATOR, MBAR_SIMILAR, MBAR_PICK_COLOR, MBAR_SETTINGS, MBAR_SEPARATOR, MENUBAR_SUBMENU(IDM_EDIT_USER_CONFIG), MENUBAR_SUBMENU(IDM_FIRST_USER_CMD) };
static const int s_menuBarHelp[] = { MBAR_HELP, MBAR_SHORTCUTS, MBAR_SEPARATOR, IDM_ABOUT };

// Position of the (non popup) item with the given command, -1 if not found
static int FindMenuCommandPos(HMENU hMenu, UINT nCommand) {
	for (int i = 0; i < ::GetMenuItemCount(hMenu); i++) {
		if (::GetSubMenu(hMenu, i) == NULL && ::GetMenuItemID(hMenu, i) == nCommand) {
			return i;
		}
	}
	return -1;
}

// Position of the popup item whose sub menu directly contains the given command, -1 if not found
static int FindSubMenuPos(HMENU hMenu, UINT nCommand) {
	for (int i = 0; i < ::GetMenuItemCount(hMenu); i++) {
		HMENU hSubMenu = ::GetSubMenu(hMenu, i);
		if (hSubMenu != NULL && FindMenuCommandPos(hSubMenu, nCommand) >= 0) {
			return i;
		}
	}
	return -1;
}

// Appends a deep copy of the item at position nPos of hSource to hTarget
static void AppendMenuItemCopy(HMENU hSource, int nPos, HMENU hTarget) {
	TCHAR buffer[256];
	MENUITEMINFO info{ 0 };
	info.cbSize = sizeof(info);
	info.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_SUBMENU | MIIM_STRING;
	info.dwTypeData = buffer;
	info.cch = 255;
	if (!::GetMenuItemInfo(hSource, nPos, TRUE, &info)) {
		return;
	}
	if (info.hSubMenu != NULL) {
		HMENU hSubMenuCopy = ::CreatePopupMenu();
		for (int i = 0; i < ::GetMenuItemCount(info.hSubMenu); i++) {
			AppendMenuItemCopy(info.hSubMenu, i, hSubMenuCopy);
		}
		info.hSubMenu = hSubMenuCopy;
	}
	info.dwTypeData = buffer;
	::InsertMenuItem(hTarget, ::GetMenuItemCount(hTarget), TRUE, &info);
}

// Appends a menu item with the translated text and the keyboard shortcut of the command
static void AppendMenuString(CKeyMap* pKeyMap, HMENU hMenu, UINT nCommand, LPCTSTR sEnglishText, bool bChecked, bool bEnabled) {
	CString sText = CNLS::GetString(sEnglishText);
	CString sKey = (pKeyMap != NULL) ? pKeyMap->GetKeyStringForCommand(nCommand) : CString();
	if (!sKey.IsEmpty()) {
		sText += _T("	") + sKey;
	}
	::AppendMenu(hMenu, MF_STRING | (bChecked ? MF_CHECKED : 0) | (bEnabled ? 0 : MF_GRAYED), nCommand, sText);
}

// True if the item is a separator. GetMenuState() can not be used: for sub menus its high byte is the number of items.
static bool IsMenuSeparator(HMENU hMenu, int nPos) {
	MENUITEMINFO info{ 0 };
	info.cbSize = sizeof(info);
	info.fMask = MIIM_FTYPE;
	return ::GetMenuItemInfo(hMenu, nPos, TRUE, &info) && (info.fType & MFT_SEPARATOR) != 0;
}

// Removes separators at the start, at the end and following each other
static void RemoveSurplusSeparators(HMENU hMenu) {
	bool bLastWasSeparator = true;
	for (int i = 0; i < ::GetMenuItemCount(hMenu); i++) {
		bool bIsSeparator = IsMenuSeparator(hMenu, i);
		if (bIsSeparator && bLastWasSeparator) {
			::DeleteMenu(hMenu, i, MF_BYPOSITION);
			i--;
		} else {
			bLastWasSeparator = bIsSeparator;
		}
	}
	int nCount = ::GetMenuItemCount(hMenu);
	if (nCount > 0 && IsMenuSeparator(hMenu, nCount - 1)) {
		::DeleteMenu(hMenu, nCount - 1, MF_BYPOSITION);
	}
}

HMENU CMainDlg::CreateRatingMenu() {
	HMENU hRatingMenu = ::CreatePopupMenu();
	bool bHasFolder = m_pFileList != NULL && m_pFileList->Size() > 0;
	AppendMenuString(m_pKeyMap, hRatingMenu, IDM_SORT_RATING, _T("Sort by star rating"), m_pFileList != NULL && m_pFileList->GetSorting() == Helpers::FS_Rating, bHasFolder);
	::AppendMenu(hRatingMenu, MF_SEPARATOR, 0, NULL);
	LPCTSTR filters[6] = { _T("All images"), _T("1 star or more"), _T("2 stars or more"), _T("3 stars or more"), _T("4 stars or more"), _T("Only 5 stars") };
	for (int i = 0; i <= 5; i++) {
		AppendMenuString(m_pKeyMap, hRatingMenu, IDM_RATING_FILTER_0 + i, filters[i], CFileList::GetMinRating() == i, bHasFolder);
	}
	return hRatingMenu;
}

HMENU CMainDlg::CreateMenuBarMenu(int nIndex) {
	const int* pEntries;
	int nEntries;
	switch (nIndex) {
		case 0: pEntries = s_menuBarFile; nEntries = sizeof(s_menuBarFile) / sizeof(int); break;
		case 1: pEntries = s_menuBarEdit; nEntries = sizeof(s_menuBarEdit) / sizeof(int); break;
		case 2: pEntries = s_menuBarView; nEntries = sizeof(s_menuBarView) / sizeof(int); break;
		case 3: pEntries = s_menuBarNavigate; nEntries = sizeof(s_menuBarNavigate) / sizeof(int); break;
		case 4: pEntries = s_menuBarTools; nEntries = sizeof(s_menuBarTools) / sizeof(int); break;
		case 5: pEntries = s_menuBarHelp; nEntries = sizeof(s_menuBarHelp) / sizeof(int); break;
		default: return NULL;
	}

	// The context menu has the texts, shortcuts, check marks and enabled states already set up
	HMENU hContextMenuRoot = NULL;
	HMENU hContextMenu = LoadPreparedContextMenu(hContextMenuRoot);
	if (hContextMenu == NULL) {
		return NULL;
	}

	bool bHasFileImage = m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage() && !m_bMovieMode;
	HMENU hMenu = ::CreatePopupMenu();
	for (int i = 0; i < nEntries; i++) {
		int nEntry = pEntries[i];
		switch (nEntry) {
			case MBAR_SEPARATOR:
				::AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
				break;
			case MBAR_CONVERT:
				::AppendMenu(hMenu, MF_POPUP | MF_STRING | (bHasFileImage ? 0 : MF_GRAYED),
					(UINT_PTR)Converter::CreatePresetMenu(IDM_FIRST_CONVERT_CMD), CNLS::GetString(_T("Convert to")));
				break;
			case MBAR_TOOLBAR:
				AppendMenuString(m_pKeyMap, hMenu, IDM_TOGGLE_TOOLBAR, _T("Toolbar"), m_pChrome->GetShowToolbar(), true);
				break;
			case MBAR_COMPACT_TOOLBAR:
				AppendMenuString(m_pKeyMap, hMenu, IDM_TOGGLE_COMPACT_TOOLBAR, _T("Compact toolbar"),
					m_pChrome->IsCompactToolbar(), !CSettingsProvider::This().ClassicUI());
				break;
			case MBAR_CLASSIC_UI:
				AppendMenuString(m_pKeyMap, hMenu, IDM_TOGGLE_CLASSIC_UI, _T("Classic interface"),
					CSettingsProvider::This().ClassicUI(), true);
				break;
			case MBAR_THEME: {
				HMENU hThemeMenu = ::CreatePopupMenu();
				CSettingsProvider::EChromeThemeMode eTheme = CSettingsProvider::This().ChromeThemeMode();
				AppendMenuString(m_pKeyMap, hThemeMenu, IDM_THEME_AUTO, _T("System (Auto)"), eTheme == CSettingsProvider::THEME_AUTO, true);
				AppendMenuString(m_pKeyMap, hThemeMenu, IDM_THEME_DARK, _T("Dark"), eTheme == CSettingsProvider::THEME_DARK, true);
				AppendMenuString(m_pKeyMap, hThemeMenu, IDM_THEME_LIGHT, _T("Light"), eTheme == CSettingsProvider::THEME_LIGHT, true);
				// Lucid Viewer: accent color and background tone
				::AppendMenu(hThemeMenu, MF_SEPARATOR, 0, NULL);
				HMENU hAccentMenu = ::CreatePopupMenu();
				int nAccent = ThemePresets::FindAccent(CSettingsProvider::This().AccentColor());
				for (int i = 0; i < ThemePresets::ACCENT_COUNT; i++) {
					AppendMenuString(m_pKeyMap, hAccentMenu, IDM_ACCENT_FIRST + i, ThemePresets::ACCENTS[i].Name, nAccent == i, true);
				}
				::AppendMenu(hAccentMenu, MF_SEPARATOR, 0, NULL);
				AppendMenuString(m_pKeyMap, hAccentMenu, IDM_ACCENT_SYSTEM, _T("Windows accent color"), nAccent < 0, true);
				::AppendMenu(hThemeMenu, MF_POPUP | MF_STRING, (UINT_PTR)hAccentMenu, CNLS::GetString(_T("Accent color")));
				HMENU hToneMenu = ::CreatePopupMenu();
				ThemePresets::ETone eTone = ThemePresets::FindTone(CSettingsProvider::This().BackgroundTone());
				for (int i = 0; i < ThemePresets::TONE_COUNT; i++) {
					AppendMenuString(m_pKeyMap, hToneMenu, IDM_TONE_FIRST + i, ThemePresets::TONE_NAMES[i], (int)eTone == i,
						i != ThemePresets::TONE_BLACK || DarkUI::IsDark());
				}
				::AppendMenu(hThemeMenu, MF_POPUP | MF_STRING, (UINT_PTR)hToneMenu, CNLS::GetString(_T("Background tone")));
				::AppendMenu(hMenu, MF_POPUP | MF_STRING, (UINT_PTR)hThemeMenu, CNLS::GetString(_T("Theme")));
				break;
			}
			case MBAR_STATUSBAR:
				AppendMenuString(m_pKeyMap, hMenu, IDM_TOGGLE_STATUSBAR, _T("Status bar"), m_pChrome->GetShowStatusBar(), true);
				break;
			case MBAR_SIDEPANEL:
				AppendMenuString(m_pKeyMap, hMenu, IDM_TOGGLE_SIDEPANEL, _T("Information panel"), m_pChrome->GetShowSidePanel(), true);
				break;
			case MBAR_EDITPANEL:
				AppendMenuString(m_pKeyMap, hMenu, IDM_TOGGLE_EDITPANEL, _T("Image processing panel"),
					m_pChrome->IsEnabled() ? m_pChrome->IsEditTabShown() : m_pImageProcPanelCtl->IsPinned(), m_pCurrentImage != NULL);
				break;
			case MBAR_COMPARE:
				AppendMenuString(m_pKeyMap, hMenu, IDM_COMPARE_BEFORE_AFTER, _T("Compare before and after editing"), m_bCompareMode, m_pCurrentImage != NULL);
				break;
			case MBAR_RESET:
				AppendMenuString(m_pKeyMap, hMenu, IDM_RESET_PROCESSING, _T("Reset all values to the defaults"), false, m_pCurrentImage != NULL);
				break;
			case MBAR_REMOVE_BACKGROUND:
				AppendMenuString(m_pKeyMap, hMenu, IDM_REMOVE_BACKGROUND, _T("Remove background"), false, m_pCurrentImage != NULL);
				break;
			case MBAR_SHORTCUTS:
				AppendMenuString(m_pKeyMap, hMenu, IDM_COMMAND_PALETTE, _T("Command palette..."), false, true);
				AppendMenuString(m_pKeyMap, hMenu, IDM_SHOW_SHORTCUTS, _T("Keyboard shortcuts..."), false, true);
				break;
			case MBAR_CONVERT_FOLDER:
				::AppendMenu(hMenu, MF_POPUP | MF_STRING | ((m_pFileList != NULL && m_pFileList->Size() > 0) ? 0 : MF_GRAYED),
					(UINT_PTR)Converter::CreatePresetMenu(IDM_FIRST_FOLDER_CONVERT_CMD), CNLS::GetString(_T("Convert all images of this folder")));
				break;
			case MBAR_SIMILAR:
				AppendMenuString(m_pKeyMap, hMenu, IDM_FIND_SIMILAR, _T("Find similar photos..."), false, m_pFileList != NULL && m_pFileList->Size() > 1);
				break;
			case MBAR_FILMSTRIP:
				AppendMenuString(m_pKeyMap, hMenu, IDM_TOGGLE_FILMSTRIP, _T("Thumbnail strip"), m_pChrome->GetShowFilmstrip(), m_pChrome->GetShowStatusBar());
				break;
			case MBAR_EXPORT:
				AppendMenuString(m_pKeyMap, hMenu, IDM_EXPORT, _T("Export..."), false, m_pCurrentImage != NULL);
				break;
			case MBAR_RATING:
				::AppendMenu(hMenu, MF_POPUP | MF_STRING, (UINT_PTR)CreateRatingMenu(), CNLS::GetString(_T("Star rating")));
				break;
			case MBAR_UNDO:
				AppendMenuString(m_pKeyMap, hMenu, IDM_UNDO, _T("Undo"), false, CanUndo());
				AppendMenuString(m_pKeyMap, hMenu, IDM_REDO, _T("Redo"), false, CanRedo());
				break;
			case MBAR_SCREENSHOT:
				AppendMenuString(m_pKeyMap, hMenu, IDM_SCREENSHOT, _T("Take screenshot"), false, true);
				AppendMenuString(m_pKeyMap, hMenu, IDM_SCREENSHOT_DELAY_3, _T("Take screenshot (3 s delay)"), false, true);
				AppendMenuString(m_pKeyMap, hMenu, IDM_SCREENSHOT_DELAY_5, _T("Take screenshot (5 s delay)"), false, true);
				AppendMenuString(m_pKeyMap, hMenu, IDM_SCREENSHOT_TEXT, _T("Copy text from screen"), false, true);
				AppendMenuString(m_pKeyMap, hMenu, IDM_SCREENSHOT_TRAY, _T("Screenshot tool in the notification area"), false, true);
				AppendMenuString(m_pKeyMap, hMenu, IDM_STUDIO_EDIT, _T("Edit in Studio..."), false, m_pCurrentImage != NULL);
				AppendMenuString(m_pKeyMap, hMenu, IDM_STUDIO_COLLAGE, _T("New free collage..."), false, true);
				break;
			case MBAR_START:
				AppendMenuString(m_pKeyMap, hMenu, IDM_START_SCREEN, _T("Start screen"), IsStartScreenActive(), m_pChrome->IsEnabled());
				break;
			case MBAR_PIN:
				AppendMenuString(m_pKeyMap, hMenu, IDM_PIN_TO_START, _T("Pin to start screen"),
					bHasFileImage && m_pFileList->Current() != NULL && CStartScreen::IsPinned(m_pFileList->Current()), bHasFileImage);
				break;
			case MBAR_METADATA:
				AppendMenuString(m_pKeyMap, hMenu, IDM_SHOW_METADATA, _T("Metadata..."), false, bHasFileImage);
				break;
			case MBAR_COPY_FILE:
				AppendMenuString(m_pKeyMap, hMenu, IDM_COPY_FILE, _T("Copy file"), false, bHasFileImage);
				break;
			case MBAR_COPY_TO_FOLDER:
				AppendMenuString(m_pKeyMap, hMenu, IDM_COPY_TO_FOLDER, _T("Copy to folder..."), false, bHasFileImage);
				break;
			case MBAR_MOVE_TO_FOLDER:
				AppendMenuString(m_pKeyMap, hMenu, IDM_MOVE_TO_FOLDER, _T("Move to folder..."), false, bHasFileImage);
				break;
			case MBAR_COPY_NAME:
				AppendMenuString(m_pKeyMap, hMenu, IDM_COPY_FILE_NAME, _T("Copy file name"), false, bHasFileImage);
				break;
			case MBAR_DUPLICATE:
				AppendMenuString(m_pKeyMap, hMenu, IDM_DUPLICATE_FILE, _T("Duplicate file"), false, bHasFileImage);
				break;
			case MBAR_DATA_URI:
				AppendMenuString(m_pKeyMap, hMenu, IDM_COPY_BASE64, _T("Copy as data URI (base64)"), false, bHasFileImage);
				break;
			case MBAR_TAGS:
				AppendMenuString(m_pKeyMap, hMenu, IDM_EDIT_TAGS, _T("Edit tags..."), false, bHasFileImage);
				break;
			case MBAR_MAP:
				AppendMenuString(m_pKeyMap, hMenu, IDM_SHOW_ON_MAP, _T("Copy location (GPS)"), false, bHasFileImage);
				break;
			case MBAR_GOTO:
				AppendMenuString(m_pKeyMap, hMenu, IDM_GOTO_IMAGE, _T("Go to image number..."), false, m_pFileList != NULL && m_pFileList->Size() > 1);
				break;
			case MBAR_TAG_FILTER:
				AppendMenuString(m_pKeyMap, hMenu, IDM_FILTER_BY_TAG, _T("Filter by tag..."), !CString(CFileList::GetTagFilter()).IsEmpty(), m_pFileList != NULL && m_pFileList->Size() > 0);
				break;
			case MBAR_GRID:
				AppendMenuString(m_pKeyMap, hMenu, IDM_FOLDER_GRID, _T("Thumbnails of the folder"), IsFolderGridActive(), m_pFileList != NULL && m_pFileList->Size() > 0);
				break;
			case MBAR_TIMELINE:
				AppendMenuString(m_pKeyMap, hMenu, IDM_TIMELINE, _T("Timeline (by date taken)"), false, m_pFileList != NULL && m_pFileList->Size() > 0);
				break;
			case MBAR_SEARCH:
				AppendMenuString(m_pKeyMap, hMenu, IDM_SEARCH_PHOTOS, _T("Search photos..."), false, true);
				break;
			case MBAR_PICK_COLOR:
				AppendMenuString(m_pKeyMap, hMenu, IDM_PICK_COLOR, _T("Pick color"), m_bPickColor, m_pCurrentImage != NULL);
				break;
			case MBAR_PROPERTIES:
				AppendMenuString(m_pKeyMap, hMenu, IDM_FILE_PROPERTIES, _T("File properties..."), false, bHasFileImage);
				break;
			case MBAR_NEW_WINDOW:
				AppendMenuString(m_pKeyMap, hMenu, IDM_OPEN_IN_NEW_WINDOW, _T("Open in new window"), false, bHasFileImage);
				break;
			case MBAR_OPEN_WITH_OTHER:
				AppendMenuString(m_pKeyMap, hMenu, IDM_OPEN_WITH_OTHER_APP, _T("Open with another app..."), false, bHasFileImage);
				break;
			case MBAR_UPDATES:
				break;
			case MBAR_SHARE:
				AppendMenuString(m_pKeyMap, hMenu, IDM_SHARE, _T("Share..."), false, bHasFileImage);
				break;
			case MBAR_OCR:
				AppendMenuString(m_pKeyMap, hMenu, IDM_OCR_COPY_TEXT, _T("Copy text from image"), false, m_pCurrentImage != NULL);
				break;
			case MBAR_SETTINGS:
				AppendMenuString(m_pKeyMap, hMenu, IDM_SETTINGS, _T("Settings..."), false, true);
				break;
			case MBAR_RESIZE:
				AppendMenuString(m_pKeyMap, hMenu, IDM_CHANGESIZE, _T("Resize image..."), false, m_pCurrentImage != NULL);
				break;
			case MBAR_UNSHARP:
				AppendMenuString(m_pKeyMap, hMenu, IDM_UNSHARP_MASK, _T("Unsharp mask..."), false, m_pCurrentImage != NULL);
				break;
			case MBAR_COLLAPSE:
				AppendMenuString(m_pKeyMap, hMenu, IDM_TOGGLE_SIDEPANEL_COLLAPSED, _T("Collapse the side panel"),
					m_pChrome->GetShowSidePanel() && m_pChrome->GetSidePanelCollapsed(), m_pChrome->GetShowSidePanel());
				break;
			case MBAR_EXPLORER_MENU:
				AppendMenuString(m_pKeyMap, hMenu, IDM_EXPLORER_CONVERT_MENU, _T("'Convert to' in the Explorer context menu"), Converter::IsExplorerMenuRegistered(), true);
				break;
			case MBAR_FIRST_IMAGE:
				AppendMenuString(m_pKeyMap, hMenu, IDM_FIRST, _T("First image"), false, m_pCurrentImage != NULL);
				break;
			case MBAR_LAST_IMAGE:
				AppendMenuString(m_pKeyMap, hMenu, IDM_LAST, _T("Last image"), false, m_pCurrentImage != NULL);
				break;
			case MBAR_HELP:
				::AppendMenu(hMenu, MF_STRING, IDM_HELP, CString(CNLS::GetString(_T("Help and keyboard shortcuts"))) + _T("\tF1"));
				break;
			default:
				if (nEntry & 0x40000000) {
					int nPos = FindSubMenuPos(hContextMenu, nEntry & ~0x40000000);
					if (nPos >= 0) AppendMenuItemCopy(hContextMenu, nPos, hMenu);
				} else {
					int nPos = FindMenuCommandPos(hContextMenu, nEntry);
					if (nPos >= 0) AppendMenuItemCopy(hContextMenu, nPos, hMenu);
				}
				break;
		}
	}
	::DestroyMenu(hContextMenuRoot);
	RemoveSurplusSeparators(hMenu);
	return hMenu;
}

void CMainDlg::ShowConvertMenuAndExecute() {
	if (m_pCurrentImage == NULL || m_pCurrentImage->IsClipboardImage() || m_bMovieMode) {
		return;
	}
	MouseOn();
	int nCommand = m_pChrome->TrackConvertMenu();
	if (nCommand != 0) {
		ExecuteCommand(nCommand);
	}
}

namespace {
	struct CConversionJob {
		HWND TargetWindow;
		CString SourceFile;
		int PresetIndex;
		volatile LONG* RunningConversions;
	};

	unsigned __stdcall ConversionThread(void* pArgument) {
		CConversionJob* pJob = (CConversionJob*)pArgument;
		::CoInitialize(NULL);
		CString sOutputFile, sError;
		bool bSuccess = Converter::ConvertFile(pJob->SourceFile, Converter::GetPresets()[pJob->PresetIndex], sOutputFile, sError);
		CString* pResult = new CString(bSuccess ? sOutputFile : (pJob->SourceFile + _T("\n") + sError));
		::InterlockedDecrement(pJob->RunningConversions);
		if (!::PostMessage(pJob->TargetWindow, WM_CONVERSION_FINISHED, bSuccess ? 1 : 0, (LPARAM)pResult)) {
			delete pResult;
		}
		::CoUninitialize();
		delete pJob;
		return 0;
	}
}

void CMainDlg::StartConversion(int nPresetIndex) {
	int nCount = (int)Converter::GetPresets().size();
	if (nPresetIndex < 0 || nPresetIndex >= nCount || m_pCurrentImage == NULL || m_pCurrentImage->IsClipboardImage()) {
		return;
	}
	LPCTSTR sCurrentFile = CurrentFileName(false);
	if (sCurrentFile == NULL) {
		return;
	}
	CConversionJob* pJob = new CConversionJob();
	pJob->TargetWindow = m_hWnd;
	pJob->SourceFile = sCurrentFile;
	pJob->PresetIndex = nPresetIndex;
	pJob->RunningConversions = &m_nRunningConversions;
	::InterlockedIncrement(&m_nRunningConversions);
	m_pChrome->ShowMessage(CString(CNLS::GetString(_T("Converting..."))) + _T(" ") + CurrentFileName(true));
	HANDLE hThread = (HANDLE)_beginthreadex(NULL, 0, &ConversionThread, pJob, 0, NULL);
	if (hThread == NULL) {
		::InterlockedDecrement(&m_nRunningConversions);
		delete pJob;
		return;
	}
	::CloseHandle(hThread);
}

LRESULT CMainDlg::OnConversionFinished(UINT /*uMsg*/, WPARAM wParam, LPARAM lParam, BOOL& /*bHandled*/) {
	CString* pResult = (CString*)lParam;
	if (pResult == NULL) {
		return 0;
	}
	if (wParam == 1) {
		LPCTSTR sFileTitle = _tcsrchr(*pResult, _T('\\'));
		m_pChrome->ShowMessage(CString(CNLS::GetString(_T("Converted:"))) + _T(" ") + ((sFileTitle != NULL) ? sFileTitle + 1 : (LPCTSTR)*pResult));
		if (!IsStatusBarShown()) {
			::MessageBeep(MB_OK);
		}
	} else {
		::MessageBox(m_hWnd, CString(CNLS::GetString(_T("The following files could not be converted:"))) + _T("\n\n") + *pResult,
			_T(APP_TITLE), MB_OK | MB_ICONWARNING);
	}
	delete pResult;
	return 0;
}

int CMainDlg::GetLoadErrorAfterOpenFile() {
	if (m_pCurrentImage == NULL) {
		if (CurrentFileName(false) == NULL) {
			if (m_pFileList->IsSlideShowList()) {
				return HelpersGUI::FileLoad_SlideShowListInvalid;
			}
			return HelpersGUI::FileLoad_NoFilesInDirectory;
		}
		return HelpersGUI::FileLoad_LoadError;
	}
	return HelpersGUI::FileLoad_Ok;
}

void CMainDlg::PrefetchDIB(const CRect& clientRect) {
	if (m_pCurrentImage == NULL) return;

	CSize newSize = Helpers::GetVirtualImageSize(m_pCurrentImage->OrigSize(), clientRect.Size(), GetAutoZoomMode(), m_dZoom);
	CSize clippedSize(min(clientRect.Width(), newSize.cx), min(clientRect.Height(), newSize.cy));
	CPoint offsetsInImage = m_pCurrentImage->ConvertOffset(newSize, clippedSize, Helpers::LimitOffsets(m_offsets, clientRect.Size(), newSize));
	m_pCurrentImage->GetDIB(newSize, clippedSize, offsetsInImage, *m_pImageProcParams, CreateDefaultProcessingFlags());
}

double CMainDlg::GetZoomMultiplier(CJPEGImage* pImage, const CRect& clientRect) {
	double dZoomToFit;
	CSize fittedSize = Helpers::GetImageRect(pImage->OrigWidth(), pImage->OrigHeight(), 
		clientRect.Width(), clientRect.Height(), true, false, false, dZoomToFit);
	// Zoom multiplier (zoom step) should be around 1.1 but reach the value 1.0 after an integral number
	// of zooming steps
	int n = Helpers::RoundToInt(log(1/dZoomToFit)/log(1.1));
	return (n == 0) ? 1.1 : exp(log(1/dZoomToFit)/n);
}

EProcessingFlags CMainDlg::CreateDefaultProcessingFlags(bool bKeepParams) {
	return CreateProcessingFlags(m_bHQResampling, m_bAutoContrast, m_bAutoContrastSection, m_bLDC, bKeepParams, m_bLandscapeMode);
}

bool CMainDlg::HandleMouseButtonByKeymap(int nMouseButtonCode, bool bExecuteCommand) {
	if (m_pPanelMgr->IsModalPanelShown()) {
		return false;
	}
	bool bAlt = (::GetKeyState(VK_MENU) & 0x8000) != 0;
	bool bCtrl = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
	bool bShift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
	int nCommand = m_pKeyMap->GetCommandIdForKey(nMouseButtonCode, bAlt, bCtrl, bShift);
	if (nCommand > 0) {
		if (bExecuteCommand) {
			ExecuteCommand(nCommand);
		}
		return true;
	}
	return false;
}

bool CMainDlg::UseSlideShowTransitionEffect() {
	return m_bFullScreenMode && m_nCurrentTimeout >= 1000 && m_eTransitionEffect != Helpers::TE_None;
}

void CMainDlg::AnimateTransition() {

	int nFrameTimeMs = (m_eTransitionEffect >= Helpers::TE_RollLR || m_eTransitionEffect <= Helpers::TE_ScrollBT) ? 10 : 20;

	// paint to memory DC
	int nW = m_clientRect.Width(), nH = m_clientRect.Height();
	CDC paintDC(::GetDC(m_hWnd));
	CDC memDC;
	memDC.CreateCompatibleDC(paintDC);
	CBitmap memDCBitmap;
	memDCBitmap.CreateCompatibleBitmap(paintDC, nW, nH);
	memDC.SelectBitmap(memDCBitmap);
	PaintToDC(memDC);

	int nSteps = max(1, (m_nTransitionTime + 20) / nFrameTimeMs);

	BLENDFUNCTION blendFunc{ 0 };
	blendFunc.BlendOp = AC_SRC_OVER;
	blendFunc.AlphaFormat = 0;
	float fAlphaStep = 255.0f / nSteps;

	DWORD lastTime = ::GetTickCount();
	for (int i = 0; i <= nSteps; i++) {
		switch (m_eTransitionEffect)
		{
		case Helpers::TE_Blend:
			{
				if (i == nSteps) {
					paintDC.BitBlt(0, 0, nW, nH, memDC, 0, 0, SRCCOPY);
				} else {
					float fFactor = (float)i / nSteps ;
					blendFunc.SourceConstantAlpha = min(255, (int)((fFactor * fFactor * i + 1) * fAlphaStep + 0.5f));
					paintDC.AlphaBlend(0, 0, nW, nH, memDC, 0, 0, nW, nH, blendFunc);
				}
				break;
			}
		case Helpers::TE_SlideLR:
		case Helpers::TE_SlideRL:
		case Helpers::TE_SlideBT:
		case Helpers::TE_SlideTB:
			{
				float fFactor = (float)(i + 1) / (nSteps + 1);
				int nFracHeight = (int)(nH * fFactor + 0.5f);
				int nFracWidth = (int)(nW * fFactor + 0.5f);
				int nStartX = (m_eTransitionEffect == Helpers::TE_SlideLR) ? nFracWidth - nW : (m_eTransitionEffect == Helpers::TE_SlideRL) ? nW - nFracWidth : 0;
				int nStartY = (m_eTransitionEffect == Helpers::TE_SlideTB) ? nFracHeight - nH : (m_eTransitionEffect == Helpers::TE_SlideBT) ? nH - nFracHeight : 0;
				paintDC.BitBlt(nStartX, nStartY, nW, nH, memDC, 0, 0, SRCCOPY);
				break;
			}
		case Helpers::TE_RollLR:
		case Helpers::TE_RollRL:
		case Helpers::TE_RollBT:
		case Helpers::TE_RollTB:
			{
				float fFactor = (float)(i + 1) / (nSteps + 1);
				int nFracHeight = (int)(nH * fFactor + 0.5f);
				int nClipH = (m_eTransitionEffect == Helpers::TE_RollLR || m_eTransitionEffect == Helpers::TE_RollRL) ? nH : 1 + nH / (nSteps + 1);
				int nFracWidth = (int)(nW * fFactor + 0.5f);
				int nClipW = (m_eTransitionEffect == Helpers::TE_RollTB || m_eTransitionEffect == Helpers::TE_RollBT) ? nW : 1 + nW / (nSteps + 1);
				int nClipX = (m_eTransitionEffect == Helpers::TE_RollLR) ? nFracWidth - nClipW : (m_eTransitionEffect == Helpers::TE_RollRL) ? nW - nFracWidth : 0;
				int nClipY = (m_eTransitionEffect == Helpers::TE_RollTB) ? nFracHeight - nClipH : (m_eTransitionEffect == Helpers::TE_RollBT) ? nH - nFracHeight : 0;
				CRgn region;
				region.CreateRectRgn(nClipX, nClipY, nClipX + nClipW, nClipY + nClipH);
				paintDC.SelectClipRgn(region);
				paintDC.BitBlt(0, 0, nW, nH, memDC, 0, 0, SRCCOPY);
				break;
			}
		case Helpers::TE_ScrollLR:
		case Helpers::TE_ScrollRL:
		case Helpers::TE_ScrollBT:
		case Helpers::TE_ScrollTB:
			{
				float fFactorLast = (float)i / (nSteps + 1);
				float fFactor = (float)(i + 1) / (nSteps + 1);
				int nScrollW, nScrollH;
				int nStartX, nStartY;
				int nStartClipX, nStartClipY, nEndClipX, nEndClipY;
				if (m_eTransitionEffect == Helpers::TE_ScrollLR) {
					nScrollW = (int)(nW * fFactor + 0.5f) - (int)(nW * fFactorLast + 0.5f);
					nScrollH = 0;
					nStartX = (int)(nW * fFactor + 0.5f) - nW;
					nStartY = 0;
					nStartClipX = nStartClipY = 0;
					nEndClipX = nScrollW; nEndClipY = nH;
				} else if (m_eTransitionEffect == Helpers::TE_ScrollRL) {
					nScrollW = - ((int)(nW * fFactor + 0.5f) - (int)(nW * fFactorLast + 0.5f));
					nScrollH = 0;
					nStartX = nW - (int)(nW * fFactor + 0.5f);
					nStartY = 0;
					nStartClipX = nW + nScrollW;
					nStartClipY = 0;
					nEndClipX = nW; nEndClipY = nH;
				} else if (m_eTransitionEffect == Helpers::TE_ScrollTB) {
					nScrollW = 0;
					nScrollH = (int)(nH * fFactor + 0.5f) - (int)(nH * fFactorLast + 0.5f);
					nStartX = 0;
					nStartY = (int)(nH * fFactor + 0.5f) - nH;
					nStartClipX = 0; nStartClipY = 0;
					nEndClipX = nW; nEndClipY = nScrollH;
				} else {
					nScrollW = 0;
					nScrollH = -((int)(nH * fFactor + 0.5f) - (int)(nH * fFactorLast + 0.5f));
					nStartX = 0;
					nStartY = nH - (int)(nH * fFactor + 0.5f);
					nStartClipX = 0; nStartClipY = nH + nScrollH;
					nEndClipX = nW; nEndClipY = nH;
				}

				paintDC.SelectClipRgn(NULL);
				paintDC.BitBlt(nScrollW, nScrollH, nW, nH, paintDC, 0, 0, SRCCOPY);
				
				CRgn region;
				region.CreateRectRgn(nStartClipX, nStartClipY, nEndClipX, nEndClipY);
				paintDC.SelectClipRgn(region);

				paintDC.BitBlt(nStartX, nStartY, nW, nH, memDC, 0, 0, SRCCOPY);
				break;
			}
		}
		DWORD time = ::GetTickCount();
		if (time - lastTime < nFrameTimeMs) {
			::Sleep(nFrameTimeMs - (time - lastTime));
		}
		lastTime = time;
		
		// terminate if a key is pressed or context menu shall be shown
		MSG msg;
		if (::PeekMessage(&msg, m_hWnd, WM_KEYFIRST, WM_KEYLAST, PM_NOREMOVE)) break;
		if (::PeekMessage(&msg, m_hWnd, WM_CONTEXTMENU, WM_CONTEXTMENU, PM_NOREMOVE)) break;
	}
}

void CMainDlg::CleanupAndTerminate() {
	// the image viewed last is the first on the start screen
	if (CSettingsProvider::This().ShowStartScreen() && m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage() && m_pFileList != NULL && m_pFileList->Current() != NULL) {
		CStartScreen::AddRecent(m_pFileList->Current());
	}
	StopMovieMode();
	StopAnimation();
	delete m_pJPEGProvider; // delete this early to properly shut down the loading threads
	m_pJPEGProvider = NULL;
	::RemoveProp(m_hWnd, MAIN_WINDOW_PROP);
	EndDialog(0);
}
	
void CMainDlg::StartAnimation() {
	if (m_bIsAnimationPlaying) {
		return;
	}
	m_eProcFlagsBeforeMovie = CreateDefaultProcessingFlags(m_bKeepParams);
	m_bKeepParametersBeforeAnimation = IsKeepParams();
	if (!m_bKeepParametersBeforeAnimation) {
		ExecuteCommand(IDM_KEEP_PARAMETERS);
	}
	m_bAutoContrastSection = false;
	m_bAutoContrast = false;
	m_bLDC = false;
	m_bLandscapeMode = false;
	m_bIsAnimationPlaying = true;
	int nScaledDelay = max(10, (int)(m_pCurrentImage->FrameTimeMs() / max(0.25, m_dAnimationSpeed)));
	::SetTimer(this->m_hWnd, ANIMATION_TIMER_EVENT_ID, nScaledDelay, NULL);
	m_pNavPanelCtl->EndNavPanelAnimation();
	m_nLastSlideShowImageTickCount = ::GetTickCount();
	m_nLastAnimationOffset = 0;
	m_nExpectedNextAnimationTickCount = ::GetTickCount() + nScaledDelay;
}

void CMainDlg::AdjustAnimationFrameTime() {
	// restart timer with new frame time
	::KillTimer(this->m_hWnd, ANIMATION_TIMER_EVENT_ID);
	int nTargetMs = max(10, (int)(m_pCurrentImage->FrameTimeMs() / max(0.25, m_dAnimationSpeed)));
	m_nLastAnimationOffset += ::GetTickCount() - m_nExpectedNextAnimationTickCount;
	m_nLastAnimationOffset = min(m_nLastAnimationOffset, max(100, nTargetMs)); // prevent offset from getting too big
	int nNewFrameTime = max(10, nTargetMs - max(0, m_nLastAnimationOffset));
	m_nExpectedNextAnimationTickCount = ::GetTickCount() + nTargetMs;
	::SetTimer(this->m_hWnd, ANIMATION_TIMER_EVENT_ID, nNewFrameTime, NULL);
}

void CMainDlg::StopAnimation() {
	if (!m_bIsAnimationPlaying) {
		return;
	}
	if (IsKeepParams() != m_bKeepParametersBeforeAnimation) {
		ExecuteCommand(IDM_KEEP_PARAMETERS);
	}
	if (GetProcessingFlag(m_eProcFlagsBeforeMovie, PFLAG_AutoContrast)) {
		m_bAutoContrast = true;
	}
	if (GetProcessingFlag(m_eProcFlagsBeforeMovie, PFLAG_LDC)) {
		m_bLDC = true;
	}
	if (GetProcessingFlag(m_eProcFlagsBeforeMovie, PFLAG_LandscapeMode)) {
		m_bLandscapeMode = true;
	}
	::KillTimer(this->m_hWnd, ANIMATION_TIMER_EVENT_ID);
	m_bIsAnimationPlaying = false;
}

void CMainDlg::SaveCurrentAnimationFrame() {
	if (m_pCurrentImage == NULL || !m_pCurrentImage->IsAnimation()) return;
	bool bWasPlaying = m_bIsAnimationPlaying;
	StopAnimation();
	MouseOn();
	LPCTSTR sCurrent = (m_pFileList != NULL) ? m_pFileList->Current() : NULL;
	CString sBase = (sCurrent != NULL && !m_pCurrentImage->IsClipboardImage()) ? CString(sCurrent) : CString(_T("frame"));
	int nDot = sBase.ReverseFind(_T('.'));
	if (nDot > sBase.ReverseFind(_T('\\'))) sBase = sBase.Left(nDot);
	CString sProposal;
	sProposal.Format(_T("%s_frame%d.png"), (LPCTSTR)sBase, m_pCurrentImage->FrameIndex() + 1);
	CString sFileName;
	int nFilterIndex = 1;
	if (HelpersGUI::ShowFileDialog(m_hWnd, true, _T("PNG (*.png)|*.png|"), _T("png"), sProposal, NULL, nFilterIndex, sFileName)) {
		CImageProcessingParams neutralParams(0.0, 1.0, 1.0, 0.0, 0.0, 0.5, 0.5, 0.25, 0.5, 0.0, 0.0, 0.0);
		bool bOK = CSaveImage::SaveImageAs(sFileName, IF_PNG, m_pCurrentImage, neutralParams, PFLAG_HighQualityResampling, m_pCurrentImage->OrigSize(), false, false);
		m_pChrome->ShowMessage(CNLS::GetString(bOK ? _T("The frame was saved.") : _T("Error writing file to disk!")));
		if (bOK && m_pFileList != NULL) m_pFileList->Reload();
	}
	if (bWasPlaying) StartAnimation();
	m_pChrome->Paint();
}

void CMainDlg::ToggleAlwaysOnTop() {
	// toggle the member variable and call the SetWindowPos to set
	m_bAlwaysOnTop = !m_bAlwaysOnTop;

	// SetWindowPos - https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwindowpos
	this->SetWindowPos(
		m_bAlwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST,
		0, 0, 0, 0,
		SWP_NOMOVE | SWP_NOSIZE  // causes SetWindowPos to ignore the parameters for top/left/width/height
	);

}

///////////////////////////////////////////////////////////////////////////////////
// Image editing from the side panel, before/after comparison
///////////////////////////////////////////////////////////////////////////////////

void CMainDlg::OnImageProcessingChanged() {
	m_bProcFlagsTouched = true;
	Invalidate(FALSE);
}

CImageProcessingParams CMainDlg::GetDefaultImageProcessingParams() {
	return _SetLandscapeModeParams(m_bLandscapeMode, GetDefaultProcessingParams());
}

void CMainDlg::ResetImageProcessing() {
	if (m_pCurrentImage == NULL) {
		return;
	}
	*m_pImageProcParams = _SetLandscapeModeParams(m_bLandscapeMode, GetDefaultProcessingParams());
	bool bHQResampling, bLandscapeMode;
	InitFromProcessingFlags(GetDefaultProcessingFlags(m_bLandscapeMode), bHQResampling, m_bAutoContrast, m_bAutoContrastSection, m_bLDC, bLandscapeMode);
	m_pChrome->ShowMessage(CNLS::GetString(_T("All values were reset to the defaults.")));
	Invalidate(FALSE);
}

void CMainDlg::SetCompareMode(bool bCompare) {
	m_bCompareMode = bCompare && m_pCurrentImage != NULL;
	m_bDraggingCompareSplit = false;
	if (!m_bCompareMode) {
		std::vector<uint8>().swap(m_compareBuffer);
	}
	Invalidate(FALSE);
	m_pChrome->Paint();
}

void* CMainDlg::ComposeCompareDIB(void* pProcessedDIB, CSize clippedSize) {
	// The unedited image is the resampled DIB before the color, contrast and LDC corrections of the same GetDIB() call.
	// A second GetDIB() call with other parameters is not used, it would invalidate the cached DIBs of the image.
	void* pBeforeDIB = m_pCurrentImage->DIBPixels();
	size_t nBytes = (size_t)clippedSize.cx * clippedSize.cy * 4;
	if (pBeforeDIB == NULL || nBytes == 0 || m_pCurrentImage->DIBWidth() != clippedSize.cx || m_pCurrentImage->DIBHeight() != clippedSize.cy) {
		return pProcessedDIB;
	}
	m_compareBuffer.resize(nBytes);
	// left of the split the unedited image, right of it the processed one, the DIB is centered in the client area
	int nDIBLeft = (m_clientRect.Width() - clippedSize.cx) / 2 + m_DIBOffsets.x;
	int nSplit = max(0, min(clippedSize.cx, GetCompareSplitX() - nDIBLeft));
	for (int y = 0; y < clippedSize.cy; y++) {
		size_t nRow = (size_t)y * clippedSize.cx * 4;
		memcpy(&m_compareBuffer[nRow], (uint8*)pBeforeDIB + nRow, nSplit * 4);
		memcpy(&m_compareBuffer[nRow + nSplit * 4], (uint8*)pProcessedDIB + nRow + nSplit * 4, (clippedSize.cx - nSplit) * 4);
	}
	return &m_compareBuffer[0];
}

int CMainDlg::GetCompareSplitX() {
	return (int)(m_dCompareSplit * m_clientRect.Width() + 0.5);
}

bool CMainDlg::IsOnCompareSplit(int nX) {
	return m_pCurrentImage != NULL && abs(nX - GetCompareSplitX()) <= HelpersGUI::ScaleToScreen(8);
}

void CMainDlg::PaintCompareSplit(CDC& dc) {
	int nX = GetCompareSplitX();
	int nLine = max(1, HelpersGUI::ScaleToScreen(2));
	dc.FillSolidRect(nX - nLine / 2, m_clientRect.top, nLine, m_clientRect.Height(), RGB(255, 255, 255));

	// round handle with arrows in the middle
	int nRadius = HelpersGUI::ScaleToScreen(16);
	int nY = m_clientRect.top + m_clientRect.Height() / 2;
	CBrush brush;
	brush.CreateSolidBrush(RGB(255, 255, 255));
	CPen pen;
	pen.CreatePen(PS_SOLID, 1, RGB(60, 60, 60));
	HBRUSH hOldBrush = dc.SelectBrush(brush);
	HPEN hOldPen = dc.SelectPen(pen);
	dc.Ellipse(nX - nRadius, nY - nRadius, nX + nRadius, nY + nRadius);
	CBrush arrowBrush;
	arrowBrush.CreateSolidBrush(RGB(40, 40, 40));
	dc.SelectBrush(arrowBrush);
	dc.SelectPen((HPEN)::GetStockObject(NULL_PEN));
	int nA = HelpersGUI::ScaleToScreen(5), nGap = HelpersGUI::ScaleToScreen(3);
	POINT left[3] = { { nX - nGap - nA, nY }, { nX - nGap, nY - nA }, { nX - nGap, nY + nA } };
	POINT right[3] = { { nX + nGap + nA, nY }, { nX + nGap, nY - nA }, { nX + nGap, nY + nA } };
	dc.Polygon(left, 3);
	dc.Polygon(right, 3);
	dc.SelectPen(hOldPen);
	dc.SelectBrush(hOldBrush);

	// labels at the top
	HelpersGUI::SelectDefaultFileNameFont(dc);
	dc.SetBkMode(TRANSPARENT);
	dc.SetTextColor(RGB(255, 255, 255));
	int nMargin = HelpersGUI::ScaleToScreen(10);
	int nTop = m_clientRect.top + HelpersGUI::ScaleToScreen(8);
	int nHeight = HelpersGUI::ScaleToScreen(30);
	HelpersGUI::DrawTextBordered(dc, CNLS::GetString(_T("Before")), CRect(m_clientRect.left, nTop, nX - nMargin, nTop + nHeight), DT_RIGHT);
	HelpersGUI::DrawTextBordered(dc, CNLS::GetString(_T("After")), CRect(nX + nMargin, nTop, m_clientRect.right, nTop + nHeight), DT_LEFT);
}

///////////////////////////////////////////////////////////////////////////////////
// Drawing on the image
///////////////////////////////////////////////////////////////////////////////////

bool CMainDlg::IsDrawMode() {
	return m_pCurrentImage != NULL && m_pChrome->IsDrawTabShown() && m_pAnnotations->GetTool() != CAnnotations::TOOL_NONE &&
		!m_pCropCtl->IsCropping() && !m_pPanelMgr->IsModalPanelShown();
}

void CMainDlg::PaintAnnotations(CDC& dc) {
	// the image is shown scaled and moved, the mapping is derived from two converted points
	float fX0 = 0.0f, fY0 = 0.0f, fX1 = 1000.0f, fY1 = 1000.0f;
	if (!ImageToScreen(fX0, fY0) || !ImageToScreen(fX1, fY1)) {
		return;
	}
	Gdiplus::Graphics graphics(dc.m_hDC);
	graphics.SetClip(Gdiplus::Rect(m_clientRect.left, m_clientRect.top, m_clientRect.Width(), m_clientRect.Height()));
	graphics.TranslateTransform(fX0, fY0);
	graphics.ScaleTransform((fX1 - fX0) / 1000.0f, (fY1 - fY0) / 1000.0f);
	m_pAnnotations->SetViewScale((fX1 - fX0) / 1000.0f);
	m_pAnnotations->Render(graphics);
}

void CMainDlg::ApplyAnnotations() {
	if (m_pCurrentImage == NULL || m_pAnnotations->IsEmpty()) {
		return;
	}
	void* pPixels = m_pCurrentImage->GetOriginalPixelsForWriting();
	if (pPixels != NULL && m_pAnnotations->BurnInto(pPixels, m_pCurrentImage->OrigWidth(), m_pCurrentImage->OrigHeight())) {
		m_pAnnotations->Clear();
	}
	m_pImageProcPanelCtl->ShowHideSaveDBButtons();
	Invalidate(FALSE);
	m_pChrome->Paint();
}

///////////////////////////////////////////////////////////////////////////////////
// Star rating (Windows property System.Rating, also shown by Explorer and read by Lightroom)
///////////////////////////////////////////////////////////////////////////////////

// Rating values of the Windows property for 1 to 5 stars
static const UINT RATING_VALUES[6] = { 0, 1, 25, 50, 75, 99 };

// Reads the Explorer star rating of a file, -1 if the file has no property store
static int ReadRatingFromFile(LPCTSTR sFile) {
	int nRating = -1;
	IPropertyStore* pStore = NULL;
	if (SUCCEEDED(::SHGetPropertyStoreFromParsingName(sFile, NULL, GPS_DEFAULT, IID_PPV_ARGS(&pStore)))) {
		PROPVARIANT value;
		::PropVariantInit(&value);
		if (SUCCEEDED(pStore->GetValue(PKEY_Rating, &value))) {
			UINT nValue = (value.vt == VT_UI4) ? value.ulVal : 0;
			nRating = (nValue == 0) ? 0 : (nValue < 13) ? 1 : (nValue < 38) ? 2 : (nValue < 63) ? 3 : (nValue < 88) ? 4 : 5;
		}
		::PropVariantClear(&value);
		pStore->Release();
	}
	return nRating;
}

int CMainDlg::GetRating() {
	LPCTSTR sFile = (m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage()) ? m_pFileList->Current() : NULL;
	if (sFile == NULL) {
		return -1;
	}
	if (m_sRatingFile.CompareNoCase(sFile) == 0) {
		return m_nRating;
	}
	m_nRatingGeneration++; // a background read still running is outdated now
	m_sRatingPendingFile.Empty();
	m_sRatingFile = sFile;
	m_nRating = ReadRatingFromFile(sFile);
	return m_nRating;
}

struct CRatingThreadParams {
	HWND hWnd;
	CMainDlg::CRatingResult* pResult;
};

static DWORD WINAPI RatingThread(LPVOID pParam) {
	CRatingThreadParams* pParams = (CRatingThreadParams*)pParam;
	HRESULT hr = ::CoInitializeEx(NULL, COINIT_MULTITHREADED);
	pParams->pResult->Rating = ReadRatingFromFile(pParams->pResult->File);
	if (SUCCEEDED(hr)) ::CoUninitialize();
	if (!::PostMessage(pParams->hWnd, WM_RATING_READ, 0, (LPARAM)pParams->pResult)) {
		delete pParams->pResult;
	}
	delete pParams;
	return 0;
}

int CMainDlg::GetRatingNoWait() {
	LPCTSTR sFile = (m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage()) ? m_pFileList->Current() : NULL;
	if (sFile == NULL) {
		return -1;
	}
	if (m_sRatingFile.CompareNoCase(sFile) == 0) {
		return m_nRating;
	}
	if (m_sRatingPendingFile.CompareNoCase(sFile) != 0) {
		m_nRatingGeneration++;
		m_sRatingPendingFile = sFile;
		CRatingThreadParams* pParams = new CRatingThreadParams;
		pParams->hWnd = m_hWnd;
		pParams->pResult = new CRatingResult;
		pParams->pResult->File = sFile;
		pParams->pResult->Rating = -1;
		pParams->pResult->Generation = m_nRatingGeneration;
		HANDLE hThread = ::CreateThread(NULL, 0, RatingThread, pParams, 0, NULL);
		if (hThread == NULL) {
			delete pParams->pResult;
			delete pParams;
			m_sRatingPendingFile.Empty();
			return GetRating();
		}
		::CloseHandle(hThread);
	}
	return 0; // empty stars until the rating is known, so the panel layout does not jump
}

LRESULT CMainDlg::OnRatingRead(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& /*bHandled*/) {
	CRatingResult* pResult = (CRatingResult*)lParam;
	if (pResult != NULL) {
		if (pResult->Generation == m_nRatingGeneration && m_sRatingPendingFile.CompareNoCase(pResult->File) == 0) {
			m_sRatingPendingFile.Empty();
			m_sRatingFile = pResult->File;
			m_nRating = pResult->Rating;
			if (m_pChrome != NULL) m_pChrome->Paint();
		}
		delete pResult;
	}
	return 0;
}

void CMainDlg::SetRating(int nStars) {
	LPCTSTR sFile = (m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage()) ? m_pFileList->Current() : NULL;
	if (sFile == NULL || nStars < 0 || nStars > 5) {
		return;
	}
	int nOldRating = GetRating();
	bool bSuccess = false;
	IPropertyStore* pStore = NULL;
	// read before the file is opened for writing (the property store opens it exclusively)
	Metadata::CJpegTrailerGuard trailerGuard(sFile);
	if (SUCCEEDED(::SHGetPropertyStoreFromParsingName(sFile, NULL, GPS_READWRITE, IID_PPV_ARGS(&pStore)))) {
		PROPVARIANT value;
		::PropVariantInit(&value);
		if (nStars == 0) {
			value.vt = VT_EMPTY;
		} else {
			value.vt = VT_UI4;
			value.ulVal = RATING_VALUES[nStars];
		}
		bSuccess = SUCCEEDED(pStore->SetValue(PKEY_Rating, value)) && SUCCEEDED(pStore->Commit());
		pStore->Release();
		// the property handler removes the HDR gain map of phone photos
		if (bSuccess) trailerGuard.Restore();
	}
	if (bSuccess) {
		if (!m_bUndoing && nOldRating >= 0 && nOldRating != nStars) {
			CUndoEntry entry;
			entry.Kind = UNDO_RATING;
			entry.File = sFile;
			entry.Rating = nOldRating;
			PushUndoEntry(entry);
		}
		m_sRatingFile = sFile;
		m_nRating = nStars;
		m_sMetadataFile.Empty();
		m_pFileList->UpdateRating(sFile, nStars);
		CString sMessage;
		if (nStars == 0) {
			sMessage = CNLS::GetString(_T("Rating removed"));
		} else {
			sMessage.Format(CNLS::GetString(_T("Rating: %d stars")), nStars);
		}
		m_pChrome->ShowMessage(sMessage);
	} else {
		m_pChrome->ShowMessage(CNLS::GetString(_T("The rating could not be saved in this file format.")));
	}
	m_pChrome->Paint();
}

///////////////////////////////////////////////////////////////////////////////////
// Remove color tool (transparent background)
///////////////////////////////////////////////////////////////////////////////////

void CMainDlg::ClearTransparency(bool bRestorePixels) {
	if (bRestorePixels && m_pCurrentImage != NULL && !m_transparencyBackup.empty()) {
		uint8* pPixels = (uint8*)m_pCurrentImage->GetOriginalPixelsForWriting();
		size_t nBytes = (size_t)m_pCurrentImage->OrigWidth() * m_pCurrentImage->OrigHeight() * 4;
		if (pPixels != NULL && m_transparencyBackup.size() == nBytes) {
			memcpy(pPixels, &m_transparencyBackup[0], nBytes);
		}
	}
	std::vector<uint8>().swap(m_transparencyMask);
	std::vector<uint8>().swap(m_transparencyBackup);
}

void CMainDlg::RemoveColorAt(float fX, float fY) {
	if (m_pCurrentImage != NULL) PushUndo(true);
	if (m_pCurrentImage == NULL) {
		return;
	}
	int nWidth = m_pCurrentImage->OrigWidth(), nHeight = m_pCurrentImage->OrigHeight();
	int nStartX = (int)fX, nStartY = (int)fY;
	if (nStartX < 0 || nStartY < 0 || nStartX >= nWidth || nStartY >= nHeight) {
		return;
	}
	HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
	uint8* pPixels = (uint8*)m_pCurrentImage->GetOriginalPixelsForWriting();
	if (pPixels == NULL) {
		::SetCursor(hOldCursor);
		return;
	}
	size_t nPixels = (size_t)nWidth * nHeight;
	if (m_transparencyMask.size() != nPixels) {
		m_transparencyMask.assign(nPixels, 255);
		m_transparencyBackup.assign(pPixels, pPixels + nPixels * 4);
	}
	m_bTransparencySaved = false;
	// the width buttons of the drawing tools select the tolerance
	int nTolerance = max(6, min(90, m_pAnnotations->GetWidth() * 5));
	const uint8* pSeed = &m_transparencyBackup[((size_t)nStartY * nWidth + nStartX) * 4];
	int nSeedB = pSeed[0], nSeedG = pSeed[1], nSeedR = pSeed[2];
	// flood fill over the connected pixels of similar color, compared with the original colors
	std::vector<int> stack;
	stack.push_back(nStartY * nWidth + nStartX);
	int nRemoved = 0;
	while (!stack.empty()) {
		int nIndex = stack.back();
		stack.pop_back();
		if (m_transparencyMask[nIndex] == 0) continue;
		const uint8* p = &m_transparencyBackup[(size_t)nIndex * 4];
		if (abs(p[0] - nSeedB) > nTolerance || abs(p[1] - nSeedG) > nTolerance || abs(p[2] - nSeedR) > nTolerance) continue;
		m_transparencyMask[nIndex] = 0;
		nRemoved++;
		int x = nIndex % nWidth, y = nIndex / nWidth;
		// checker board for the transparent pixels
		uint8 nChecker = (((x >> 4) + (y >> 4)) & 1) ? 204 : 255;
		pPixels[(size_t)nIndex * 4] = pPixels[(size_t)nIndex * 4 + 1] = pPixels[(size_t)nIndex * 4 + 2] = nChecker;
		if (x > 0) stack.push_back(nIndex - 1);
		if (x < nWidth - 1) stack.push_back(nIndex + 1);
		if (y > 0) stack.push_back(nIndex - nWidth);
		if (y < nHeight - 1) stack.push_back(nIndex + nWidth);
	}
	::SetCursor(hOldCursor);
	CString sMessage;
	sMessage.Format(CNLS::GetString(_T("%d pixels made transparent. Save them with 'Save as transparent PNG'.")), nRemoved);
	m_pChrome->ShowMessage(sMessage);
	Invalidate(FALSE);
	m_pChrome->Paint();
}

void CMainDlg::ApplyTransparencyMask(const std::vector<uint8>& alpha) {
	if (m_pCurrentImage == NULL) {
		return;
	}
	int nWidth = m_pCurrentImage->OrigWidth(), nHeight = m_pCurrentImage->OrigHeight();
	size_t nPixels = (size_t)nWidth * nHeight;
	if (alpha.size() != nPixels) {
		return;
	}
	uint8* pPixels = (uint8*)m_pCurrentImage->GetOriginalPixelsForWriting();
	if (pPixels == NULL) {
		return;
	}
	if (m_transparencyMask.size() != nPixels) {
		m_transparencyMask.assign(nPixels, 255);
		m_transparencyBackup.assign(pPixels, pPixels + nPixels * 4);
	}
	m_bTransparencySaved = false;
	for (size_t i = 0; i < nPixels; i++) {
		uint8 nAlpha = min(m_transparencyMask[i], alpha[i]);
		m_transparencyMask[i] = nAlpha;
		// shown blended over a checker board
		int x = (int)(i % nWidth), y = (int)(i / nWidth);
		int nChecker = (((x >> 4) + (y >> 4)) & 1) ? 204 : 255;
		for (int c = 0; c < 3; c++) {
			pPixels[i * 4 + c] = (uint8)((m_transparencyBackup[i * 4 + c] * nAlpha + nChecker * (255 - nAlpha)) / 255);
		}
	}
	Invalidate(FALSE);
	m_pChrome->Paint();
}

bool CMainDlg::HasUnsavedChanges() {
	if (m_pCurrentImage == NULL) return false;
	bool bUnsavedTransparency = HasTransparency() && !m_bTransparencySaved;
	bool bChangedPixels = m_pCurrentImage->IsDestructivelyProcessed() && m_pCurrentImage->GetChangeCount() != m_nSavedChangeCount;
	return !m_pAnnotations->IsEmpty() || bUnsavedTransparency || bChangedPixels;
}

bool CMainDlg::ConfirmDiscardEdits() {
	if (!HasUnsavedChanges()) {
		return true;
	}
	MouseOn();
	CString sQuestion;
	sQuestion.Format(CNLS::GetString(_T("Save the changes to %s?")), CurrentFileName(true));
	int nAnswer = HelpersGUI::AskToSave(m_hWnd, sQuestion,
		CNLS::GetString(_T("The image was cropped, resized or drawn on. Without saving, the changes are lost.")));
	if (nAnswer == IDCANCEL) {
		return false;
	}
	if (nAnswer == IDYES) {
		if (HasTransparency() && !m_bTransparencySaved) {
			ExecuteCommandInternal(IDM_SAVE_TRANSPARENT);
			if (!m_bTransparencySaved) return false; // the file dialog was cancelled
		} else if (!SaveImage(true)) {
			return false;
		}
	}
	// asked once, closing after navigating does not ask again
	m_pAnnotations->Clear();
	m_bTransparencySaved = true;
	m_nSavedChangeCount = m_pCurrentImage->GetChangeCount();
	return true;
}

///////////////////////////////////////////////////////////////////////////////////
// Metadata of the file (Windows property system), shown on the info tab
///////////////////////////////////////////////////////////////////////////////////

LPCTSTR CMainDlg::GetMetadataFileName() {
	return (m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage() && m_pFileList != NULL) ? m_pFileList->Current() : NULL;
}

const std::vector<Metadata::CEntry>& CMainDlg::GetMetadata() {
	LPCTSTR sFile = GetMetadataFileName();
	if (sFile == NULL) {
		m_metadata.clear();
		m_sMetadataFile.Empty();
	} else if (m_sMetadataFile.CompareNoCase(sFile) != 0) {
		m_sMetadataFile = sFile;
		HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
		Metadata::Read(sFile, m_metadata);
		::SetCursor(hOldCursor);
	}
	return m_metadata;
}

void CMainDlg::EditMetadata(int nIndex) {
	const std::vector<Metadata::CEntry>& entries = GetMetadata();
	LPCTSTR sFile = GetMetadataFileName();
	if (sFile == NULL || nIndex < 0 || nIndex >= (int)entries.size()) {
		return;
	}
	Metadata::CEntry entry = entries[nIndex]; // copy, the list is read again after writing
	CString sFileName = sFile, sError;
	if (Metadata::Edit(m_hWnd, sFileName, entry, sError)) {
		CUndoEntry undo;
		undo.Kind = UNDO_METADATA;
		undo.File = sFileName;
		undo.Metadata.push_back({ entry.Key, entry.Present ? entry.EditValue : CString() });
		PushUndoEntry(undo);
		m_pChrome->ShowMessage(CNLS::GetString(_T("The metadata was saved in the file.")));
		AfterMetadataChanged();
	} else if (!sError.IsEmpty()) {
		::MessageBox(m_hWnd, sError, entry.Name, MB_OK | MB_ICONWARNING);
	}
}

void CMainDlg::AfterMetadataChanged() {
	if (m_pFileList != NULL) m_pFileList->KeepPosition(CurrentFileName(false));
	m_sMetadataFile.Empty();
	m_sRatingFile.Empty();
	m_sRatingPendingFile.Empty();
	m_nRatingGeneration++;
	// the summary shows what was read when loading, reload if no drawings or removed colors get lost
	if (m_pAnnotations->IsEmpty() && !HasTransparency()) {
		ReloadImage(true);
	}
	m_pChrome->Paint();
}

///////////////////////////////////////////////////////////////////////////////////
// Undo and redo
///////////////////////////////////////////////////////////////////////////////////

static const int MAX_UNDO_ENTRIES = 60;
static const size_t MAX_UNDO_BYTES = (size_t)1536 * 1024 * 1024; // copies of original pixels

// Restores the file deleted last from the given path from the recycle bin (shell verb "undelete")
static bool RestoreFromRecycleBin(LPCTSTR sFileName) {
	CString sTarget(sFileName);
	int nSlash = sTarget.ReverseFind(_T('\\'));
	if (nSlash < 0) return false;
	CString sFolder = sTarget.Left(nSlash), sName = sTarget.Mid(nSlash + 1);
	CString sNameNoExt = sName.Find(_T('.')) > 0 ? sName.Left(sName.ReverseFind(_T('.'))) : sName;
	bool bRestored = false;
	IShellFolder* pDesktop = NULL;
	LPITEMIDLIST pidlBin = NULL;
	IShellFolder2* pBin = NULL;
	IEnumIDList* pEnum = NULL;
	if (FAILED(::SHGetDesktopFolder(&pDesktop))) return false;
	if (SUCCEEDED(::SHGetSpecialFolderLocation(NULL, CSIDL_BITBUCKET, &pidlBin)) &&
		SUCCEEDED(pDesktop->BindToObject(pidlBin, NULL, IID_PPV_ARGS(&pBin))) &&
		SUCCEEDED(pBin->EnumObjects(NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS | SHCONTF_INCLUDEHIDDEN, &pEnum)) && pEnum != NULL) {
		// original location and deletion date of the recycle bin items
		static const SHCOLUMNID columnFrom = { { 0x9B174B33, 0x40FF, 0x11D2, { 0xA2, 0x7E, 0x00, 0xC0, 0x4F, 0xC3, 0x08, 0x71 } }, 2 };
		static const SHCOLUMNID columnDate = { { 0x9B174B33, 0x40FF, 0x11D2, { 0xA2, 0x7E, 0x00, 0xC0, 0x4F, 0xC3, 0x08, 0x71 } }, 3 };
		LPITEMIDLIST pidl = NULL, pidlBest = NULL;
		double dBestDate = -1;
		while (pEnum->Next(1, &pidl, NULL) == S_OK) {
			bool bMatch = false;
			VARIANT from;
			::VariantInit(&from);
			if (SUCCEEDED(pBin->GetDetailsEx(pidl, &columnFrom, &from)) && from.vt == VT_BSTR && sFolder.CompareNoCase(from.bstrVal) == 0) {
				STRRET name;
				TCHAR sItemName[MAX_PATH];
				if (SUCCEEDED(pBin->GetDisplayNameOf(pidl, SHGDN_INFOLDER, &name)) && SUCCEEDED(::StrRetToBuf(&name, pidl, sItemName, MAX_PATH))) {
					bMatch = sName.CompareNoCase(sItemName) == 0 || sNameNoExt.CompareNoCase(sItemName) == 0;
				}
			}
			::VariantClear(&from);
			double dDate = 0;
			if (bMatch) {
				VARIANT date;
				::VariantInit(&date);
				if (SUCCEEDED(pBin->GetDetailsEx(pidl, &columnDate, &date)) && date.vt == VT_DATE) dDate = date.date;
				::VariantClear(&date);
			}
			if (bMatch && dDate >= dBestDate) {
				if (pidlBest != NULL) ::CoTaskMemFree(pidlBest);
				pidlBest = pidl;
				dBestDate = dDate;
			} else {
				::CoTaskMemFree(pidl);
			}
		}
		if (pidlBest != NULL) {
			IContextMenu* pMenu = NULL;
			LPCITEMIDLIST items[1] = { pidlBest };
			if (SUCCEEDED(pBin->GetUIObjectOf(NULL, 1, items, IID_IContextMenu, NULL, (void**)&pMenu))) {
				HMENU hMenu = ::CreatePopupMenu();
				if (SUCCEEDED(pMenu->QueryContextMenu(hMenu, 0, 1, 0x7FFF, CMF_NORMAL))) {
					int nCount = ::GetMenuItemCount(hMenu);
					for (int i = 0; i < nCount && !bRestored; i++) {
						UINT nId = ::GetMenuItemID(hMenu, i);
						if (nId == (UINT)-1 || nId < 1) continue;
						char sVerb[64] = { 0 };
						if (SUCCEEDED(pMenu->GetCommandString(nId - 1, GCS_VERBA, NULL, sVerb, sizeof(sVerb))) && _stricmp(sVerb, "undelete") == 0) {
							CMINVOKECOMMANDINFO info = { sizeof(info) };
							info.lpVerb = MAKEINTRESOURCEA(nId - 1);
							info.nShow = SW_SHOWNORMAL;
							bRestored = SUCCEEDED(pMenu->InvokeCommand(&info));
						}
					}
				}
				::DestroyMenu(hMenu);
				pMenu->Release();
			}
			::CoTaskMemFree(pidlBest);
		}
	}
	if (pEnum != NULL) pEnum->Release();
	if (pBin != NULL) pBin->Release();
	if (pidlBin != NULL) ::CoTaskMemFree(pidlBin);
	pDesktop->Release();
	return bRestored && ::GetFileAttributes(sFileName) != INVALID_FILE_ATTRIBUTES;
}

void CMainDlg::CaptureState(CEditState& state, bool bPixels) {
	state.Params = *m_pImageProcParams;
	state.AutoContrast = m_bAutoContrast;
	state.AutoContrastSection = m_bAutoContrastSection;
	state.LDC = m_bLDC;
	state.LandscapeMode = m_bLandscapeMode;
	state.Rotation = m_nRotation;
	state.UserRotation = m_nUserRotation;
	state.Annotations = std::make_shared<CAnnotations>(*m_pAnnotations);
	state.Pixels.reset();
	state.TransparencyMask.reset();
	state.TransparencyBackup.reset();
	if (bPixels && m_pCurrentImage != NULL) {
		std::shared_ptr<CPixelSnapshot> pSnapshot = std::make_shared<CPixelSnapshot>();
		if (m_pCurrentImage->TakeSnapshot(*pSnapshot)) {
			state.Pixels = pSnapshot;
			state.TransparencyMask = std::make_shared<std::vector<uint8>>(m_transparencyMask);
			state.TransparencyBackup = std::make_shared<std::vector<uint8>>(m_transparencyBackup);
		}
	}
}

bool CMainDlg::IsSameEditState(const CEditState& a, const CEditState& b) {
	return memcmp(&a.Params, &b.Params, sizeof(CImageProcessingParams)) == 0 && a.AutoContrast == b.AutoContrast &&
		a.AutoContrastSection == b.AutoContrastSection && a.LDC == b.LDC && a.LandscapeMode == b.LandscapeMode &&
		a.Rotation == b.Rotation && a.UserRotation == b.UserRotation;
}

void CMainDlg::RestoreState(const CEditState& state) {
	if (m_pCurrentImage == NULL) return;
	CSize oldSize = m_pCurrentImage->OrigSize();
	*m_pImageProcParams = state.Params;
	m_bAutoContrast = state.AutoContrast;
	m_bAutoContrastSection = state.AutoContrastSection;
	m_bLDC = state.LDC;
	m_bLandscapeMode = state.LandscapeMode;
	if (state.Pixels) {
		m_pCurrentImage->RestoreSnapshot(*state.Pixels);
		m_transparencyMask = state.TransparencyMask ? *state.TransparencyMask : std::vector<uint8>();
		m_transparencyBackup = state.TransparencyBackup ? *state.TransparencyBackup : std::vector<uint8>();
	} else if (state.Rotation != m_nRotation) {
		// rotation by 90 degree steps is undone by the inverse rotation
		m_pCurrentImage->Rotate((state.Rotation - m_nRotation + 360) % 360);
	}
	m_nRotation = state.Rotation;
	m_nUserRotation = state.UserRotation;
	if (state.Annotations) {
		*m_pAnnotations = *state.Annotations;
	}
	if (m_pCurrentImage->OrigSize() != oldSize) {
		if (!IsAdjustWindowToImage()) m_dZoom = -1;
		m_bUserZoom = false;
		m_bUserPan = false;
		AdjustWindowToImage(false);
	}
	m_pImageProcPanelCtl->ShowHideSaveDBButtons();
	Invalidate(FALSE);
	m_pChrome->Paint();
}

void CMainDlg::PushUndoEntry(const CUndoEntry& entry) {
	if (m_bUndoing) return;
	m_undoStack.push_back(entry);
	m_redoStack.clear();
	// limits the number of entries and the memory of the pixel copies
	size_t nBytes = 0;
	for (const CUndoEntry& e : m_undoStack) {
		if (e.State.Pixels) nBytes += e.State.Pixels->Pixels.size();
		if (e.State.TransparencyBackup) nBytes += e.State.TransparencyBackup->size() + (e.State.TransparencyMask ? e.State.TransparencyMask->size() : 0);
	}
	while (m_undoStack.size() > 1 && (m_undoStack.size() > MAX_UNDO_ENTRIES || nBytes > MAX_UNDO_BYTES)) {
		const CUndoEntry& oldest = m_undoStack.front();
		if (oldest.State.Pixels) nBytes -= min(nBytes, oldest.State.Pixels->Pixels.size());
		if (oldest.State.TransparencyBackup) nBytes -= min(nBytes, oldest.State.TransparencyBackup->size() + (oldest.State.TransparencyMask ? oldest.State.TransparencyMask->size() : 0));
		m_undoStack.erase(m_undoStack.begin());
	}
}

void CMainDlg::PushUndo(bool bPixels) {
	if (m_bUndoing || m_pCurrentImage == NULL) return;
	CUndoEntry entry;
	entry.Kind = UNDO_EDIT;
	entry.File = CurrentFileName(false);
	CaptureState(entry.State, bPixels);
	PushUndoEntry(entry);
}

void CMainDlg::BeginEdit() {
	if (m_pCurrentImage == NULL) return;
	CaptureState(m_pendingEdit, false);
	m_bEditPending = true;
}

void CMainDlg::EndEdit() {
	if (!m_bEditPending || m_pCurrentImage == NULL) return;
	m_bEditPending = false;
	CEditState now;
	CaptureState(now, false);
	if (!IsSameEditState(m_pendingEdit, now)) {
		CUndoEntry entry;
		entry.Kind = UNDO_EDIT;
		entry.File = CurrentFileName(false);
		entry.State = m_pendingEdit;
		PushUndoEntry(entry);
	}
}

void CMainDlg::Undo() {
	if (m_undoStack.empty()) {
		m_pChrome->ShowMessage(CNLS::GetString(_T("Nothing to undo")));
		return;
	}
	CUndoEntry entry = m_undoStack.back();
	m_undoStack.pop_back();
	m_bUndoing = true;
	CString sMessage = CNLS::GetString(_T("Undone"));
	switch (entry.Kind) {
		case UNDO_EDIT:
			if (m_pCurrentImage != NULL) {
				CUndoEntry redo = entry;
				CaptureState(redo.State, entry.State.Pixels != NULL);
				RestoreState(entry.State);
				m_redoStack.push_back(redo);
			}
			break;
		case UNDO_RATING:
			if (entry.File.CompareNoCase(CurrentFileName(false)) != 0) OpenFile(entry.File, false);
			if (entry.File.CompareNoCase(CurrentFileName(false)) == 0) {
				CUndoEntry redo = entry;
				redo.Rating = GetRating();
				SetRating(entry.Rating);
				m_redoStack.push_back(redo);
			}
			break;
		case UNDO_METADATA:
			if (Metadata::WriteTexts(entry.File, entry.Metadata)) {
				for (const auto& value : entry.Metadata) {
					if (IsEqualPropertyKey(value.first, PKEY_Keywords) && m_pFileList != NULL) m_pFileList->UpdateKeywords(entry.File, value.second);
				}
				if (entry.File.CompareNoCase(CurrentFileName(false)) == 0) AfterMetadataChanged();
				sMessage = CNLS::GetString(_T("The metadata was restored."));
			} else {
				sMessage = CNLS::GetString(_T("The value could not be written to the file."));
			}
			break;
		case UNDO_DELETE:
			if (RestoreFromRecycleBin(entry.File)) {
				m_pFileList->Reload(NULL, false);
				OpenFile(entry.File, false);
				sMessage = CNLS::GetString(_T("The file was restored from the recycle bin."));
			} else {
				sMessage = CNLS::GetString(_T("The file was not found in the recycle bin."));
			}
			break;
		case UNDO_LOSSLESS:
			if (entry.File.CompareNoCase(CurrentFileName(false)) != 0) OpenFile(entry.File, false);
			if (entry.File.CompareNoCase(CurrentFileName(false)) == 0) {
				ExecuteCommand(entry.Command);
			}
			break;
		case UNDO_FILE:
			if (SwapFileData(entry)) {
				sMessage = CNLS::GetString(_T("The metadata was restored."));
			} else {
				sMessage = CNLS::GetString(_T("The value could not be written to the file."));
			}
			break;
		case UNDO_MOVE:
			if (MoveImageFile(entry.Target, entry.File)) {
				m_redoStack.push_back(entry);
				OpenFile(entry.File, false);
				sMessage = CNLS::GetString(_T("The file was moved back."));
			} else {
				sMessage = CNLS::GetString(_T("The file could not be moved back."));
			}
			break;
	}
	m_bUndoing = false;
	m_pChrome->ShowMessage(sMessage);
	m_pChrome->Paint();
}

// Writes the kept file data back, the current file data goes to the other stack (redo after undo and undo after redo)
bool CMainDlg::SwapFileData(const CUndoEntry& entry, bool bRedo) {
	if (!entry.FileData) return false;
	CUndoEntry other = entry;
	other.FileData = std::make_shared<std::vector<char>>();
	if (!Metadata::ReadFileData(entry.File, *other.FileData) || !Metadata::WriteFileData(entry.File, *entry.FileData)) return false;
	(bRedo ? m_undoStack : m_redoStack).push_back(other);
	if (entry.File.CompareNoCase(CurrentFileName(false)) == 0) AfterMetadataChanged();
	return true;
}

bool CMainDlg::IsStartScreenActive() {
	if (m_pStartScreen == NULL || m_bMovieMode || m_pFolderGrid != NULL) return false;
	return m_bStartScreen || (m_pCurrentImage == NULL && m_sStartupFile.IsEmpty());
}

void CMainDlg::HandleStartScreenAction(int nAction, const CString& sFile) {
	switch (nAction) {
		case CStartScreen::ACTION_OPEN_FILE:
			OpenFile(sFile, m_pCurrentImage == NULL);
			break;
		case CStartScreen::ACTION_OPEN_DIALOG:
			OpenFileWithDialog(false, m_pCurrentImage == NULL);
			break;
		case CStartScreen::ACTION_OPEN_FOLDER:
			OpenFolderWithDialog();
			break;
		case CStartScreen::ACTION_PASTE:
			ExecuteCommand(IDM_PASTE);
			break;
		case CStartScreen::ACTION_SCREENSHOT:
			ExecuteCommand(IDM_SCREENSHOT);
			break;
		case CStartScreen::ACTION_COLLAGE:
			ExecuteCommand(IDM_STUDIO_COLLAGE);
			break;
		case CStartScreen::ACTION_EDITOR:
			Studio::RunEditorEmpty(m_hWnd);
			break;
	}
}

// Folder dialog, returns the chosen folder without trailing backslash or an empty string if cancelled.
// sTitle and sInitialFolder can be NULL.
static CString PickFolder(HWND hWnd, LPCTSTR sTitle, LPCTSTR sInitialFolder) {
	IFileOpenDialog* pDialog = NULL;
	if (FAILED(::CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pDialog)))) return CString();
	DWORD nOptions = 0;
	pDialog->GetOptions(&nOptions);
	pDialog->SetOptions(nOptions | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
	if (sTitle != NULL) {
		pDialog->SetTitle(sTitle);
	}
	if (sInitialFolder != NULL && sInitialFolder[0] != 0) {
		// loaded at runtime: WINVER of the project is older than the declaration of the function
		typedef HRESULT(STDAPICALLTYPE* SHCreateItemFromParsingNameFunc)(PCWSTR, IBindCtx*, REFIID, void**);
		SHCreateItemFromParsingNameFunc pCreateItem = (SHCreateItemFromParsingNameFunc)::GetProcAddress(
			::GetModuleHandle(_T("shell32.dll")), "SHCreateItemFromParsingName");
		IShellItem* pFolder = NULL;
		if (pCreateItem != NULL && SUCCEEDED(pCreateItem(sInitialFolder, NULL, IID_PPV_ARGS(&pFolder))) && pFolder != NULL) {
			pDialog->SetFolder(pFolder);
			pFolder->Release();
		}
	}
	CString sFolder;
	if (SUCCEEDED(pDialog->Show(hWnd))) {
		IShellItem* pItem = NULL;
		if (SUCCEEDED(pDialog->GetResult(&pItem))) {
			PWSTR pPath = NULL;
			if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pPath))) {
				sFolder = pPath;
				::CoTaskMemFree(pPath);
			}
			pItem->Release();
		}
	}
	pDialog->Release();
	sFolder.TrimRight(_T('\\'));
	return sFolder;
}

// 'name.jpg', 'name (1).jpg', 'name (2).jpg'... in the folder, the first that does not exist
static CString UniqueFileNameInFolder(const CString& sFolder, const CString& sName) {
	int nDot = sName.ReverseFind(_T('.'));
	CString sBase = (nDot > 0) ? sName.Left(nDot) : sName;
	CString sEnding = (nDot > 0) ? sName.Mid(nDot) : CString();
	CString sCandidate = sFolder + _T("\\") + sName;
	for (int i = 1; ::GetFileAttributes(sCandidate) != INVALID_FILE_ATTRIBUTES && i < 10000; i++) {
		sCandidate.Format(_T("%s\\%s (%d)%s"), (LPCTSTR)sFolder, (LPCTSTR)sBase, i, (LPCTSTR)sEnding);
	}
	return sCandidate;
}

bool CMainDlg::MoveImageFile(const CString& sFrom, const CString& sTo) {
	if (::GetFileAttributes(sFrom) == INVALID_FILE_ATTRIBUTES || ::GetFileAttributes(sTo) != INVALID_FILE_ATTRIBUTES) {
		return false;
	}
	bool bIsCurrent = m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage() && m_pFileList != NULL && m_pFileList->Current() != NULL &&
		sFrom.CompareNoCase(m_pFileList->Current()) == 0;
	if (!bIsCurrent) {
		if (!::MoveFileEx(sFrom, sTo, MOVEFILE_COPY_ALLOWED)) return false;
		CStartScreen::FileMoved(sFrom, sTo);
		if (m_pFileList != NULL) m_pFileList->Reload(NULL, false);
		Invalidate();
		return true;
	}
	// as for deleting: the next image is shown, back to the moved one if the move fails
	CFileList* pFileListOfMovedImage = m_pFileList;
	GotoImage(POS_AwayFromCurrent, NO_REQUEST);
	if (::MoveFileEx(sFrom, sTo, MOVEFILE_COPY_ALLOWED)) {
		CStartScreen::FileMoved(sFrom, sTo);
		pFileListOfMovedImage->Reload(NULL, false);
		m_pFileList->DeleteHistory(true);
		Invalidate();
		GotoImage(POS_Current);
		return true;
	}
	Invalidate();
	if (m_pFileList->Current() == NULL) GotoImage(POS_First);
	else GotoImage(POS_Previous);
	return false;
}

void CMainDlg::CopyOrMoveToFolder(bool bMove) {
	if (m_pCurrentImage == NULL || m_pCurrentImage->IsClipboardImage() || m_pFileList == NULL || m_pFileList->Current() == NULL || m_bMovieMode) {
		return;
	}
	MouseOn();
	CString sSource = m_pFileList->Current();
	int nSlash = sSource.ReverseFind(_T('\\'));
	if (nSlash < 0) return;
	CString sSourceFolder = sSource.Left(nSlash);
	CString sLastFolder = CSettingsProvider::This().LastTargetFolder();
	if (sLastFolder.IsEmpty() || ::GetFileAttributes(sLastFolder) == INVALID_FILE_ATTRIBUTES) sLastFolder = sSourceFolder;
	CString sFolder = PickFolder(m_hWnd, CNLS::GetString(bMove ? _T("Move to folder") : _T("Copy to folder")), sLastFolder);
	if (sFolder.IsEmpty()) {
		return;
	}
	if (sFolder.CompareNoCase(sSourceFolder) == 0) {
		m_pChrome->ShowMessage(CNLS::GetString(_T("The file is already in this folder.")));
		return;
	}
	CSettingsProvider::This().SaveLastTargetFolder(sFolder);
	CString sTarget = UniqueFileNameInFolder(sFolder, sSource.Mid(nSlash + 1));
	if (bMove) {
		if (MoveImageFile(sSource, sTarget)) {
			CUndoEntry entry;
			entry.Kind = UNDO_MOVE;
			entry.File = sSource;
			entry.Target = sTarget;
			PushUndoEntry(entry);
			m_pChrome->ShowMessage(CString(CNLS::GetString(_T("Moved to"))) + _T(" ") + sFolder);
		} else {
			m_pChrome->ShowMessage(CNLS::GetString(_T("The file could not be moved.")));
		}
	} else {
		HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
		bool bCopied = ::CopyFile(sSource, sTarget, TRUE) != FALSE;
		::SetCursor(hOldCursor);
		m_pChrome->ShowMessage(bCopied ? CString(CNLS::GetString(_T("Copied to"))) + _T(" ") + sFolder :
			CString(CNLS::GetString(_T("The file could not be copied."))));
	}
}

void CMainDlg::ShowFileProperties() {
	if (m_pCurrentImage == NULL || m_pCurrentImage->IsClipboardImage() || m_pFileList == NULL || m_pFileList->Current() == NULL) {
		return;
	}
	MouseOn();
	// SHObjectProperties: the properties window of Explorer, it stays open next to the program
	typedef BOOL(WINAPI* SHObjectPropertiesFunc)(HWND, DWORD, PCWSTR, PCWSTR);
	SHObjectPropertiesFunc pProperties = (SHObjectPropertiesFunc)::GetProcAddress(::GetModuleHandle(_T("shell32.dll")), "SHObjectProperties");
	const DWORD SHOP_FILEPATH_ = 0x00000002;
	if (pProperties == NULL || !pProperties(m_hWnd, SHOP_FILEPATH_, m_pFileList->Current(), NULL)) {
		SHELLEXECUTEINFO info = { 0 };
		info.cbSize = sizeof(info);
		info.fMask = SEE_MASK_INVOKEIDLIST;
		info.hwnd = m_hWnd;
		info.lpVerb = _T("properties");
		info.lpFile = m_pFileList->Current();
		info.nShow = SW_SHOWNORMAL;
		::ShellExecuteEx(&info);
	}
}

void CMainDlg::OpenWithOtherApp() {
	if (m_pCurrentImage == NULL || m_pCurrentImage->IsClipboardImage() || m_pFileList == NULL || m_pFileList->Current() == NULL) {
		return;
	}
	MouseOn();
	// SHOpenWithDialog and OPENASINFO are declared for Vista and later only, newer than the WINVER of the project
	struct COpenAsInfo {
		LPCWSTR pcszFile;
		LPCWSTR pcszClass;
		int oaifInFlags;
	};
	const int OAIF_ALLOW_REGISTRATION_ = 0x1, OAIF_EXEC_ = 0x4;
	typedef HRESULT(WINAPI* SHOpenWithDialogFunc)(HWND, const COpenAsInfo*);
	SHOpenWithDialogFunc pOpenWith = (SHOpenWithDialogFunc)::GetProcAddress(::GetModuleHandle(_T("shell32.dll")), "SHOpenWithDialog");
	CString sFile = m_pFileList->Current();
	COpenAsInfo info = { sFile, NULL, OAIF_ALLOW_REGISTRATION_ | OAIF_EXEC_ };
	if (pOpenWith == NULL || FAILED(pOpenWith(m_hWnd, &info))) {
		SHELLEXECUTEINFO execInfo = { 0 };
		execInfo.cbSize = sizeof(execInfo);
		execInfo.hwnd = m_hWnd;
		execInfo.lpVerb = _T("openas");
		execInfo.lpFile = sFile;
		execInfo.nShow = SW_SHOWNORMAL;
		::ShellExecuteEx(&execInfo);
	}
}

bool CMainDlg::HasFileImage() {
	return m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage() && !m_bMovieMode && m_pFileList != NULL && m_pFileList->Current() != NULL;
}

void CMainDlg::DuplicateFile() {
	if (!HasFileImage()) return;
	CString sSource = m_pFileList->Current();
	int nSlash = sSource.ReverseFind(_T('\\'));
	int nDot = sSource.ReverseFind(_T('.'));
	if (nSlash < 0) return;
	CString sName = sSource.Mid(nSlash + 1);
	CString sCopyName = (nDot > nSlash) ? sSource.Mid(nSlash + 1, nDot - nSlash - 1) + _T(" (") + CNLS::GetString(_T("copy")) + _T(")") + sSource.Mid(nDot) :
		sName + _T(" (") + CNLS::GetString(_T("copy")) + _T(")");
	CString sTarget = UniqueFileNameInFolder(sSource.Left(nSlash), sCopyName);
	if (::CopyFile(sSource, sTarget, TRUE)) {
		m_pFileList->Reload(NULL, false);
		m_pChrome->ShowMessage(CString(CNLS::GetString(_T("Copy made:"))) + _T(" ") + sTarget.Mid(nSlash + 1));
		Invalidate(FALSE);
	} else {
		m_pChrome->ShowMessage(CNLS::GetString(_T("The file could not be copied.")));
	}
}

void CMainDlg::GotoImageNumber() {
	if (m_pFileList == NULL || m_pFileList->Size() == 0 || m_pCurrentImage == NULL || m_pCurrentImage->IsClipboardImage()) return;
	MouseOn();
	CString sNumber;
	sNumber.Format(_T("%d"), m_pFileList->CurrentIndex() + 1);
	CString sTitle;
	sTitle.Format(CNLS::GetString(_T("Go to image number (1 - %d)")), m_pFileList->Size());
	if (!CAnnotations::AskForText(m_hWnd, sTitle, CNLS::GetString(_T("OK")), CNLS::GetString(_T("Cancel")), sNumber)) return;
	int nNumber = _ttoi(sNumber.Trim());
	if (nNumber < 1 || nNumber > m_pFileList->Size()) {
		m_pChrome->ShowMessage(CNLS::GetString(_T("There is no image with this number.")));
		return;
	}
	if (!ConfirmDiscardEdits()) return;
	if (m_pFileList->GotoIndex(nNumber - 1)) {
		GotoImage(POS_Current);
	}
}

void CMainDlg::CopyAsDataUri() {
	if (!HasFileImage()) return;
	CString sFile = m_pFileList->Current();
	std::vector<char> data;
	const size_t MAX_BYTES = 20 * 1024 * 1024;
	if (!Metadata::ReadFileData(sFile, data) || data.empty()) {
		m_pChrome->ShowMessage(CNLS::GetString(_T("The image could not be read.")));
		return;
	}
	if (data.size() > MAX_BYTES) {
		m_pChrome->ShowMessage(CNLS::GetString(_T("The file is too large for a data URI (more than 20 MB).")));
		return;
	}
	// image/<type> by the file ending
	CString sMimeType = TextUtils::ImageMimeType(sFile.Mid(sFile.ReverseFind(_T('.')) + 1));
#ifndef CRYPT_STRING_NOCRLF
#define CRYPT_STRING_NOCRLF 0x40000000
#endif
	DWORD nChars = 0;
	if (!::CryptBinaryToString((const BYTE*)&data[0], (DWORD)data.size(), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, NULL, &nChars) || nChars == 0) {
		return;
	}
	CString sBase64;
	::CryptBinaryToString((const BYTE*)&data[0], (DWORD)data.size(), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, sBase64.GetBuffer(nChars), &nChars);
	sBase64.ReleaseBuffer(nChars);
	CString sUri = CString(_T("data:")) + sMimeType + _T(";base64,") + sBase64;
	if (CClipboard::CopyTextToClipboard(m_hWnd, sUri)) {
		CString sMessage;
		sMessage.Format(CNLS::GetString(_T("Data URI copied (%d KB of text).")), (int)(sUri.GetLength() / 1024));
		m_pChrome->ShowMessage(sMessage);
	}
}

// Tags of the file (System.Keywords) as "a; b; c"
static CString ReadTags(LPCTSTR sFileName) {
	CString sTags;
	IPropertyStore* pStore = NULL;
	if (SUCCEEDED(::SHGetPropertyStoreFromParsingName(sFileName, NULL, GPS_DEFAULT, IID_PPV_ARGS(&pStore)))) {
		PROPVARIANT value;
		::PropVariantInit(&value);
		if (SUCCEEDED(pStore->GetValue(PKEY_Keywords, &value)) && value.vt != VT_EMPTY) {
			PWSTR pText = NULL;
			if (SUCCEEDED(::PropVariantToStringAlloc(value, &pText)) && pText != NULL) {
				sTags = pText;
				::CoTaskMemFree(pText);
			}
		}
		::PropVariantClear(&value);
		pStore->Release();
	}
	return sTags;
}

// "a,b ; c" -> "a; b; c", empty parts and doubles removed
static CString NormalizeTags(const CString& sText) {
	return TextUtils::NormalizeTags(sText);
}

void CMainDlg::EditTags() {
	if (!HasFileImage()) return;
	MouseOn();
	CString sFile = m_pFileList->Current();
	CString sOldTags = ReadTags(sFile);
	CString sTags = sOldTags;
	// AskForText returns false when cancelled (the text is unchanged then) and for an emptied field (removes the tags)
	if (!CAnnotations::AskForText(m_hWnd, CNLS::GetString(_T("Tags, separated by semicolons")), CNLS::GetString(_T("Save")), CNLS::GetString(_T("Cancel")), sTags) &&
		!sTags.IsEmpty()) {
		return;
	}
	sTags = NormalizeTags(sTags);
	if (sTags == NormalizeTags(sOldTags)) return;
	std::vector<std::pair<PROPERTYKEY, CString>> values;
	values.push_back({ PKEY_Keywords, sTags });
	HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
	bool bOK = Metadata::WriteTexts(sFile, values);
	::SetCursor(hOldCursor);
	if (bOK) {
		CUndoEntry undo;
		undo.Kind = UNDO_METADATA;
		undo.File = sFile;
		undo.Metadata.push_back({ PKEY_Keywords, sOldTags });
		PushUndoEntry(undo);
		m_pFileList->UpdateKeywords(sFile, sTags);
		m_pChrome->ShowMessage(sTags.IsEmpty() ? CString(CNLS::GetString(_T("The tags were removed."))) : CString(CNLS::GetString(_T("Tags saved:"))) + _T(" ") + sTags);
		AfterMetadataChanged();
	} else {
		m_pChrome->ShowMessage(CNLS::GetString(_T("The value could not be written to the file.")));
	}
}

void CMainDlg::FilterByTag() {
	if (m_pFileList == NULL || m_pCurrentImage == NULL || m_pCurrentImage->IsClipboardImage()) return;
	MouseOn();
	CString sOldFilter = CFileList::GetTagFilter();
	CString sTag = sOldFilter;
	// false: cancelled (the text is unchanged) or an emptied field (switches the filter off)
	bool bOK = CAnnotations::AskForText(m_hWnd, CNLS::GetString(_T("Show only images with this tag (empty: all images)")), CNLS::GetString(_T("OK")), CNLS::GetString(_T("Cancel")), sTag);
	if (!bOK && !sTag.IsEmpty()) return;
	sTag.Trim();
	if (sTag.CompareNoCase(sOldFilter) == 0) return;
	CString sCurrent = m_pFileList->Current() != NULL ? m_pFileList->Current() : _T("");
	HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
	CFileList::SetTagFilter(sTag);
	m_pFileList->Reload(sCurrent, false);
	::SetCursor(hOldCursor);
	CString sMessage;
	if (m_pFileList->Size() == 0) {
		// nothing to show, the filter is not used
		CFileList::SetTagFilter(sOldFilter);
		m_pFileList->Reload(sCurrent, false);
		sMessage.Format(CNLS::GetString(_T("No image of this folder has the tag %s.")), (LPCTSTR)sTag);
	} else if (sTag.IsEmpty()) {
		sMessage.Format(CNLS::GetString(_T("All %d images are shown")), m_pFileList->Size());
	} else {
		sMessage.Format(CNLS::GetString(_T("%d images with the tag %s are shown")), m_pFileList->Size(), (LPCTSTR)sTag);
	}
	m_pChrome->ShowMessage(sMessage);
	if (m_pFileList->Current() == NULL || sCurrent.CompareNoCase(m_pFileList->Current()) != 0) {
		GotoImage(POS_Current); // the shown image was filtered out, the first of the list is shown
	}
	Invalidate(FALSE);
	m_pChrome->Paint();
}

void CMainDlg::ShowOnMap() {
	if (!HasFileImage()) return;
	std::vector<Metadata::CEntry> entries;
	Metadata::Read(m_pFileList->Current(), entries);
	for (const Metadata::CEntry& entry : entries) {
		// the decimal coordinates are added by Metadata::Read as entry that is not in the file
		if (IsEqualPropertyKey(entry.Key, PKEY_GPS_Latitude) && entry.Order == -1 && !entry.Writable) {
			double dLatitude = 0, dLongitude = 0;
			if (_stscanf_s(entry.Value, _T("%lf, %lf"), &dLatitude, &dLongitude) == 2) {
				// offline build: no web map is opened, the coordinates are copied for the map program of the user
				CString sCoordinates;
				sCoordinates.Format(_T("%.6f, %.6f"), dLatitude, dLongitude);
				if (CClipboard::CopyTextToClipboard(m_hWnd, sCoordinates)) {
					m_pChrome->ShowMessage(CString(_T("Konum kopyaland\u0131: ")) + sCoordinates);
				}
				return;
			}
		}
	}
	m_pChrome->ShowMessage(CNLS::GetString(_T("This photo has no location (GPS).")));
}

void CMainDlg::SetAsLockScreen() {
	if (!HasFileImage()) return;
	HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
	bool bOK = Share::SetLockScreenImage(m_pFileList->Current());
	::SetCursor(hOldCursor);
	if (bOK) {
		m_pChrome->ShowMessage(CNLS::GetString(_T("The image is the picture of the lock screen now.")));
	} else if (::MessageBox(m_hWnd, CNLS::GetString(_T("Windows did not accept the image for the lock screen. Open the lock screen settings?")),
		_T(APP_TITLE), MB_YESNO | MB_ICONQUESTION) == IDYES) {
		::ShellExecute(m_hWnd, _T("open"), _T("ms-settings:lockscreen"), NULL, NULL, SW_SHOWNORMAL);
	}
}

///////////////////////////////////////////////////////////////////////////////////
// Text of the image (OCR): the recognized words are marked on the image and selected with the mouse
///////////////////////////////////////////////////////////////////////////////////

void CMainDlg::ShowTextLayer() {
	EndTextLayer();
	if (m_pCurrentImage == NULL || m_pCurrentImage->OriginalPixels() == NULL) return;
	HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
	std::vector<Ocr::CWord> words;
	std::wstring sError;
	bool bSuccess = Ocr::RecognizeWords(m_pCurrentImage->OriginalPixels(), m_pCurrentImage->OrigWidth(), m_pCurrentImage->OrigHeight(),
		m_pCurrentImage->OriginalChannels(), words, sError);
	::SetCursor(hOldCursor);
	if (!bSuccess) {
		m_pChrome->ShowMessage(sError.c_str());
		return;
	}
	if (words.empty()) {
		m_pChrome->ShowMessage(CNLS::GetString(_T("No text was found in the image.")));
		return;
	}
	for (const Ocr::CWord& word : words) {
		CTextWord textWord;
		textWord.Left = word.Left;
		textWord.Top = word.Top;
		textWord.Right = word.Left + word.Width;
		textWord.Bottom = word.Top + word.Height;
		textWord.Text = word.Text.c_str();
		textWord.Line = word.Line;
		m_textWords.push_back(textWord);
	}
	m_bTextLayer = true;
	m_bPickColor = false;
	m_pChrome->ShowMessage(CNLS::GetString(_T("Drag over the text to copy it, double click copies a line, Ctrl+A selects all, Esc ends.")));
	Invalidate(FALSE);
}

void CMainDlg::EndTextLayer() {
	if (!m_bTextLayer && m_textWords.empty()) return;
	m_bTextLayer = false;
	m_bSelectingText = false;
	m_textWords.clear();
	m_nTextStart = m_nTextEnd = -1;
	if (::GetCapture() == m_hWnd) ::ReleaseCapture();
	Invalidate(FALSE);
}

CRect CMainDlg::TextWordScreenRect(const CTextWord& word) {
	float fX0 = word.Left, fY0 = word.Top, fX1 = word.Right, fY1 = word.Bottom;
	if (!ImageToScreen(fX0, fY0) || !ImageToScreen(fX1, fY1)) return CRect();
	// a rotated image swaps the corners
	return CRect((int)min(fX0, fX1), (int)min(fY0, fY1), (int)(max(fX0, fX1) + 0.999f), (int)(max(fY0, fY1) + 0.999f));
}

int CMainDlg::TextWordAt(int nX, int nY, bool bNearest) {
	int nBest = -1;
	double dBest = 1e30;
	int nInflate = HelpersGUI::ScaleToScreen(3);
	for (int i = 0; i < (int)m_textWords.size(); i++) {
		CRect rect = TextWordScreenRect(m_textWords[i]);
		rect.InflateRect(nInflate, nInflate);
		if (rect.PtInRect(CPoint(nX, nY))) return i;
		if (bNearest) {
			// distance to the rectangle, the vertical distance counts more (stays on the line)
			double dX = max(0, max((int)rect.left - nX, nX - (int)rect.right));
			double dY = max(0, max((int)rect.top - nY, nY - (int)rect.bottom));
			double dDistance = dX * dX + 4 * dY * dY;
			if (dDistance < dBest) {
				dBest = dDistance;
				nBest = i;
			}
		}
	}
	return nBest;
}

CString CMainDlg::GetSelectedImageText(bool bAllIfNone) {
	int nFrom = min(m_nTextStart, m_nTextEnd), nTo = max(m_nTextStart, m_nTextEnd);
	if (nFrom < 0) {
		if (!bAllIfNone || m_textWords.empty()) return CString();
		nFrom = 0;
		nTo = (int)m_textWords.size() - 1;
	}
	CString sText;
	for (int i = nFrom; i <= nTo && i < (int)m_textWords.size(); i++) {
		if (i > nFrom) sText += (m_textWords[i].Line != m_textWords[i - 1].Line) ? _T("\r\n") : _T(" ");
		sText += m_textWords[i].Text;
	}
	return sText;
}

void CMainDlg::CopySelectedImageText(bool bAllIfNone) {
	CString sText = GetSelectedImageText(bAllIfNone);
	if (sText.IsEmpty() || !::OpenClipboard(m_hWnd)) return;
	::EmptyClipboard();
	size_t nBytes = (sText.GetLength() + 1) * sizeof(TCHAR);
	HGLOBAL hText = ::GlobalAlloc(GMEM_MOVEABLE, nBytes);
	if (hText != NULL) {
		memcpy(::GlobalLock(hText), (LPCTSTR)sText, nBytes);
		::GlobalUnlock(hText);
		::SetClipboardData(CF_UNICODETEXT, hText);
	}
	ExcludeFromCloudClipboard();
	::CloseClipboard();
	int nWords = 1;
	for (int i = 0; i < sText.GetLength(); i++) if (sText[i] == _T(' ') || sText[i] == _T('\n')) nWords++;
	CString sMessage;
	sMessage.Format(CNLS::GetString(_T("%d words were copied to the clipboard.")), nWords);
	m_pChrome->ShowMessage(sMessage);
}

void CMainDlg::PaintTextLayer(CDC& dc) {
	Gdiplus::Graphics graphics(dc.m_hDC);
	graphics.SetClip(Gdiplus::Rect(m_clientRect.left, m_clientRect.top, m_clientRect.Width(), m_clientRect.Height()));
	graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
	int nFrom = min(m_nTextStart, m_nTextEnd), nTo = max(m_nTextStart, m_nTextEnd);
	Gdiplus::SolidBrush wordBrush(Gdiplus::Color(48, 255, 255, 255));
	Gdiplus::Pen wordPen(Gdiplus::Color(140, 0, 120, 215), 1.0f);
	Gdiplus::SolidBrush selectedBrush(Gdiplus::Color(110, 0, 120, 215));
	for (int i = 0; i < (int)m_textWords.size(); i++) {
		CRect rect = TextWordScreenRect(m_textWords[i]);
		if (rect.IsRectEmpty()) continue;
		rect.InflateRect(1, 1);
		bool bSelected = nFrom >= 0 && i >= nFrom && i <= nTo;
		Gdiplus::Rect gdiRect(rect.left, rect.top, rect.Width(), rect.Height());
		graphics.FillRectangle(bSelected ? (Gdiplus::Brush*)&selectedBrush : (Gdiplus::Brush*)&wordBrush, gdiRect);
		if (!bSelected) graphics.DrawRectangle(&wordPen, gdiRect);
	}
}

void CMainDlg::PickColorAt(int nX, int nY) {
	m_bPickColor = false;
	if (m_pCurrentImage == NULL || m_pCurrentImage->OriginalPixels() == NULL) return;
	float fX = (float)nX, fY = (float)nY;
	ScreenToImage(fX, fY);
	int nWidth = m_pCurrentImage->OrigWidth(), nHeight = m_pCurrentImage->OrigHeight();
	int x = (int)fX, y = (int)fY;
	if (fX < 0 || fY < 0 || x >= nWidth || y >= nHeight) {
		m_pChrome->ShowMessage(CNLS::GetString(_T("Color picker off")));
		return;
	}
	int nChannels = m_pCurrentImage->OriginalChannels();
	int nStride = (nChannels == 4) ? nWidth * 4 : ((nWidth * 3 + 3) & ~3);
	const uint8* p = (const uint8*)m_pCurrentImage->OriginalPixels() + (size_t)y * nStride + (size_t)x * nChannels;
	int nRed = p[2], nGreen = p[1], nBlue = p[0];
	CString sColor;
	sColor.Format(_T("#%02X%02X%02X"), nRed, nGreen, nBlue);
	CClipboard::CopyTextToClipboard(m_hWnd, sColor);
	CString sMessage;
	sMessage.Format(CNLS::GetString(_T("Color %s (RGB %d, %d, %d) copied")), (LPCTSTR)sColor, nRed, nGreen, nBlue);
	m_pChrome->ShowMessage(sMessage);
}

///////////////////////////////////////////////////////////////////////////////////
// Thumbnail grid of the folder, batch actions on the selection, search
///////////////////////////////////////////////////////////////////////////////////

bool CMainDlg::IsFolderGridActive() {
	return m_pFolderGrid != NULL && !m_bMovieMode;
}

void CMainDlg::ShowFolderGrid(bool bShow) {
	if (!bShow) {
		if (m_pFolderGrid != NULL) {
			delete m_pFolderGrid;
			m_pFolderGrid = NULL;
			this->Invalidate(FALSE);
			m_pChrome->Paint();
		}
		return;
	}
	if (m_pFileList == NULL || m_pFileList->Size() == 0 || m_bMovieMode) {
		m_pChrome->ShowMessage(CNLS::GetString(_T("No images in this folder")));
		return;
	}
	MouseOn();
	if (m_pFolderGrid == NULL) {
		m_pFolderGrid = new CFolderGrid(m_hWnd);
	}
	RefreshFolderGrid();
	m_pChrome->ShowMessage(CNLS::GetString(_T("Ctrl or Shift + click selects several images, right click shows the actions, Enter opens the image.")));
}

void CMainDlg::RefreshFolderGrid() {
	if (m_pFolderGrid == NULL || m_pFileList == NULL) return;
	CString sFocus = m_pFolderGrid->GetFocusedFile();
	if (sFocus.IsEmpty() || ::GetFileAttributes(sFocus) == INVALID_FILE_ATTRIBUTES) {
		sFocus = (m_pFileList->Current() != NULL) ? m_pFileList->Current() : _T("");
	}
	bool bGroupByMonth = m_pFileList->GetSorting() == Helpers::FS_DateTaken;
	std::vector<CFolderGrid::CItem> items;
	for (const CFileDesc& file : m_pFileList->GetFileList()) {
		CFolderGrid::CItem item = { file.GetName(), bGroupByMonth ? file.GetDateTaken() : 0 };
		items.push_back(item);
	}
	m_pFolderGrid->SetItems(items, bGroupByMonth, sFocus);
	this->Invalidate(FALSE);
	m_pChrome->Paint();
}

void CMainDlg::OpenFromFolderGrid() {
	if (m_pFolderGrid == NULL || m_pFileList == NULL) return;
	CString sFile = m_pFolderGrid->GetFocusedFile();
	// unsaved changes of the shown image: asked before the grid is closed, Cancel keeps the grid
	if (!sFile.IsEmpty() && CurrentFileName(false) != NULL && sFile.CompareNoCase(CurrentFileName(false)) != 0 && !ConfirmDiscardEdits()) return;
	delete m_pFolderGrid;
	m_pFolderGrid = NULL;
	if (sFile.IsEmpty()) {
		this->Invalidate(FALSE);
		return;
	}
	// the image is in the file list of the grid: the list stays as it is (also a search result or dropped files)
	int nIndex = 0;
	for (const CFileDesc& file : m_pFileList->GetFileList()) {
		if (file.GetName().CompareNoCase(sFile) == 0) break;
		nIndex++;
	}
	m_bStartScreen = false;
	if (m_pFileList->GotoIndex(nIndex)) {
		GotoImage(POS_Current);
	} else {
		OpenFile(sFile, false);
	}
	this->Invalidate(FALSE);
	m_pChrome->Paint();
}

void CMainDlg::AfterFilesChanged() {
	if (m_pFileList == NULL) return;
	CString sCurrent = (m_pFileList->Current() != NULL) ? m_pFileList->Current() : _T("");
	bool bCurrentGone = !sCurrent.IsEmpty() && ::GetFileAttributes(sCurrent) == INVALID_FILE_ATTRIBUTES;
	m_pFileList->Reload(NULL, false);
	if (bCurrentGone && m_pFileList->Size() > 0) {
		GotoImage(POS_Current);
	}
	RefreshFolderGrid();
	this->Invalidate(FALSE);
	m_pChrome->Paint();
}

void CMainDlg::ShowFolderGridMenu(POINT screenPoint) {
	if (m_pFolderGrid == NULL) return;
	std::vector<CString> selection = m_pFolderGrid->GetSelection();
	bool bAny = !selection.empty();
	enum { CMD_OPEN = 1, CMD_COMPARE, CMD_TAGS_ADD, CMD_TAGS_REMOVE, CMD_COPY_FILES, CMD_COPY_TO, CMD_MOVE_TO, CMD_RENAME,
		CMD_COMBINE_PDF, CMD_RECYCLE, CMD_SELECT_ALL, CMD_CLOSE, CMD_STARS_0 = 100, CMD_CONVERT_0 = 1000 };
	auto Text = [&](LPCTSTR sEnglish, LPCTSTR sKey) {
		CString sText = CNLS::GetString(sEnglish);
		if (sKey != NULL) sText += CString(_T("\t")) + sKey;
		return sText;
	};
	HMENU hMenu = ::CreatePopupMenu();
	::AppendMenu(hMenu, MF_STRING | (m_pFolderGrid->GetFocusedFile().IsEmpty() ? MF_GRAYED : 0), CMD_OPEN, Text(_T("Open"), _T("Enter")));
	::AppendMenu(hMenu, MF_STRING | (selection.size() == 2 ? 0 : MF_GRAYED), CMD_COMPARE, CNLS::GetString(_T("Compare the two selected images")));
	::AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
	HMENU hStars = ::CreatePopupMenu();
	for (int i = 0; i <= 5; i++) {
		CString sStars;
		if (i == 0) sStars = CNLS::GetString(_T("No stars"));
		else if (i == 1) sStars = CNLS::GetString(_T("1 star"));
		else sStars.Format(CNLS::GetString(_T("%d stars")), i);
		CString sKey;
		sKey.Format(_T("\t%d"), i);
		sStars += sKey;
		::AppendMenu(hStars, MF_STRING, CMD_STARS_0 + i, sStars);
	}
	::AppendMenu(hMenu, MF_POPUP | MF_STRING | (bAny ? 0 : MF_GRAYED), (UINT_PTR)hStars, CNLS::GetString(_T("Star rating")));
	::AppendMenu(hMenu, MF_STRING | (bAny ? 0 : MF_GRAYED), CMD_TAGS_ADD, CNLS::GetString(_T("Add tags...")));
	::AppendMenu(hMenu, MF_STRING | (bAny ? 0 : MF_GRAYED), CMD_TAGS_REMOVE, CNLS::GetString(_T("Remove tag...")));
	::AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
	::AppendMenu(hMenu, MF_STRING | (bAny ? 0 : MF_GRAYED), CMD_COPY_FILES, Text(_T("Copy files"), _T("Ctrl+C")));
	::AppendMenu(hMenu, MF_STRING | (bAny ? 0 : MF_GRAYED), CMD_COPY_TO, CNLS::GetString(_T("Copy to folder...")));
	::AppendMenu(hMenu, MF_STRING | (bAny ? 0 : MF_GRAYED), CMD_MOVE_TO, CNLS::GetString(_T("Move to folder...")));
	::AppendMenu(hMenu, MF_STRING | (bAny ? 0 : MF_GRAYED), CMD_RENAME, Text(_T("Rename..."), _T("F2")));
	::AppendMenu(hMenu, MF_POPUP | MF_STRING | (bAny ? 0 : MF_GRAYED), (UINT_PTR)Converter::CreatePresetMenu(CMD_CONVERT_0), CNLS::GetString(_T("Convert to")));
	::AppendMenu(hMenu, MF_STRING | (bAny ? 0 : MF_GRAYED), CMD_COMBINE_PDF, CNLS::GetString(_T("Combine into PDF...")));
	::AppendMenu(hMenu, MF_STRING | (bAny ? 0 : MF_GRAYED), CMD_RECYCLE, Text(_T("Move to recycle bin"), _T("Del")));
	::AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
	::AppendMenu(hMenu, MF_STRING, CMD_SELECT_ALL, Text(_T("Select all"), _T("Ctrl+A")));
	::AppendMenu(hMenu, MF_STRING, CMD_CLOSE, Text(_T("Close the thumbnails"), _T("Esc")));
	int nCommand = TrackPopupMenu(CPoint(screenPoint.x, screenPoint.y), hMenu);
	::DestroyMenu(hMenu);
	if (nCommand >= CMD_CONVERT_0) {
		BatchConvert(selection, nCommand - CMD_CONVERT_0);
	} else if (nCommand >= CMD_STARS_0) {
		BatchRating(selection, nCommand - CMD_STARS_0);
	} else {
		switch (nCommand) {
			case CMD_OPEN: OpenFromFolderGrid(); break;
			case CMD_COMPARE: if (selection.size() == 2) CompareWindow::Show(m_hWnd, selection[0], selection[1]); break;
			case CMD_TAGS_ADD: BatchTags(selection, true); break;
			case CMD_TAGS_REMOVE: BatchTags(selection, false); break;
			case CMD_COPY_FILES:
				if (CClipboard::CopyFilesToClipboard(m_hWnd, selection)) {
					CString sMessage;
					sMessage.Format(CNLS::GetString(_T("%d files copied, they can be pasted in Explorer.")), (int)selection.size());
					m_pChrome->ShowMessage(sMessage);
				}
				break;
			case CMD_COPY_TO: BatchCopyOrMove(selection, false); break;
			case CMD_MOVE_TO: BatchCopyOrMove(selection, true); break;
			case CMD_RENAME: BatchRename(selection); break;
			case CMD_COMBINE_PDF: BatchCombinePdf(selection); break;
			case CMD_RECYCLE: BatchRecycle(selection); break;
			case CMD_SELECT_ALL: m_pFolderGrid->SelectAll(); break;
			case CMD_CLOSE: ShowFolderGrid(false); break;
		}
	}
	this->Invalidate(FALSE);
}

void CMainDlg::BatchRating(const std::vector<CString>& files, int nStars) {
	// the values Windows uses for 0 to 5 stars
	static const int ratingValues[6] = { 0, 1, 25, 50, 75, 99 };
	if (nStars < 0 || nStars > 5) return;
	HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
	int nDone = 0;
	for (const CString& sFile : files) {
		CString sValue;
		sValue.Format(_T("%d"), ratingValues[nStars]);
		std::vector<std::pair<PROPERTYKEY, CString>> values;
		values.push_back({ PKEY_Rating, nStars == 0 ? CString() : sValue });
		if (Metadata::WriteTexts(sFile, values)) {
			nDone++;
			if (m_pFileList != NULL) m_pFileList->UpdateRating(sFile, nStars);
			if (m_sRatingFile.CompareNoCase(sFile) == 0) m_sRatingFile.Empty(); // read again for the side panel
		}
	}
	::SetCursor(hOldCursor);
	CString sMessage;
	sMessage.Format(CNLS::GetString(_T("%d of %d images rated with %d stars")), nDone, (int)files.size(), nStars);
	m_pChrome->ShowMessage(sMessage);
	this->Invalidate(FALSE);
	m_pChrome->Paint();
}

void CMainDlg::BatchTags(const std::vector<CString>& files, bool bAdd) {
	if (files.empty()) return;
	MouseOn();
	CString sTags;
	if (!CAnnotations::AskForText(m_hWnd, CNLS::GetString(bAdd ? _T("Tags to add, separated by semicolons") : _T("Tag to remove")),
		CNLS::GetString(_T("OK")), CNLS::GetString(_T("Cancel")), sTags)) {
		return;
	}
	CString sChange = NormalizeTags(sTags);
	if (sChange.IsEmpty()) return;
	HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
	int nDone = 0;
	for (const CString& sFile : files) {
		CString sOld = ReadTags(sFile);
		CString sNew;
		if (bAdd) {
			sNew = NormalizeTags(sOld + _T(";") + sChange);
		} else {
			sNew = TextUtils::RemoveTags(sOld, sChange);
		}
		if (sNew == NormalizeTags(sOld)) continue;
		std::vector<std::pair<PROPERTYKEY, CString>> values;
		values.push_back({ PKEY_Keywords, sNew });
		if (Metadata::WriteTexts(sFile, values)) {
			nDone++;
			if (m_pFileList != NULL) m_pFileList->UpdateKeywords(sFile, sNew);
		}
	}
	::SetCursor(hOldCursor);
	CString sMessage;
	sMessage.Format(CNLS::GetString(_T("The tags of %d images were changed.")), nDone);
	m_pChrome->ShowMessage(sMessage);
	if (m_pFileList != NULL && m_pFileList->Current() != NULL) AfterMetadataChanged();
}

void CMainDlg::BatchCopyOrMove(const std::vector<CString>& files, bool bMove) {
	if (files.empty()) return;
	MouseOn();
	CString sSourceFolder = files[0].Left(max(0, files[0].ReverseFind(_T('\\'))));
	CString sLastFolder = CSettingsProvider::This().LastTargetFolder();
	if (sLastFolder.IsEmpty() || ::GetFileAttributes(sLastFolder) == INVALID_FILE_ATTRIBUTES) sLastFolder = sSourceFolder;
	CString sFolder = PickFolder(m_hWnd, CNLS::GetString(bMove ? _T("Move to folder") : _T("Copy to folder")), sLastFolder);
	if (sFolder.IsEmpty()) return;
	CSettingsProvider::This().SaveLastTargetFolder(sFolder);
	HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
	int nDone = 0;
	for (const CString& sFile : files) {
		int nSlash = sFile.ReverseFind(_T('\\'));
		if (nSlash < 0 || sFile.Left(nSlash).CompareNoCase(sFolder) == 0) continue;
		CString sTarget = UniqueFileNameInFolder(sFolder, sFile.Mid(nSlash + 1));
		bool bOK = bMove ? ::MoveFileEx(sFile, sTarget, MOVEFILE_COPY_ALLOWED) != FALSE : ::CopyFile(sFile, sTarget, TRUE) != FALSE;
		if (bOK) {
			nDone++;
			if (bMove) CStartScreen::FileMoved(sFile, sTarget);
		}
	}
	::SetCursor(hOldCursor);
	CString sMessage;
	sMessage.Format(CNLS::GetString(bMove ? _T("%d of %d files moved to %s") : _T("%d of %d files copied to %s")), nDone, (int)files.size(), (LPCTSTR)sFolder);
	m_pChrome->ShowMessage(sMessage);
	if (bMove) AfterFilesChanged();
}

void CMainDlg::BatchRecycle(const std::vector<CString>& files) {
	if (files.empty() || !CSettingsProvider::This().AllowFileDeletion()) return;
	MouseOn();
	CString sQuestion;
	sQuestion.Format(CNLS::GetString(_T("Move %d images to the recycle bin?")), (int)files.size());
	if (::MessageBox(m_hWnd, sQuestion, _T(APP_TITLE), MB_YESNO | MB_ICONQUESTION) != IDYES) return;
	// SHFileOperation takes a list of zero terminated names, ended by a second zero
	std::vector<TCHAR> list;
	for (const CString& sFile : files) {
		list.insert(list.end(), (LPCTSTR)sFile, (LPCTSTR)sFile + sFile.GetLength());
		list.push_back(0);
	}
	list.push_back(0);
	SHFILEOPSTRUCT operation = { 0 };
	operation.hwnd = m_hWnd;
	operation.wFunc = FO_DELETE;
	operation.pFrom = &list[0];
	operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION;
	bool bOK = ::SHFileOperation(&operation) == 0 && !operation.fAnyOperationsAborted;
	m_pChrome->ShowMessage(CNLS::GetString(bOK ? _T("The images were moved to the recycle bin.") : _T("Not all images could be deleted.")));
	AfterFilesChanged();
}

// Date taken (or the last write time) of the file as local time
static bool ReadLocalDateTaken(LPCTSTR sFileName, SYSTEMTIME& time) {
	FILETIME utc = { 0, 0 };
	bool bFound = false;
	IPropertyStore* pStore = NULL;
	if (SUCCEEDED(::SHGetPropertyStoreFromParsingName(sFileName, NULL, GPS_DEFAULT, IID_PPV_ARGS(&pStore)))) {
		PROPVARIANT value;
		::PropVariantInit(&value);
		if (SUCCEEDED(pStore->GetValue(PKEY_Photo_DateTaken, &value)) && value.vt == VT_FILETIME) {
			utc = value.filetime;
			bFound = true;
		}
		::PropVariantClear(&value);
		pStore->Release();
	}
	if (!bFound) {
		WIN32_FILE_ATTRIBUTE_DATA data;
		if (!::GetFileAttributesEx(sFileName, GetFileExInfoStandard, &data)) return false;
		utc = data.ftLastWriteTime;
	}
	FILETIME local;
	return ::FileTimeToLocalFileTime(&utc, &local) && ::FileTimeToSystemTime(&local, &time);
}

void CMainDlg::BatchRename(const std::vector<CString>& files) {
	if (files.empty()) return;
	MouseOn();
	CString sPattern = _T("{name}");
	CString sTitle;
	sTitle.Format(CNLS::GetString(_T("New name of %d files: {name} old name, {n} number, {date} date taken, {time} time taken")), (int)files.size());
	if (!CAnnotations::AskForText(m_hWnd, sTitle, CNLS::GetString(_T("Next")), CNLS::GetString(_T("Cancel")), sPattern)) return;
	int nDigits = TextUtils::RenameDigits(files.size());
	// the new names, invalid characters replaced, the ending is kept
	std::vector<CString> targets;
	for (size_t i = 0; i < files.size(); i++) {
		const CString& sFile = files[i];
		int nSlash = sFile.ReverseFind(_T('\\'));
		int nDot = sFile.ReverseFind(_T('.'));
		CString sName = (nDot > nSlash) ? sFile.Mid(nSlash + 1, nDot - nSlash - 1) : sFile.Mid(nSlash + 1);
		CString sEnding = (nDot > nSlash) ? sFile.Mid(nDot) : CString();
		CString sDate, sTime;
		SYSTEMTIME time;
		if (sPattern.Find(_T("{date}")) >= 0 || sPattern.Find(_T("{time}")) >= 0) {
			if (ReadLocalDateTaken(sFile, time)) {
				sDate.Format(_T("%04d-%02d-%02d"), time.wYear, time.wMonth, time.wDay);
				sTime.Format(_T("%02d-%02d-%02d"), time.wHour, time.wMinute, time.wSecond);
			}
		}
		CString sNew = TextUtils::ExpandRenamePattern(sPattern, sName, (int)i + 1, nDigits, sDate, sTime);
		targets.push_back(sFile.Left(nSlash + 1) + sNew + sEnding);
	}
	// preview of the first names
	CString sPreview;
	for (size_t i = 0; i < files.size() && i < 5; i++) {
		sPreview += files[i].Mid(files[i].ReverseFind(_T('\\')) + 1) + _T("  \x2192  ") + targets[i].Mid(targets[i].ReverseFind(_T('\\')) + 1) + _T("\n");
	}
	if (files.size() > 5) sPreview += _T("...\n");
	if (::MessageBox(m_hWnd, CString(CNLS::GetString(_T("Rename the files?"))) + _T("\n\n") + sPreview, _T(APP_TITLE), MB_YESNO | MB_ICONQUESTION) != IDYES) return;

	HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
	// two steps: first to temporary names, a new name can be the old name of another selected file
	std::vector<CString> temporary(files.size());
	std::vector<bool> moved(files.size(), false);
	for (size_t i = 0; i < files.size(); i++) {
		temporary[i].Format(_T("%s.lucidrename%d"), (LPCTSTR)files[i], (int)i);
		moved[i] = files[i].CompareNoCase(targets[i]) != 0 && ::MoveFile(files[i], temporary[i]) != FALSE;
	}
	int nDone = 0, nFailed = 0;
	CString sCurrent = (m_pFileList != NULL && m_pFileList->Current() != NULL) ? m_pFileList->Current() : _T("");
	for (size_t i = 0; i < files.size(); i++) {
		if (!moved[i]) continue;
		CString sTarget = targets[i];
		if (::GetFileAttributes(sTarget) != INVALID_FILE_ATTRIBUTES) {
			// taken by a file that is not renamed: 'name (2).jpg'
			int nSlash = sTarget.ReverseFind(_T('\\'));
			sTarget = UniqueFileNameInFolder(sTarget.Left(nSlash), sTarget.Mid(nSlash + 1));
		}
		if (::MoveFile(temporary[i], sTarget)) {
			nDone++;
			CStartScreen::FileMoved(files[i], sTarget);
			if (m_pFileList != NULL) m_pFileList->FileHasRenamed(files[i], sTarget);
			if (m_pJPEGProvider != NULL) m_pJPEGProvider->FileHasRenamed(files[i], sTarget);
		} else {
			::MoveFile(temporary[i], files[i]); // back to the old name
			nFailed++;
		}
	}
	::SetCursor(hOldCursor);
	CString sMessage;
	sMessage.Format(CNLS::GetString(_T("%d files renamed, %d failed")), nDone, nFailed);
	m_pChrome->ShowMessage(sMessage);
	AfterFilesChanged();
	UpdateWindowTitle();
}

void CMainDlg::BatchConvert(const std::vector<CString>& files, int nPresetIndex) {
	if (files.empty() || nPresetIndex < 0 || nPresetIndex >= (int)Converter::GetPresets().size()) return;
	// converter processes show the progress; the first one collects the files of the others (Converter.cpp),
	// the files are split so that a command line stays below its length limit
	TCHAR sExe[MAX_PATH + 1] = { 0 };
	::GetModuleFileName(NULL, sExe, MAX_PATH);
	CString sStart;
	sStart.Format(_T("/convert:%s"), (LPCTSTR)Converter::GetPresets()[nPresetIndex].Id);
	CString sParameters = sStart;
	for (size_t i = 0; i < files.size(); i++) {
		sParameters += _T(" \"") + files[i] + _T("\"");
		if (sParameters.GetLength() > 24000 || i + 1 == files.size()) {
			::ShellExecute(m_hWnd, _T("open"), sExe, sParameters, NULL, SW_SHOWNORMAL);
			sParameters = sStart;
		}
	}
	m_pChrome->ShowMessage(CNLS::GetString(_T("Converting...")));
}

void CMainDlg::BatchCombinePdf(const std::vector<CString>& files) {
	if (files.empty()) return;
	MouseOn();
	CString sFolder = files[0].Left(max(0, files[0].ReverseFind(_T('\\'))));
	CString sProposal = sFolder.IsEmpty() ? CString(_T("combined.pdf")) : sFolder + _T("\\combined.pdf");
	CString sTarget;
	int nFilterIndex = 1;
	if (!HelpersGUI::ShowFileDialog(m_hWnd, true, _T("PDF (*.pdf)|*.pdf|"), _T("pdf"), sProposal, NULL, nFilterIndex, sTarget)) {
		return;
	}
	HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
	int nPages = CSaveImage::SaveImagesAsPDF(sTarget, files);
	::SetCursor(hOldCursor);
	if (nPages > 0) {
		CString sMessage;
		sMessage.Format(CNLS::GetString(_T("Combined %d images into PDF.")), nPages);
		m_pChrome->ShowMessage(sMessage);
	} else {
		m_pChrome->ShowMessage(CNLS::GetString(_T("Error writing file to disk!")));
	}
}

void CMainDlg::SearchPhotos() {
	MouseOn();
	CString sStartFolder = (m_pFileList != NULL && m_pFileList->CurrentDirectory() != NULL) ? CString(m_pFileList->CurrentDirectory()) : CString();
	sStartFolder.TrimRight(_T('\\'));
	CString sFolder = PickFolder(m_hWnd, CNLS::GetString(_T("Search photos in this folder and its sub folders")), sStartFolder);
	if (sFolder.IsEmpty()) return;
	CString sQuery;
	if (!CAnnotations::AskForText(m_hWnd, CNLS::GetString(_T("Search: words of the name, tag:holiday stars:3 from:2024-01-01 to:2024-12-31")),
		CNLS::GetString(_T("Search")), CNLS::GetString(_T("Cancel")), sQuery)) {
		return;
	}
	// parse the query
	TextUtils::CSearchQuery query = TextUtils::ParseSearchQuery(sQuery);
	const std::vector<CString>& words = query.Words;
	const std::vector<CString>& tags = query.Tags;
	int nMinStars = query.MinStars;
	__int64 nFrom = 0, nTo = 0;
	auto ParseDate = [](const CString& sDate, bool bEndOfDay, __int64& nResult) {
		SYSTEMTIME time = { 0 };
		if (_stscanf_s(sDate, _T("%hu-%hu-%hu"), &time.wYear, &time.wMonth, &time.wDay) != 3) return false;
		if (bEndOfDay) { time.wHour = 23; time.wMinute = 59; time.wSecond = 59; }
		FILETIME local, utc;
		if (!::SystemTimeToFileTime(&time, &local) || !::LocalFileTimeToFileTime(&local, &utc)) return false;
		nResult = ((__int64)utc.dwHighDateTime << 32) | utc.dwLowDateTime;
		return true;
	};
	if (!query.From.IsEmpty()) ParseDate(query.From, false, nFrom);
	if (!query.To.IsEmpty()) ParseDate(query.To, true, nTo);
	int nStart = 0;
	bool bNeedsProperties = !tags.empty() || nMinStars > 0 || nFrom != 0 || nTo != 0;

	// the file endings Lucid Viewer reads
	std::vector<CString> endings;
	CString sEndings = CFileList::GetSupportedFileEndings();
	nStart = 0;
	CString sEnding = sEndings.Tokenize(_T(";"), nStart);
	while (nStart >= 0) {
		sEnding.TrimLeft(_T("*"));
		sEnding.MakeLower();
		if (!sEnding.IsEmpty()) endings.push_back(sEnding);
		sEnding = sEndings.Tokenize(_T(";"), nStart);
	}

	HCURSOR hOldCursor = ::SetCursor(::LoadCursor(NULL, IDC_WAIT));
	std::vector<CString> results;
	std::vector<CString> folders;
	folders.push_back(sFolder);
	int nScanned = 0;
	bool bCancelled = false;
	while (!folders.empty() && !bCancelled) {
		CString sCurrentFolder = folders.back();
		folders.pop_back();
		WIN32_FIND_DATA findData;
		HANDLE hFind = ::FindFirstFile(sCurrentFolder + _T("\\*"), &findData);
		if (hFind == INVALID_HANDLE_VALUE) continue;
		do {
			if (_tcscmp(findData.cFileName, _T(".")) == 0 || _tcscmp(findData.cFileName, _T("..")) == 0) continue;
			if ((findData.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0) continue;
			CString sPath = sCurrentFolder + _T("\\") + findData.cFileName;
			if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
				if ((findData.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0) folders.push_back(sPath);
				continue;
			}
			LPCTSTR sDot = _tcsrchr(findData.cFileName, _T('.'));
			if (sDot == NULL) continue;
			CString sFileEnding(sDot);
			sFileEnding.MakeLower();
			bool bImage = false;
			for (const CString& sKnown : endings) bImage |= sKnown == sFileEnding;
			if (!bImage) continue;
			if (++nScanned % 200 == 0) {
				CString sProgress;
				sProgress.Format(CNLS::GetString(_T("Searching... %d images checked, %d found (Esc cancels)")), nScanned, (int)results.size());
				m_pChrome->ShowMessage(sProgress);
				m_pChrome->Paint();
				bCancelled = (::GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
				if (bCancelled) break;
			}
			CString sLowerName(findData.cFileName);
			sLowerName.MakeLower();
			bool bMatch = true;
			for (const CString& sWord : words) bMatch &= sLowerName.Find(sWord) >= 0;
			if (bMatch && bNeedsProperties) {
				FILETIME lastWrite = findData.ftLastWriteTime;
				CFileDesc file(sPath, &lastWrite, &findData.ftCreationTime, 0);
				if (nMinStars > 0) bMatch &= file.GetRating() >= nMinStars;
				for (const CString& sTag : tags) bMatch = bMatch && file.HasKeyword(sTag);
				if (bMatch && (nFrom != 0 || nTo != 0)) {
					__int64 nDate = file.GetDateTaken();
					bMatch = (nFrom == 0 || nDate >= nFrom) && (nTo == 0 || nDate <= nTo);
				}
			}
			if (bMatch) results.push_back(sPath);
		} while (::FindNextFile(hFind, &findData));
		::FindClose(hFind);
	}
	::SetCursor(hOldCursor);
	if (results.empty()) {
		m_pChrome->ShowMessage(CNLS::GetString(bCancelled ? _T("Search cancelled") : _T("No photo found")));
		return;
	}
	// the results are a list of their own (slideshow list file), shown as thumbnails
	TCHAR sTempPath[MAX_PATH + 1] = { 0 };
	::GetTempPath(MAX_PATH, sTempPath);
	CString sListFile = CString(sTempPath) + _T("LucidViewer search results.txt");
	FILE* pFile = NULL;
	if (_tfopen_s(&pFile, sListFile, _T("wb")) != 0 || pFile == NULL) return;
	const wchar_t bom = 0xFEFF;
	fwrite(&bom, sizeof(wchar_t), 1, pFile);
	for (const CString& sResult : results) {
		fwrite((LPCWSTR)sResult, sizeof(wchar_t), sResult.GetLength(), pFile);
		fwrite(L"\r\n", sizeof(wchar_t), 2, pFile);
	}
	fclose(pFile);
	OpenFile(sListFile, false);
	ShowFolderGrid(true);
	CString sMessage;
	sMessage.Format(CNLS::GetString(_T("%d photos found")), (int)results.size());
	m_pChrome->ShowMessage(sMessage);
}

LRESULT CMainDlg::OnGesture(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& bHandled) {
	GESTUREINFO info = { 0 };
	info.cbSize = sizeof(info);
	if (!::GetGestureInfo((HGESTUREINFO)lParam, &info)) {
		bHandled = FALSE;
		return 0;
	}
	if (m_pCurrentImage == NULL || IsStartScreenActive() || IsFolderGridActive() || m_bZoomMode) {
		bHandled = FALSE;
		return 0;
	}
	if (info.dwID == GID_PAN) {
		POINT pt = { info.ptsLocation.x, info.ptsLocation.y };
		if ((info.dwFlags & GF_BEGIN) != 0 || !m_bGesturePanActive) {
			m_ptGesturePanLast = pt;
			m_bGesturePanActive = true;
		} else {
			int dx = pt.x - m_ptGesturePanLast.x;
			int dy = pt.y - m_ptGesturePanLast.y;
			m_ptGesturePanLast = pt;
			if (dx != 0 || dy != 0) PerformPan(dx, dy, false);
		}
		if ((info.dwFlags & GF_END) != 0) {
			m_bGesturePanActive = false;
		}
		::CloseGestureInfoHandle((HGESTUREINFO)lParam);
		return 0;
	}
	if (info.dwID != GID_ZOOM) {
		bHandled = FALSE; // DefWindowProc closes the gesture handle
		return 0;
	}
	// two fingers: ullArguments is the distance between them, the zoom follows its change around the center of the fingers
	DWORD nDistance = (DWORD)info.ullArguments;
	if ((info.dwFlags & GF_BEGIN) != 0 || m_nGestureStartDistance == 0) {
		m_nGestureStartDistance = nDistance;
		m_dGestureStartZoom = m_dZoom;
	} else if (nDistance > 0) {
		POINT center = { info.ptsLocation.x, info.ptsLocation.y };
		ScreenToClient(&center);
		m_nMouseX = center.x;
		m_nMouseY = center.y;
		PerformZoom(m_dGestureStartZoom * nDistance / m_nGestureStartDistance, false, true, false);
	}
	if ((info.dwFlags & GF_END) != 0) {
		m_nGestureStartDistance = 0;
	}
	::CloseGestureInfoHandle((HGESTUREINFO)lParam);
	return 0;
}

LRESULT CMainDlg::OnUpdateChecked(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& /*bHandled*/) {
	m_bUpdateCheckRunning = false;
	CString* pVersion = (CString*)lParam;
	if (pVersion == NULL) return 0;
	CString sLatest = *pVersion;
	delete pVersion;
	CString sCurrent(APP_VERSION);
	if (sLatest.IsEmpty()) {
		::MessageBox(m_hWnd, CNLS::GetString(_T("The latest version could not be found. Please check the internet connection.")),
			_T(APP_TITLE), MB_OK | MB_ICONWARNING);
	} else if (UpdateCheck::CompareVersions(sLatest, sCurrent) > 0) {
		// offline version: never reached (no update check), and no web page is opened from here
	} else {
		CString sText;
		sText.Format(CNLS::GetString(_T("You have the latest version (%s).")), (LPCTSTR)sCurrent);
		::MessageBox(m_hWnd, sText, _T(APP_TITLE), MB_OK | MB_ICONINFORMATION);
	}
	return 0;
}

void CMainDlg::OpenFolderWithDialog() {
	CString sFolder = PickFolder(m_hWnd, NULL, NULL);
	if (!sFolder.IsEmpty()) {
		sFolder += _T("\\");
		OpenFile(sFolder, m_pCurrentImage == NULL);
	}
}

void CMainDlg::Redo() {
	if (m_redoStack.empty()) {
		m_pChrome->ShowMessage(CNLS::GetString(_T("Nothing to redo")));
		return;
	}
	CUndoEntry entry = m_redoStack.back();
	m_redoStack.pop_back();
	m_bUndoing = true;
	if (entry.Kind == UNDO_EDIT && m_pCurrentImage != NULL) {
		CUndoEntry undo = entry;
		CaptureState(undo.State, entry.State.Pixels != NULL);
		RestoreState(entry.State);
		m_undoStack.push_back(undo);
	} else if (entry.Kind == UNDO_RATING) {
		if (entry.File.CompareNoCase(CurrentFileName(false)) != 0) OpenFile(entry.File, false);
		if (entry.File.CompareNoCase(CurrentFileName(false)) == 0) {
			CUndoEntry undo = entry;
			undo.Rating = GetRating();
			SetRating(entry.Rating);
			m_undoStack.push_back(undo);
		}
	} else if (entry.Kind == UNDO_FILE) {
		SwapFileData(entry, true);
	} else if (entry.Kind == UNDO_MOVE) {
		if (MoveImageFile(entry.File, entry.Target)) {
			m_undoStack.push_back(entry);
		}
	}
	m_bUndoing = false;
	m_pChrome->ShowMessage(CNLS::GetString(_T("Redone")));
	m_pChrome->Paint();
}

///////////////////////////////////////////////////////////////////////////////////
// Settings changed in the settings window
///////////////////////////////////////////////////////////////////////////////////

// the screenshot tool in the notification area runs in its own process: it is started again to use new settings
static void RestartScreenshotTray() {
	HWND hTray = ::FindWindow(_T("LucidViewerScreenshotTray"), NULL);
	if (hTray != NULL) {
		// the new screenshot tool waits until the old one (its own process) has ended
		DWORD nTrayProcessId = 0;
		::GetWindowThreadProcessId(hTray, &nTrayProcessId);
		::PostMessage(hTray, WM_CLOSE, 0, 0);
		Helpers::StartThisProgram(_T("/tray"), nTrayProcessId);
	}
}

void CMainDlg::ApplyThemeChange() {
	DarkUI::RefreshTheme();
	m_pChrome->ApplyTheme(true);
	m_pChrome->Paint();
	Invalidate(FALSE);
	Studio::NotifyThemeChanged();  // open editor and collage windows
	RestartScreenshotTray();       // editors opened from a screenshot
}

void CMainDlg::ApplyChangedSettings(const std::vector<CString>& changedKeys, bool bKeyMapChanged) {
	// settings that are applied at once, the others are read at the start of Lucid Viewer
	static LPCTSTR liveKeys[] = { _T("ShowToolbar"), _T("ShowStatusBar"), _T("ShowSidePanel"), _T("ShowFilmstrip"), _T("SidePanelCollapsed"),
		_T("SidePanelTab"), _T("ChromeTheme"), _T("UseSystemAccentColor"), _T("AccentColor"), _T("BackgroundTone"), _T("CompactToolbar"), _T("ClassicUI"), _T("SidePanelWidth"), _T("Language"), _T("OcrLanguage"), _T("ScreenshotFolder"), _T("ScreenshotHotkey"),
		_T("ScreenshotTextHotkey"), _T("ConvertCustomPresets"), _T("ConvertOutputFolder"), _T("JPEGSaveQuality"), _T("WEBPSaveQuality"),
		_T("DeleteConfirmation"), _T("AllowFileDeletion") };
	auto Changed = [&](LPCTSTR sKey) {
		for (const CString& sChanged : changedKeys) if (sChanged.CompareNoCase(sKey) == 0) return true;
		return false;
	};
	CString sOldLanguage = CSettingsProvider::This().Language();
	CSettingsProvider::Reload();
	CSettingsProvider& sp = CSettingsProvider::This();

	if (Changed(_T("Language")) || sOldLanguage.CompareNoCase(sp.Language()) != 0) {
		CNLS::ClearStringTable();
		CNLS::ReadStringTable(CNLS::GetStringTableFileName(sp.Language()));
	}
	Ocr::SetPreferredLanguage(sp.OcrLanguage());
	if (Changed(_T("ConvertCustomPresets")) || Changed(_T("ConvertOutputFolder"))) {
		Converter::ReloadPresets();
		if (Converter::IsExplorerMenuRegistered()) Converter::RegisterExplorerMenu();
	}
	if (Changed(_T("ScreenshotHotkey")) || Changed(_T("ScreenshotTextHotkey")) || Changed(_T("ScreenshotFolder")) || Changed(_T("OcrLanguage")) || Changed(_T("Language")) ||
		Changed(_T("ChromeTheme")) || Changed(_T("AccentColor")) || Changed(_T("BackgroundTone"))) {
		RestartScreenshotTray();
	}
	if (Changed(_T("ChromeTheme")) || Changed(_T("AccentColor")) || Changed(_T("BackgroundTone")) || Changed(_T("UseSystemAccentColor"))) {
		DarkUI::RefreshTheme();
		Studio::NotifyThemeChanged();
	}
	if (bKeyMapChanged) {
		delete m_pKeyMap;
		m_pKeyMap = new CKeyMap();
	}
	m_pChrome->ApplySettings();
	Invalidate(FALSE);

	CString sRestartKeys;
	for (const CString& sKey : changedKeys) {
		bool bLive = false;
		for (LPCTSTR sLive : liveKeys) if (sKey.CompareNoCase(sLive) == 0) bLive = true;
		if (!bLive) sRestartKeys += (sRestartKeys.IsEmpty() ? _T("") : _T(", ")) + sKey;
	}
	if (!sRestartKeys.IsEmpty()) {
		CString sQuestion;
		sQuestion.Format(CNLS::GetString(_T("The settings were applied. These take effect after a restart of Lucid Viewer: %s. Restart now?")), (LPCTSTR)sRestartKeys);
		if (IDYES == ::MessageBox(m_hWnd, sQuestion, CNLS::GetString(_T("Settings")), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2)) {
			SettingsEditor::Restart(m_hWnd, CurrentFileName(false));
		}
	} else {
		m_pChrome->ShowMessage(CNLS::GetString(_T("The settings were applied.")));
	}
}

// Opens the current image in the Lucid Viewer editor (Studio). The editor saves to new files, the viewer is not changed.
void CMainDlg::OpenInStudio() {
	std::vector<uint32_t> pixels;
	int nWidth = 0, nHeight = 0;
	if (m_pCurrentImage != NULL && m_pCurrentImage->OriginalPixels() != NULL) {
		nWidth = m_pCurrentImage->OrigWidth();
		nHeight = m_pCurrentImage->OrigHeight();
		int nChannels = m_pCurrentImage->OriginalChannels();
		const uint8* pSrc = (const uint8*)m_pCurrentImage->OriginalPixels();
		pixels.resize((size_t)nWidth * nHeight);
		bool bAnyAlpha = false;
		if (nChannels == 4) {
			for (size_t i = 0; i < pixels.size(); i++) {
				pixels[i] = ((const uint32_t*)pSrc)[i];
				if (pixels[i] >> 24) bAnyAlpha = true;
			}
			if (!bAnyAlpha) for (uint32_t& c : pixels) c |= 0xFF000000;
		} else {
			// 3 channels: rows padded to 4 bytes
			int nStride = ((nWidth * 3) + 3) & ~3;
			for (int y = 0; y < nHeight; y++) {
				const uint8* pRow = pSrc + (size_t)y * nStride;
				for (int x = 0; x < nWidth; x++) {
					pixels[(size_t)y * nWidth + x] = 0xFF000000 | ((uint32_t)pRow[x * 3 + 2] << 16) | ((uint32_t)pRow[x * 3 + 1] << 8) | pRow[x * 3];
				}
			}
		}
	}
	CString sTitle;
	if (m_pFileList != NULL && m_pFileList->Current() != NULL && m_pCurrentImage != NULL && !m_pCurrentImage->IsClipboardImage()) {
		sTitle = m_pFileList->Current();
		sTitle = sTitle.Mid(sTitle.ReverseFind(_T('\\')) + 1);
	}
	Studio::RunEditor(m_hWnd, pixels.empty() ? NULL : pixels.data(), nWidth, nHeight, std::wstring((LPCTSTR)sTitle));
	Invalidate(FALSE);
}
