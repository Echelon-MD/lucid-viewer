#pragma once

// Windows and GDI+ for the Studio files. The Studio files do not use the precompiled header of the program
// (PrecompiledHeader NotUsing in the project) and no ATL/WTL, they build with MSVC and MinGW alike.

#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <objidl.h>
#include <algorithm>
namespace Gdiplus {
	using std::min;
	using std::max;
}
#include <gdiplus.h>

#include "StudioCore.h"

namespace Studio {

	// GDI+ must be started once per process (the viewer already does it; the screenshot tool may not)
	void EnsureGdiplus();

	// Image <-> GDI+ and files
	Gdiplus::Bitmap* ToBitmap(const Image& img);                // caller deletes; copies the pixels
	Image FromBitmap(Gdiplus::Bitmap& bmp);
	bool LoadImageFile(const std::wstring& path, Image& img);    // all formats of GDI+/WIC (PNG, JPEG, BMP, GIF, TIFF...)
	bool SaveImageFile(const std::wstring& path, const Image& img, int jpegQuality = 95); // by extension .png/.jpg/.bmp
	bool CopyImageToClipboard(HWND hWnd, const Image& img);       // CF_DIBV5 with alpha and PNG
	bool PasteImageFromClipboard(HWND hWnd, Image& img);
	bool CopyTextToClipboard(HWND hWnd, const std::wstring& text);

	// File dialogs (empty on cancel)
	std::wstring AskSaveImagePath(HWND hWnd, const std::wstring& suggestedName, const std::wstring& folder);
	std::vector<std::wstring> AskOpenImagePaths(HWND hWnd, bool bMulti);

	// Default folder for saving (Pictures\Lucid Viewer, created on demand)
	std::wstring DefaultSaveFolder();
	std::wstring TimestampName(const wchar_t* prefix, const wchar_t* ext);

	// DPI helper: scales a 96 DPI length for the window
	int Dpi(HWND hWnd, int v);
}
