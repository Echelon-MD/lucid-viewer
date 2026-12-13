#include "StdAfx.h"
#include <shobjidl.h>
#include <commctrl.h>
#include <vector>
#include "resource.h"
#include "HelpersGUI.h"
#include "NLS.h"
#include "ProcessParams.h"
#include "KeyMap.h"
#include "SettingsProvider.h"

static void AddFlagText(CString& sText, LPCTSTR sFlagText, bool bFlag) {
	sText += sFlagText;
	sText += bFlag ? CNLS::GetString(_T("on")) : CNLS::GetString(_T("off"));
	sText += _T('\n');
}

// Creates a font from the INI file description:
// "Font face" fontSizePoints [bold]
// Returns NULL if default font shall be used
static HFONT CreateFontFromINIDescription(HDC dc, LPCTSTR sIniFileDescription)
{
	CString sIniDesc(sIniFileDescription);
	sIniDesc.TrimLeft(); sIniDesc.TrimRight();

	CString sFontName;
	float fFontSize = 9.0f;
	bool isBold = false;
	if (sIniDesc.CompareNoCase(_T("default")) != 0) {
		if (sIniDesc.Find(_T(' ')) == -1) {
			sIniDesc.TrimLeft(_T('"')); sIniDesc.TrimRight(_T('"'));
			sFontName = sIniDesc;
		} else {
			TCHAR delimiter = (sIniDesc.GetAt(0) == _T('"')) ? _T('"') : _T(' ');
			sIniDesc.TrimLeft(_T('"'));
			if (delimiter != _T('"') && sIniDesc.FindOneOf(_T("0123456789")) == -1) {
				sFontName = sIniDesc;
			} else {
				int indexEndOfFilename = sIniDesc.Find(delimiter);
				if (indexEndOfFilename < 0) {
					sFontName = sIniDesc;
				} else {
					sFontName =  sIniDesc.Left(indexEndOfFilename);
					sIniDesc = sIniDesc.Mid(indexEndOfFilename + 1);
					fFontSize = (float)_ttof(sIniDesc);
					if (fFontSize <= 0.0)
						fFontSize = 9.0;
					fFontSize = max(7.0f, min(30.0f, fFontSize));
					isBold = sIniDesc.Find(_T("bold")) != -1;
				}
			}
		}
	}

	if (sFontName.IsEmpty())
		return (HFONT)NULL;

	int nHeight = - (int)(0.5f + fFontSize * ::GetDeviceCaps(dc, LOGPIXELSY) / 72);
	return ::CreateFont(nHeight, 0, 0, 0, isBold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_OUTLINE_PRECIS,
			CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, VARIABLE_PITCH, sFontName);
}

static bool CreateCommandsMenu(HMENU hMenu, std::list<CUserCommand*> & commandList, int firstCommandId) {
	bool hasItems = false;
	int count = 0;
	std::list<CUserCommand*>::iterator iter;
	::DeleteMenu(hMenu, 0, MF_BYPOSITION);
	for (iter = commandList.begin( ); iter != commandList.end( ); iter++ ) {
		LPCTSTR menuItemText = (*iter)->MenuItemText();
		if (menuItemText != NULL) {
			hasItems = true;
			CString itemText(menuItemText);
			CString shortcutKey = CKeyMap::GetShortcutKey((*iter)->GetKeyCode());
			if (!shortcutKey.IsEmpty()) {
				itemText += _T('\t');
				itemText += shortcutKey;
			}
			::AppendMenu(hMenu, MF_ENABLED | MF_STRING, (UINT_PTR)(firstCommandId + count), itemText);
			count++;
		}
	}
	return hasItems;
}

CUserCommand* FindCommand(int index, std::list<CUserCommand*> & commandList) {
	int count = 0;
	std::list<CUserCommand*>::iterator iter;
	for (iter = commandList.begin( ); iter != commandList.end( ); iter++ ) {
		LPCTSTR menuItemText = (*iter)->MenuItemText();
		if (menuItemText != NULL) {
			if (count == index) {
				return *iter;
			}
			count++;
		}
	}
	return NULL;
}

namespace HelpersGUI {

	float ScreenScaling = -1.0f;

	HFONT DefaultGUIFont = NULL;
	HFONT SystemFont = NULL;
	HFONT DefaultFileNameFont = NULL;

	void SetScreenScalingForDpi(UINT nDpi) {
		if (nDpi < 48 || nDpi > 960) return;
		ScreenScaling = nDpi / 96.0f;
		HFONT hStock = (HFONT)::GetStockObject(DEFAULT_GUI_FONT);
		if (DefaultGUIFont != NULL && DefaultGUIFont != hStock) { ::DeleteObject(DefaultGUIFont); }
		DefaultGUIFont = NULL;
		if (SystemFont != NULL) { ::DeleteObject(SystemFont); SystemFont = NULL; }
		if (DefaultFileNameFont != NULL) { ::DeleteObject(DefaultFileNameFont); DefaultFileNameFont = NULL; }
	}

	int ScaleToScreen(int value)
	{
		return (int)(value * ScreenScaling + 0.5f);
	}

	HFONT CreateBoldFontOfSelectedFont(CDC & dc) {
		TCHAR buff[LF_FACESIZE];
		if (::GetTextFace(dc, LF_FACESIZE, buff) != 0) {
			TEXTMETRIC textMetrics;
			::GetTextMetrics(dc, &textMetrics);
			LOGFONT logFont{ 0 };
			logFont.lfHeight = textMetrics.tmHeight;
			logFont.lfWeight = FW_BOLD;
			_tcsncpy_s(logFont.lfFaceName, LF_FACESIZE, buff, LF_FACESIZE);  
			return ::CreateFontIndirect(&logFont);
		}
		return NULL;
	}

	void SelectDefaultGUIFont(HDC dc) {
		if (DefaultGUIFont == NULL) {
			DefaultGUIFont = CreateFontFromINIDescription(dc, CSettingsProvider::This().DefaultGUIFont());
			if (DefaultGUIFont == NULL)
				DefaultGUIFont = (HFONT)::GetStockObject(DEFAULT_GUI_FONT);
		}
		::SelectObject(dc, DefaultGUIFont);
	}

	void SelectDefaultSystemFont(HDC dc) {
		if (SystemFont == NULL) {
			SystemFont = CreateFontFromINIDescription(dc, _T("\"Arial\" 12.0 bold"));
		}
		::SelectObject(dc, SystemFont);
	}

	void SelectDefaultFileNameFont(HDC dc) {
		if (DefaultFileNameFont == NULL) {
			DefaultFileNameFont = CreateFontFromINIDescription(dc, CSettingsProvider::This().FileNameFont());
			if (DefaultFileNameFont == NULL)
				DefaultFileNameFont = CreateFontFromINIDescription(dc, _T("\"Arial\" 10.0 bold"));
		}
		::SelectObject(dc, DefaultFileNameFont);
	}

	void TranslateMenuStrings(HMENU hMenu, CKeyMap* pKeyMap) {
		int nMenuItemCount = ::GetMenuItemCount(hMenu);
		for (int i = 0; i < nMenuItemCount; i++) {
			const int TEXT_BUFF_LEN = 128;
			TCHAR menuText[TEXT_BUFF_LEN];
			::GetMenuString(hMenu, i, (LPTSTR)&menuText, TEXT_BUFF_LEN, MF_BYPOSITION);
			menuText[TEXT_BUFF_LEN-1] = 0;
			TCHAR* pTab = _tcschr(menuText, _T('\t'));
			if (pTab != NULL) {
				*pTab = 0;
				pTab++;
			}
			CString sKeyDesc;
			if (pKeyMap != NULL) {
				int nMenuItemId = ::GetMenuItemID(hMenu, i);
				sKeyDesc = pKeyMap->GetKeyStringForCommand(nMenuItemId);
			}
			CString sNewMenuText = CNLS::GetString(menuText);
			if (sNewMenuText != menuText || !sKeyDesc.IsEmpty() || pTab != NULL) {
				if (pTab != NULL && pTab[0] != 0) {
					sNewMenuText += _T('\t');
					if (pTab[0] == _T('0') && pTab[1] == _T('x')) {
						// These hexadecimal mappings force to use the shortcut for the given command id
						// instead of the shortcut of the menu item command id.
						int nCommand;
						_stscanf(pTab, _T("%x"), &nCommand);
						if (nCommand == 0xFFFF) {
							// Exit Lucid Viewer is special
							CString shortCutExit = pKeyMap->GetKeyStringForCommand(0xFF);
							if (shortCutExit.IsEmpty()) {
								shortCutExit = pKeyMap->GetKeyStringForCommand(IDM_EXIT);
							}
							sNewMenuText += shortCutExit;
						} else {
							sNewMenuText += pKeyMap->GetKeyStringForCommand(nCommand);
						}
					} else {
						// if the text after the \t is not a hex code, append it translated
						sNewMenuText += CNLS::GetString(pTab);
					}
				} else if (!sKeyDesc.IsEmpty()) {
					sNewMenuText += _T('\t');
					sNewMenuText += sKeyDesc;
				}
				MENUITEMINFO menuInfo{ 0 };
				menuInfo.cbSize = sizeof(MENUITEMINFO);
				menuInfo.fMask = MIIM_STRING;
				menuInfo.dwTypeData = (LPTSTR)(LPCTSTR)sNewMenuText;
				::SetMenuItemInfo(hMenu, i, TRUE, &menuInfo);
			}

			HMENU hSubMenu = ::GetSubMenu(hMenu, i);
			if (hSubMenu != NULL) {
				TranslateMenuStrings(hSubMenu, pKeyMap);
			}
		}
	}

	void DrawTextBordered(CDC& dc, LPCTSTR sText, const CRect& rect, UINT nFormat) {
		COLORREF oldColor = dc.SetTextColor(RGB(0, 0, 0));
		CRect textRect = rect;
		textRect.InflateRect(-1, -1);
		textRect.OffsetRect(-1, 0); dc.DrawText(sText, -1, &textRect, nFormat | DT_NOPREFIX);
		textRect.OffsetRect(2, 0); dc.DrawText(sText, -1, &textRect, nFormat | DT_NOPREFIX);
		textRect.OffsetRect(-1, -1); dc.DrawText(sText, -1, &textRect, nFormat | DT_NOPREFIX);
		textRect.OffsetRect(0, 2); dc.DrawText(sText, -1, &textRect, nFormat | DT_NOPREFIX);
		textRect.OffsetRect(0, -1);
		dc.SetTextColor(oldColor);
		dc.DrawText(sText, -1, &textRect, nFormat | DT_NOPREFIX);
	}

	void DrawRectangle(CDC & dc, const CRect& rect) {
		dc.Rectangle(rect);
		if (HelpersGUI::ScreenScaling >= 2) {
			CRect copy(rect);
			copy.DeflateRect(1, 1);
			dc.Rectangle(copy);
		}
	}

	CPoint DrawDIB32bppWithBlackBorders(CDC& dc, BITMAPINFO& bmInfo, void* pDIBData, HBRUSH backBrush, const CRect& targetArea, CSize dibSize, CPoint offset) {
		memset(&bmInfo, 0, sizeof(BITMAPINFO));
		bmInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		bmInfo.bmiHeader.biWidth = dibSize.cx;
		bmInfo.bmiHeader.biHeight = -dibSize.cy;
		bmInfo.bmiHeader.biPlanes = 1;
		bmInfo.bmiHeader.biBitCount = 32;
		bmInfo.bmiHeader.biCompression = BI_RGB;
		int xDest = (targetArea.Width() - dibSize.cx) / 2 + offset.x;
		int yDest = (targetArea.Height() - dibSize.cy) / 2 + offset.y;

		// remaining client area is painted black
		if (xDest > 0) {
			CRect r(0, 0, xDest, targetArea.Height());
			dc.FillRect(&r, backBrush);
		}
		if (xDest + dibSize.cx < targetArea.Width()) {
			CRect r(xDest + dibSize.cx, 0, targetArea.Width(), targetArea.Height());
			dc.FillRect(&r, backBrush);
		}
		if (yDest > 0) {
			CRect r(xDest, 0, xDest + dibSize.cx, yDest);
			dc.FillRect(&r, backBrush);
		}
		if (yDest + dibSize.cy < targetArea.Height()) {
			CRect r(xDest, yDest + dibSize.cy, xDest + dibSize.cx, targetArea.Height());
			dc.FillRect(&r, backBrush);
		}

		dc.SetDIBitsToDevice(xDest, yDest, dibSize.cx, dibSize.cy, 0, 0, 0, dibSize.cy, pDIBData, 
			&bmInfo, DIB_RGB_COLORS);

		return CPoint(xDest, yDest);
	}

	CString GetINIFileSaveConfirmationText(const CImageProcessingParams& procParams, 
		EProcessingFlags eProcFlags, Helpers::ENavigationMode eNavigationMode, Helpers::ESorting eFileSorting, bool isSortedAscending,
		Helpers::EAutoZoomMode eAutoZoomMode,
		bool bShowNavPanel, bool bShowFileName, bool bShowFileInfo,
		Helpers::ETransitionEffect eSlideShowTransitionEffect) {

		const int BUFF_SIZE = 256;
		TCHAR buff[BUFF_SIZE];
		CString sText = CString(CNLS::GetString(_T("Do you really want to save the following parameters as default to the INI file"))) + _T('\n') +
			Helpers::AppDataPath() + CSettingsProvider::This().GetINIFileTitle() + _T(" ?\n\n");
		_stprintf_s(buff, BUFF_SIZE, CString(CNLS::GetString(_T("Contrast"))) + _T(": %.2f\n"), procParams.Contrast);
		sText += buff;
		_stprintf_s(buff, BUFF_SIZE, CString(CNLS::GetString(_T("Brightness"))) + _T(": %.2f\n"), procParams.Gamma);
		sText += buff;
		_stprintf_s(buff, BUFF_SIZE, CString(CNLS::GetString(_T("Saturation"))) + _T(": %.2f\n"), procParams.Saturation);
		sText += buff;
		_stprintf_s(buff, BUFF_SIZE, CString(CNLS::GetString(_T("Sharpen"))) + _T(": %.2f\n"), procParams.Sharpen);
		sText += buff;
		_stprintf_s(buff, BUFF_SIZE, CString(CNLS::GetString(_T("Cyan-Red"))) + _T(": %.2f\n"), procParams.CyanRed);
		sText += buff;
		_stprintf_s(buff, BUFF_SIZE, CString(CNLS::GetString(_T("Magenta-Green"))) + _T(": %.2f\n"), procParams.MagentaGreen);
		sText += buff;
		_stprintf_s(buff, BUFF_SIZE, CString(CNLS::GetString(_T("Yellow-Blue"))) + _T(": %.2f\n"), procParams.YellowBlue);
		sText += buff;
		if (GetProcessingFlag(eProcFlags, PFLAG_LDC)) {
			_stprintf_s(buff, BUFF_SIZE, CString(CNLS::GetString(_T("Lighten Shadows"))) + _T(": %.2f\n"), procParams.LightenShadows);
			sText += buff;
			_stprintf_s(buff, BUFF_SIZE, CString(CNLS::GetString(_T("Darken Highlights"))) + _T(": %.2f\n"), procParams.DarkenHighlights);
			sText += buff;
			_stprintf_s(buff, BUFF_SIZE, CString(CNLS::GetString(_T("Deep Shadows"))) + _T(": %.2f\n"), procParams.LightenShadowSteepness);
			sText += buff;
		}
		AddFlagText(sText, CNLS::GetString(_T("Auto contrast and color correction")) + CString(_T(": ")), GetProcessingFlag(eProcFlags, PFLAG_AutoContrast));
		AddFlagText(sText, CNLS::GetString(_T("Local density correction")) + CString(_T(": ")), GetProcessingFlag(eProcFlags, PFLAG_LDC));
		AddFlagText(sText, CNLS::GetString(_T("High quality resampling")) + CString(_T(": ")), GetProcessingFlag(eProcFlags, PFLAG_HighQualityResampling));
		AddFlagText(sText, CNLS::GetString(_T("Keep parameters")) + CString(_T(": ")), GetProcessingFlag(eProcFlags, PFLAG_KeepParams));
		sText += CNLS::GetString(_T("Navigation")); sText += _T(": ");
		if (eNavigationMode == Helpers::NM_LoopSameDirectoryLevel) {
			sText += CNLS::GetString(_T("Loop siblings"));
		}
		else if (eNavigationMode == Helpers::NM_LoopSubDirectories) {
			sText += CNLS::GetString(_T("Loop recursively"));
		}
		else if (eNavigationMode == Helpers::NM_LoopDirectory) {
			sText += CNLS::GetString(_T("Loop folder"));
		}
		sText += _T("\n");
		sText += CNLS::GetString(_T("Order files by")); sText += _T(": ");
		if (eFileSorting == Helpers::FS_CreationTime) {
			sText += CNLS::GetString(_T("Creation date/time"));
		} else if (eFileSorting == Helpers::FS_LastModTime) {
			sText += CNLS::GetString(_T("Last modification date/time"));
		}  else if (eFileSorting == Helpers::FS_FileSize) {
			sText += CNLS::GetString(_T("File size"));
		}  else if (eFileSorting == Helpers::FS_Rating) {
			sText += CNLS::GetString(_T("Star rating"));
		}  else if (eFileSorting == Helpers::FS_DateTaken) {
			sText += CNLS::GetString(_T("Date taken"));
		}else if (eFileSorting == Helpers::FS_Random) {
			sText += CNLS::GetString(_T("Random"));
		} else {
			sText += CNLS::GetString(_T("File name"));
		}
		if (eFileSorting != Helpers::FS_Random) {
			sText += _T(", ");
			sText += isSortedAscending ? CNLS::GetString(_T("Ascending")) : CNLS::GetString(_T("Descending"));
		}
		sText += _T("\n");
		sText += CNLS::GetString(_T("Auto zoom mode")); sText += _T(": ");
		if (eAutoZoomMode == Helpers::ZM_FillScreen) {
			sText += CNLS::GetString(_T("Fill with crop"));
		} else if (eAutoZoomMode == Helpers::ZM_FillScreenNoZoom) {
			sText += CNLS::GetString(_T("Fill with crop (no zoom)"));
		} else if (eAutoZoomMode == Helpers::ZM_FitToScreen) {
			sText += CNLS::GetString(_T("Fit to screen"));
		} else {
			sText += CNLS::GetString(_T("Fit to screen (no zoom)"));
		}
		sText += _T("\n");
		sText += CNLS::GetString(_T("Show navigation panel")); sText += _T(": ");
		sText += bShowNavPanel ? CNLS::GetString(_T("yes")) : CNLS::GetString(_T("no"));
		sText += _T("\n");
		AddFlagText(sText, CString(CNLS::GetString(_T("Show filename"))) + _T(": "), bShowFileName);
		AddFlagText(sText, CString(CNLS::GetString(_T("Show picture info (EXIF)"))) + _T(": "), bShowFileInfo);
		
		sText += CNLS::GetString(_T("Slideshow")); sText += _T(" > ");
		sText += CNLS::GetString(_T("Transition Effect")); sText += _T(": ");
		switch (eSlideShowTransitionEffect)
		{
			case Helpers::TE_None:
				sText += CNLS::GetString(_T("None"));
				break;
			case Helpers::TE_Blend:
				sText += CNLS::GetString(_T("Blend"));
				break;
			case Helpers::TE_SlideRL:
				sText += CNLS::GetString(_T("Slide from right"));
				break;
			case Helpers::TE_SlideLR:
				sText += CNLS::GetString(_T("Slide from left"));
				break;
			case Helpers::TE_SlideTB:
				sText += CNLS::GetString(_T("Slide from top"));
				break;
			case Helpers::TE_SlideBT:
				sText += CNLS::GetString(_T("Slide from bottom"));
				break;
			case Helpers::TE_RollRL:
				sText += CNLS::GetString(_T("Roll from right"));
				break;
			case Helpers::TE_RollLR:
				sText += CNLS::GetString(_T("Roll from left"));
				break;
			case Helpers::TE_RollTB:
				sText += CNLS::GetString(_T("Roll from top"));
				break;
			case Helpers::TE_RollBT:
				sText += CNLS::GetString(_T("Roll from bottom"));
				break;
			case Helpers::TE_ScrollRL:
				sText += CNLS::GetString(_T("Scroll from right"));
				break;
			case Helpers::TE_ScrollLR:
				sText += CNLS::GetString(_T("Scroll from left"));
				break;
			case Helpers::TE_ScrollTB:
				sText += CNLS::GetString(_T("Scroll from top"));
				break;
			case Helpers::TE_ScrollBT:
				sText += CNLS::GetString(_T("Scroll from bottom"));
				break;
		}

		sText += _T("\n\n");
		sText += CNLS::GetString(_T("These values will override the values from the INI file located in the program folder of Lucid Viewer!"));

		return sText;
	}

	void DrawImageLoadErrorText(CDC& dc, const CRect& clientRect, LPCTSTR sFailedFileName, int nFileLoadError, int nLoadErrorDetail) {
		bool bOutOfMemory = nLoadErrorDetail & FileLoad_OutOfMemory;
		bool bExceptionError = nLoadErrorDetail & FileLoad_ExceptionError;

		const int BUF_LEN = 512;
		TCHAR buff[BUF_LEN];
		buff[0] = 0;
		CRect rectText(0, clientRect.Height()/2 - HelpersGUI::ScaleToScreen(40), clientRect.Width(), clientRect.Height());
		switch (nFileLoadError) {
			case FileLoad_PasteFromClipboardFailed:
				_tcsncpy_s(buff, BUF_LEN, CNLS::GetString(_T("Pasting image from clipboard failed!")), BUF_LEN);
				break;
			case FileLoad_LoadError:
				_stprintf_s(buff, BUF_LEN, CNLS::GetString(_T("The file '%s' could not be read!")), sFailedFileName);
				break;
			case FileLoad_SlideShowListInvalid:
				_stprintf_s(buff, BUF_LEN, CNLS::GetString(_T("The file '%s' does not contain a list of file names!")), sFailedFileName);
				break;
			case FileLoad_NoFilesInDirectory:
				_stprintf_s(buff, BUF_LEN, CString(CNLS::GetString(_T("The directory '%s' does not contain any image files!")))  + _T('\n') +
					CNLS::GetString(_T("Press any key to search the subdirectories for image files.")), sFailedFileName);
				break;
			default:
				return;
		}
		if (bOutOfMemory) {
			_tcscat_s(buff, BUF_LEN, _T("\n"));
			_tcscat_s(buff, BUF_LEN, CString(CNLS::GetString(_T("Reason:"))) + _T(" ") + CNLS::GetString(_T("Not enough memory available")));
		} else if (nFileLoadError == FileLoad_LoadError) {
			LPCTSTR sEnding = _tcsrchr(sFailedFileName, _T('.'));
			if (sEnding != NULL) {
				sEnding += 1;
				if (_tcsicmp(sEnding, _T("JXL")) == 0 ||
					_tcsicmp(sEnding, _T("HEIF")) == 0 ||
					_tcsicmp(sEnding, _T("HEIC")) == 0 ||
					_tcsicmp(sEnding, _T("AVIF")) == 0) {

					if (bExceptionError) {
						_tcscat_s(buff, BUF_LEN, _T("\n"));
						_tcscat_s(buff, BUF_LEN, CNLS::GetString(_T("Decoding this format requires the Microsoft Visual C++ Redistributable.")));
					}
				}
			}
		}
		dc.DrawText(buff, -1, &rectText, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
	}

	CJPEGLosslessTransform::ETransformation CommandIdToLosslessTransformation(int nCommandId) {
		switch (nCommandId) {
			case IDM_ROTATE_90_LOSSLESS:
			case IDM_ROTATE_90_LOSSLESS_CONFIRM:
				return CJPEGLosslessTransform::Rotate90;
			case IDM_ROTATE_270_LOSSLESS:
			case IDM_ROTATE_270_LOSSLESS_CONFIRM:
				return CJPEGLosslessTransform::Rotate270;
			case IDM_ROTATE_180_LOSSLESS:
				return CJPEGLosslessTransform::Rotate180;
			case IDM_MIRROR_H_LOSSLESS:
				return CJPEGLosslessTransform::MirrorH;
			case IDM_MIRROR_V_LOSSLESS:
				return CJPEGLosslessTransform::MirrorV;
			default:
				return (CJPEGLosslessTransform::ETransformation)(-1);
		}
	}

	LPCTSTR LosslessTransformationResultToString(CJPEGLosslessTransform::EResult eResult) {
		switch (eResult) {
		case CJPEGLosslessTransform::ReadFileFailed:
			return CNLS::GetString(_T("Reading the JPEG file from disk failed"));
		case CJPEGLosslessTransform::WriteFileFailed:
			return CNLS::GetString(_T("Writing the resulting JPEG file to disk failed"));
		case CJPEGLosslessTransform::TransformationFailed:
			return CNLS::GetString(_T("Performing the transformation failed"));
		default:
			return _T("");
		}
	}

	bool CreateUserCommandsMenu(HMENU hMenu) {
		return CreateCommandsMenu(hMenu, CSettingsProvider::This().UserCommandList(), IDM_FIRST_USER_CMD);
	}

	bool CreateOpenWithCommandsMenu(HMENU hMenu) {
		return CreateCommandsMenu(hMenu, CSettingsProvider::This().OpenWithCommandList(), IDM_FIRST_OPENWITH_CMD);
	}

	CUserCommand* FindUserCommand(int index) {
		return FindCommand(index, CSettingsProvider::This().UserCommandList());
	}

	CUserCommand* FindOpenWithCommand(int index) {
		return FindCommand(index, CSettingsProvider::This().OpenWithCommandList());
	}

	bool SetMenuTextById(HMENU hMenu, int nMenuId, CString sText) {
		// While ModifyMenu works... it destroys and recreates menu, so it wouldn't preserve any existing properties like disabled or checked...
		// https://stackoverflow.com/questions/6834541/problems-with-cmenumodifymenu
		// ::ModifyMenu(hMenuCropMode, IDM_CROPMODE_5_4, MF_CHECKED | MF_STRING, 0, _T("Test AR")) ... you would have to re-set all the previous properties

		MENUITEMINFO itemInfo{ 0 };
		itemInfo.cbSize = sizeof(MENUITEMINFO);
		itemInfo.fMask = MIIM_STRING;
		itemInfo.dwTypeData = (LPTSTR)(LPCTSTR)sText;
		itemInfo.cch = sText.GetLength();
		return ::SetMenuItemInfo(hMenu, nMenuId, FALSE, &itemInfo);
	}
	bool ShowFileDialog(HWND hWnd, bool bSave, LPCTSTR sFilter, LPCTSTR sDefaultExtension, LPCTSTR sInitialFile,
		LPCTSTR sTitle, int& nFilterIndex, CString& sFileName) {
		// pairs of name and pattern
		std::vector<CString> filterParts;
		CString sFilterString = sFilter;
		int nStart = 0;
		while (nStart < sFilterString.GetLength()) {
			int nEnd = sFilterString.Find(_T('|'), nStart);
			if (nEnd < 0) nEnd = sFilterString.GetLength();
			filterParts.push_back(sFilterString.Mid(nStart, nEnd - nStart));
			nStart = nEnd + 1;
		}
		std::vector<COMDLG_FILTERSPEC> fileTypes;
		for (size_t i = 0; i + 1 < filterParts.size(); i += 2) {
			COMDLG_FILTERSPEC spec = { (LPCWSTR)filterParts[i], (LPCWSTR)filterParts[i + 1] };
			fileTypes.push_back(spec);
		}

		HRESULT hrInit = ::CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
		bool bResult = false;
		IFileDialog* pDialog = NULL;
		if (SUCCEEDED(::CoCreateInstance(bSave ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pDialog)))) {
			DWORD nOptions = 0;
			pDialog->GetOptions(&nOptions);
			nOptions |= FOS_FORCEFILESYSTEM | (bSave ? (FOS_OVERWRITEPROMPT | FOS_NOREADONLYRETURN) : (FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST));
			pDialog->SetOptions(nOptions);
			if (!fileTypes.empty()) {
				pDialog->SetFileTypes((UINT)fileTypes.size(), &fileTypes[0]);
				pDialog->SetFileTypeIndex(max(1, min(nFilterIndex, (int)fileTypes.size())));
			}
			if (sDefaultExtension != NULL && sDefaultExtension[0] != 0) {
				pDialog->SetDefaultExtension(sDefaultExtension[0] == _T('.') ? sDefaultExtension + 1 : sDefaultExtension);
			}
			if (sTitle != NULL) {
				pDialog->SetTitle(sTitle);
			}
			// start in the folder of the initial file, with its name proposed when saving
			if (sInitialFile != NULL && sInitialFile[0] != 0) {
				CString sInitial = sInitialFile;
				DWORD nAttributes = ::GetFileAttributes(sInitial);
				bool bIsFolder = nAttributes != INVALID_FILE_ATTRIBUTES && (nAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
				int nSlash = sInitial.ReverseFind(_T('\\'));
				CString sFolder = bIsFolder ? sInitial : (nSlash > 0 ? sInitial.Left(nSlash) : CString());
				IShellItem* pFolder = NULL;
				typedef HRESULT (WINAPI *SHCreateItemFromParsingNameFn)(PCWSTR, IBindCtx*, REFIID, void**);
				SHCreateItemFromParsingNameFn createItem = (SHCreateItemFromParsingNameFn)::GetProcAddress(::GetModuleHandle(_T("shell32.dll")), "SHCreateItemFromParsingName");
				if (!sFolder.IsEmpty() && createItem != NULL && SUCCEEDED(createItem(sFolder, NULL, IID_IShellItem, (void**)&pFolder))) {
					pDialog->SetFolder(pFolder);
					pFolder->Release();
				}
				if (!bIsFolder) {
					pDialog->SetFileName(nSlash >= 0 ? sInitial.Mid(nSlash + 1) : sInitial);
				}
			}
			if (SUCCEEDED(pDialog->Show(hWnd))) {
				IShellItem* pItem = NULL;
				if (SUCCEEDED(pDialog->GetResult(&pItem))) {
					LPWSTR sPath = NULL;
					if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &sPath))) {
						sFileName = sPath;
						::CoTaskMemFree(sPath);
						UINT nIndex = 1;
						if (SUCCEEDED(pDialog->GetFileTypeIndex(&nIndex))) {
							nFilterIndex = (int)nIndex;
						}
						bResult = true;
					}
					pItem->Release();
				}
			}
			pDialog->Release();
		}
		if (SUCCEEDED(hrInit)) {
			::CoUninitialize();
		}
		return bResult;
	}
}
namespace HelpersGUI {

	void FitDialogToTexts(HWND hDlg) {
		HDC hDC = ::GetDC(hDlg);
		if (hDC == NULL) return;
		double dFactor = 1.0;
		std::vector<HWND> children;
		for (HWND hChild = ::GetWindow(hDlg, GW_CHILD); hChild != NULL; hChild = ::GetWindow(hChild, GW_HWNDNEXT)) {
			children.push_back(hChild);
			if ((::GetWindowLong(hChild, GWL_STYLE) & WS_VISIBLE) == 0) continue;
			int nLength = ::GetWindowTextLength(hChild);
			if (nLength <= 0) continue;
			CString sText;
			::GetWindowText(hChild, sText.GetBuffer(nLength + 1), nLength + 1);
			sText.ReleaseBuffer();
			TCHAR sClass[32] = { 0 };
			::GetClassName(hChild, sClass, 32);
			LONG nStyle = ::GetWindowLong(hChild, GWL_STYLE);
			CRect rect;
			::GetClientRect(hChild, &rect);
			if (rect.Width() <= 0 || rect.Height() <= 0) continue;
			HFONT hFont = (HFONT)::SendMessage(hChild, WM_GETFONT, 0, 0);
			HGDIOBJ hOldFont = ::SelectObject(hDC, hFont != NULL ? (HGDIOBJ)hFont : ::GetStockObject(DEFAULT_GUI_FONT));
			UINT nPrefix = 0;
			double dNeeded = 1.0;
			if (_tcsicmp(sClass, _T("Static")) == 0) {
				LONG nType = nStyle & SS_TYPEMASK;
				bool bText = nType == SS_LEFT || nType == SS_CENTER || nType == SS_RIGHT || nType == SS_SIMPLE || nType == SS_LEFTNOWORDWRAP;
				if (bText && (nStyle & SS_ELLIPSISMASK) == 0) {
					if ((nStyle & SS_NOPREFIX) != 0) nPrefix = DT_NOPREFIX;
					CRect lineRect(0, 0, 0, 0);
					::DrawText(hDC, _T("Ag"), -1, &lineRect, DT_CALCRECT | DT_SINGLELINE);
					int nLines = max(1, rect.Height() / max(1, lineRect.Height()));
					if (nLines == 1 && sText.Find(_T('\n')) < 0) {
						CRect textRect(0, 0, 0, 0);
						::DrawText(hDC, sText, -1, &textRect, DT_CALCRECT | DT_SINGLELINE | nPrefix);
						dNeeded = (double)textRect.Width() / rect.Width();
					} else {
						CRect textRect(0, 0, rect.Width(), 0);
						::DrawText(hDC, sText, -1, &textRect, DT_CALCRECT | DT_WORDBREAK | nPrefix);
						// a wider control needs fewer lines, roughly in proportion
						dNeeded = (double)textRect.Height() / (nLines * lineRect.Height());
					}
				}
			} else if (_tcsicmp(sClass, _T("Button")) == 0) {
				LONG nType = nStyle & BS_TYPEMASK;
				CRect textRect(0, 0, 0, 0);
				::DrawText(hDC, sText, -1, &textRect, DT_CALCRECT | DT_SINGLELINE);
				int nExtra = -1;
				if ((nStyle & BS_PUSHLIKE) != 0 || (nStyle & BS_MULTILINE) != 0) {
					nExtra = -1;
				} else if (nType == BS_PUSHBUTTON || nType == BS_DEFPUSHBUTTON) {
					nExtra = ScaleToScreen(12);
				} else if (nType == BS_CHECKBOX || nType == BS_AUTOCHECKBOX || nType == BS_RADIOBUTTON || nType == BS_AUTORADIOBUTTON ||
					nType == BS_3STATE || nType == BS_AUTO3STATE) {
					nExtra = ::GetSystemMetrics(SM_CXMENUCHECK) + ScaleToScreen(8);
				} else if (nType == BS_GROUPBOX) {
					nExtra = ScaleToScreen(16);
				}
				if (nExtra >= 0) dNeeded = (double)(textRect.Width() + nExtra) / rect.Width();
			}
			::SelectObject(hDC, hOldFont);
			dFactor = max(dFactor, dNeeded);
		}
		::ReleaseDC(hDlg, hDC);
		if (dFactor <= 1.01) return;

		CRect windowRect, clientRect;
		::GetWindowRect(hDlg, &windowRect);
		::GetClientRect(hDlg, &clientRect);
		// not wider than the monitor
		HMONITOR hMonitor = ::MonitorFromWindow(hDlg, MONITOR_DEFAULTTONEAREST);
		MONITORINFO monitorInfo = { sizeof(MONITORINFO) };
		::GetMonitorInfo(hMonitor, &monitorInfo);
		int nMaxWidth = monitorInfo.rcWork.right - monitorInfo.rcWork.left - ScaleToScreen(20);
		int nFrame = windowRect.Width() - clientRect.Width();
		dFactor = min(dFactor * 1.02, min(2.0, (double)(nMaxWidth - nFrame) / max(1, clientRect.Width())));
		if (dFactor <= 1.01) return;

		HDWP hDefer = ::BeginDeferWindowPos((int)children.size());
		for (HWND hChild : children) {
			CRect rect;
			::GetWindowRect(hChild, &rect);
			::MapWindowPoints(NULL, hDlg, (LPPOINT)&rect, 2);
			int nHeight = rect.Height();
			TCHAR sClass[32] = { 0 };
			::GetClassName(hChild, sClass, 32);
			if (_tcsicmp(sClass, _T("ComboBox")) == 0) {
				// the height of a combo box includes the drop down list
				CRect droppedRect;
				if (::SendMessage(hChild, CB_GETDROPPEDCONTROLRECT, 0, (LPARAM)&droppedRect)) nHeight = max(nHeight, droppedRect.Height());
			}
			int nLeft = (int)(rect.left * dFactor + 0.5), nRight = (int)(rect.right * dFactor + 0.5);
			if (hDefer != NULL) {
				hDefer = ::DeferWindowPos(hDefer, hChild, NULL, nLeft, rect.top, nRight - nLeft, nHeight, SWP_NOZORDER | SWP_NOACTIVATE);
			}
		}
		if (hDefer != NULL) ::EndDeferWindowPos(hDefer);
		int nNewWidth = (int)(clientRect.Width() * dFactor + 0.5) + nFrame;
		int nX = windowRect.left - (nNewWidth - windowRect.Width()) / 2;
		nX = max((int)monitorInfo.rcWork.left, min(nX, (int)monitorInfo.rcWork.right - nNewWidth));
		::SetWindowPos(hDlg, NULL, nX, windowRect.top, nNewWidth, windowRect.Height(), SWP_NOZORDER | SWP_NOACTIVATE);
	}
}

namespace HelpersGUI {

	int AskToSave(HWND hParent, LPCTSTR sQuestion, LPCTSTR sDetails, bool bCanDiscard) {
		CString sSave = CNLS::GetString(_T("Save")), sDontSave = CNLS::GetString(_T("Don't save")), sCancel = CNLS::GetString(_T("Cancel"));
		TASKDIALOG_BUTTON buttons[3];
		int nButtons = 0;
		buttons[nButtons++] = { IDYES, sSave };
		if (bCanDiscard) buttons[nButtons++] = { IDNO, sDontSave };
		buttons[nButtons++] = { IDCANCEL, sCancel };
		TASKDIALOGCONFIG config = { sizeof(TASKDIALOGCONFIG) };
		config.hwndParent = hParent;
		config.hInstance = ::GetModuleHandle(NULL);
		config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
		config.pszWindowTitle = _T("Lucid Viewer");
		config.pszMainInstruction = sQuestion;
		config.pszContent = sDetails;
		config.pButtons = buttons;
		config.cButtons = nButtons;
		config.nDefaultButton = IDYES;
		int nButton = 0;
		if (SUCCEEDED(::TaskDialogIndirect(&config, &nButton, NULL, NULL))) {
			return (nButton == IDYES || nButton == IDNO) ? nButton : IDCANCEL;
		}
		// without the task dialog: Yes, No and Cancel
		CString sText = sQuestion;
		if (sDetails != NULL && sDetails[0] != 0) sText += CString(_T("\n\n")) + sDetails;
		int nResult = ::MessageBox(hParent, sText, _T("Lucid Viewer"), (bCanDiscard ? MB_YESNOCANCEL : MB_OKCANCEL) | MB_ICONQUESTION);
		if (nResult == IDYES || nResult == IDOK) return IDYES;
		return nResult == IDNO ? IDNO : IDCANCEL;
	}
}
