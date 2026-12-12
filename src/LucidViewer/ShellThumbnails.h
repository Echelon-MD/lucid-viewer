#pragma once

#include <memory>

namespace Gdiplus { class Bitmap; }

// Shared Windows shell thumbnail loader used by StartScreen and FolderGrid.
// Uses IShellItemImageFactory so thumbnails come from the Windows thumbnail cache (including HEIC and RAW).
namespace ShellThumbnails {

	// Converts a Windows HBITMAP into a top-down premultiplied GDI+ Bitmap (handles both top-down and bottom-up DIBs).
	std::shared_ptr<Gdiplus::Bitmap> HBitmapToGdiPlus(HBITMAP hBitmap);

	// Loads a thumbnail for sPath at the requested pixel size. If bCacheOnly is true, returns nullptr if not cached.
	std::shared_ptr<Gdiplus::Bitmap> LoadThumbnail(LPCTSTR sPath, int nSize, bool bCacheOnly = false);
}
