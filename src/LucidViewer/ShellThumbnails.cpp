#include "StdAfx.h"
#include "ShellThumbnails.h"
#include <gdiplus.h>
#include <shobjidl.h>
#include <vector>

using namespace Gdiplus;

// The project targets an old _WIN32_IE, so IShellItemImageFactory (Vista+) is declared directly.
MIDL_INTERFACE("bcc18b79-ba16-442f-80c4-8a59c30c463b")
ILucidShellImageFactory : public IUnknown {
public:
	virtual HRESULT STDMETHODCALLTYPE GetImage(SIZE size, int nFlags, HBITMAP* phBitmap) = 0;
};

static const int SHELL_IMAGE_BIGGERSIZEOK = 0x1;
static const int SHELL_IMAGE_INCACHEONLY  = 0x10;

static HRESULT CreateShellItemForThumb(LPCWSTR sPath, REFIID riid, void** ppv) {
	typedef HRESULT(STDAPICALLTYPE* CreateItemFn)(PCWSTR, IBindCtx*, REFIID, void**);
	static CreateItemFn s_createItem = (CreateItemFn)::GetProcAddress(::GetModuleHandle(_T("shell32.dll")), "SHCreateItemFromParsingName");
	return s_createItem != NULL ? s_createItem(sPath, NULL, riid, ppv) : E_NOTIMPL;
}

namespace ShellThumbnails {

	std::shared_ptr<Bitmap> HBitmapToGdiPlus(HBITMAP hBitmap, int nMaxEdge) {
		BITMAP info;
		if (::GetObject(hBitmap, sizeof(info), &info) == 0 || info.bmWidth <= 0 || info.bmHeight == 0) {
			return nullptr;
		}
		int nWidth = info.bmWidth;
		int nHeight = abs(info.bmHeight);
		BITMAPINFO bmi = { 0 };
		bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		bmi.bmiHeader.biWidth = nWidth;
		bmi.bmiHeader.biHeight = -nHeight; // top-down
		bmi.bmiHeader.biPlanes = 1;
		bmi.bmiHeader.biBitCount = 32;
		bmi.bmiHeader.biCompression = BI_RGB;

		std::vector<BYTE> pixels((size_t)nWidth * nHeight * 4);
		HDC hDC = ::GetDC(NULL);
		int nLines = ::GetDIBits(hDC, hBitmap, 0, nHeight, pixels.data(), &bmi, DIB_RGB_COLORS);
		::ReleaseDC(NULL, hDC);
		if (nLines != nHeight) {
			return nullptr;
		}
		bool bAlpha = false;
		for (size_t i = 3; i < pixels.size(); i += 4) {
			if (pixels[i] != 0) { bAlpha = true; break; }
		}
		if (!bAlpha) {
			for (size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
		}
		std::shared_ptr<Bitmap> pBitmap(new Bitmap(nWidth, nHeight, PixelFormat32bppPARGB));
		BitmapData data;
		Rect rect(0, 0, nWidth, nHeight);
		if (pBitmap->GetLastStatus() != Ok || pBitmap->LockBits(&rect, ImageLockModeWrite, PixelFormat32bppPARGB, &data) != Ok) {
			return nullptr;
		}
		for (int y = 0; y < nHeight; y++) {
			memcpy((BYTE*)data.Scan0 + (size_t)y * data.Stride, &pixels[(size_t)y * nWidth * 4], (size_t)nWidth * 4);
		}
		pBitmap->UnlockBits(&data);

		// Downscale oversized shell bitmaps (SIIGBF_BIGGERSIZEOK can return full-res images) to keep cache RAM lean
		if (nMaxEdge > 0 && (nWidth > nMaxEdge || nHeight > nMaxEdge)) {
			double dScale = (nWidth >= nHeight) ? ((double)nMaxEdge / nWidth) : ((double)nMaxEdge / nHeight);
			int nDstW = max(1, (int)(nWidth * dScale + 0.5));
			int nDstH = max(1, (int)(nHeight * dScale + 0.5));
			std::shared_ptr<Bitmap> pScaled(new Bitmap(nDstW, nDstH, PixelFormat32bppPARGB));
			if (pScaled->GetLastStatus() == Ok) {
				Graphics g(pScaled.get());
				g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
				g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
				g.DrawImage(pBitmap.get(), Rect(0, 0, nDstW, nDstH), 0, 0, nWidth, nHeight, UnitPixel);
				return pScaled;
			}
		}
		return pBitmap;
	}

	std::shared_ptr<Bitmap> LoadThumbnail(LPCTSTR sPath, int nSize, bool bCacheOnly) {
		std::shared_ptr<Bitmap> pBitmap;
		ILucidShellImageFactory* pFactory = NULL;
		if (SUCCEEDED(CreateShellItemForThumb(sPath, __uuidof(ILucidShellImageFactory), (void**)&pFactory)) && pFactory != NULL) {
			HBITMAP hBitmap = NULL;
			SIZE size = { nSize, nSize };
			int nFlags = SHELL_IMAGE_BIGGERSIZEOK | (bCacheOnly ? SHELL_IMAGE_INCACHEONLY : 0);
			if (SUCCEEDED(pFactory->GetImage(size, nFlags, &hBitmap)) && hBitmap != NULL) {
				pBitmap = HBitmapToGdiPlus(hBitmap, max(64, nSize));
				::DeleteObject(hBitmap);
			}
			pFactory->Release();
		}
		return pBitmap;
	}
}
