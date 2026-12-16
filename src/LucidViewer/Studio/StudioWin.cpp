// Lucid Viewer Studio: Windows helpers (GDI+, WIC, clipboard, file dialogs)
#include "StudioWin.h"
#include <wincodec.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <ctime>
#include <cstring>
#include <climits>
#include <mutex>
#include "../ClipboardPrivacy.h"

#ifdef _MSC_VER
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#endif

namespace Studio {

	void EnsureGdiplus() {
		// also called from the background monitor saves: started exactly once, and only when first needed
		static std::once_flag s_once;
		std::call_once(s_once, []() {
			static ULONG_PTR s_token = 0;
			Gdiplus::GdiplusStartupInput input;
			Gdiplus::GdiplusStartup(&s_token, &input, NULL);
		});
	}

	Gdiplus::Bitmap* ToBitmap(const Image& img) {
		EnsureGdiplus();
		Gdiplus::Bitmap* bmp = new Gdiplus::Bitmap(std::max(1, img.W), std::max(1, img.H), PixelFormat32bppARGB);
		if (img.Empty()) return bmp;
		Gdiplus::Rect r(0, 0, img.W, img.H);
		Gdiplus::BitmapData data;
		if (bmp->LockBits(&r, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &data) == Gdiplus::Ok) {
			for (int y = 0; y < img.H; y++) memcpy((BYTE*)data.Scan0 + (size_t)y * data.Stride, &img.Px[(size_t)y * img.W], (size_t)img.W * 4);
			bmp->UnlockBits(&data);
		}
		return bmp;
	}

	Image FromBitmap(Gdiplus::Bitmap& bmp) {
		Image img;
		int w = (int)bmp.GetWidth(), h = (int)bmp.GetHeight();
		if (w <= 0 || h <= 0) return img;
		Gdiplus::Rect r(0, 0, w, h);
		Gdiplus::BitmapData data;
		if (bmp.LockBits(&r, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) == Gdiplus::Ok) {
			img = Image(w, h, 0);
			for (int y = 0; y < h; y++) memcpy(&img.Px[(size_t)y * w], (BYTE*)data.Scan0 + (size_t)y * data.Stride, (size_t)w * 4);
			bmp.UnlockBits(&data);
		}
		return img;
	}

	// EXIF orientation (1..8) of JPEG and TIFF files, 1 if unknown
	static int ReadOrientation(IWICBitmapFrameDecode* pFrame) {
		IWICMetadataQueryReader* pReader = NULL;
		int nOrientation = 1;
		if (SUCCEEDED(pFrame->GetMetadataQueryReader(&pReader)) && pReader != NULL) {
			PROPVARIANT value;
			PropVariantInit(&value);
			const wchar_t* queries[] = { L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}" };
			for (const wchar_t* q : queries) {
				if (SUCCEEDED(pReader->GetMetadataByName(q, &value))) {
					if (value.vt == VT_UI2) nOrientation = value.uiVal;
					PropVariantClear(&value);
					break;
				}
			}
			pReader->Release();
		}
		return (nOrientation >= 1 && nOrientation <= 8) ? nOrientation : 1;
	}

	bool LoadImageFile(const std::wstring& path, Image& img) {
		HRESULT hrCo = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
		bool bOk = false;
		IWICImagingFactory* pFactory = NULL;
		if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pFactory)))) {
			IWICBitmapDecoder* pDecoder = NULL;
			if (SUCCEEDED(pFactory->CreateDecoderFromFilename(path.c_str(), NULL, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &pDecoder))) {
				IWICBitmapFrameDecode* pFrame = NULL;
				if (SUCCEEDED(pDecoder->GetFrame(0, &pFrame))) {
					int nOrientation = ReadOrientation(pFrame);
					IWICFormatConverter* pConv = NULL;
					if (SUCCEEDED(pFactory->CreateFormatConverter(&pConv)) &&
						SUCCEEDED(pConv->Initialize(pFrame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))) {
						UINT w = 0, h = 0;
						pConv->GetSize(&w, &h);
						if (w > 0 && h > 0 && (unsigned long long)w * h < 400000000ULL) {
							img = Image((int)w, (int)h, 0);
							bOk = SUCCEEDED(pConv->CopyPixels(NULL, w * 4, w * h * 4, (BYTE*)img.Px.data()));
						}
					}
					if (pConv) pConv->Release();
					pFrame->Release();
					if (bOk) {
						switch (nOrientation) {
							case 2: img = Flip(img, true); break;
							case 3: img = Rotate90(Rotate90(img, true), true); break;
							case 4: img = Flip(img, false); break;
							case 5: img = Flip(Rotate90(img, true), true); break;
							case 6: img = Rotate90(img, true); break;
							case 7: img = Flip(Rotate90(img, false), true); break;
							case 8: img = Rotate90(img, false); break;
						}
					}
				}
				pDecoder->Release();
			}
			pFactory->Release();
		}
		if (!bOk) {
			EnsureGdiplus();
			Gdiplus::Bitmap bmp(path.c_str());
			if (bmp.GetLastStatus() == Gdiplus::Ok) {
				img = FromBitmap(bmp);
				bOk = !img.Empty();
			}
		}
		if (SUCCEEDED(hrCo)) CoUninitialize();
		return bOk;
	}

	static bool GetEncoderClsid(const wchar_t* mime, CLSID* pClsid) {
		UINT num = 0, size = 0;
		Gdiplus::GetImageEncodersSize(&num, &size);
		if (size == 0) return false;
		std::vector<BYTE> buf(size);
		Gdiplus::ImageCodecInfo* info = (Gdiplus::ImageCodecInfo*)buf.data();
		Gdiplus::GetImageEncoders(num, size, info);
		for (UINT i = 0; i < num; i++) {
			if (wcscmp(info[i].MimeType, mime) == 0) { *pClsid = info[i].Clsid; return true; }
		}
		return false;
	}

	static std::wstring LowerExt(const std::wstring& path) {
		size_t dot = path.rfind(L'.');
		std::wstring e = dot == std::wstring::npos ? L"" : path.substr(dot + 1);
		for (wchar_t& c : e) c = (wchar_t)towlower(c);
		return e;
	}

	bool SaveImageFile(const std::wstring& path, const Image& imgIn, int jpegQuality) {
		EnsureGdiplus();
		std::wstring ext = LowerExt(path);
		bool bJpeg = ext == L"jpg" || ext == L"jpeg" || ext == L"jfif";
		bool bBmp = ext == L"bmp";
		Image img = imgIn;
		if (bJpeg || bBmp) {
			// no alpha in these formats: over white
			for (uint32_t& c : img.Px) {
				int a = ChA(c);
				if (a == 255) continue;
				auto m = [a](int v) { return (v * a + 255 * (255 - a)) / 255; };
				c = MakePx(m(ChR(c)), m(ChG(c)), m(ChB(c)), 255);
			}
		}
		Gdiplus::Bitmap* bmp = ToBitmap(img);
		CLSID clsid;
		bool bOk = false;
		if (GetEncoderClsid(bJpeg ? L"image/jpeg" : bBmp ? L"image/bmp" : L"image/png", &clsid)) {
			if (bJpeg) {
				Gdiplus::EncoderParameters params;
				ULONG quality = (ULONG)std::min(100, std::max(1, jpegQuality));
				params.Count = 1;
				params.Parameter[0].Guid = Gdiplus::EncoderQuality;
				params.Parameter[0].Type = Gdiplus::EncoderParameterValueTypeLong;
				params.Parameter[0].NumberOfValues = 1;
				params.Parameter[0].Value = &quality;
				bOk = bmp->Save(path.c_str(), &clsid, &params) == Gdiplus::Ok;
			} else {
				bOk = bmp->Save(path.c_str(), &clsid, NULL) == Gdiplus::Ok;
			}
		}
		delete bmp;
		return bOk;
	}

	static bool EncodePng(const Image& img, std::vector<BYTE>& out) {
		EnsureGdiplus();
		IStream* pStream = NULL;
		if (FAILED(CreateStreamOnHGlobal(NULL, TRUE, &pStream))) return false;
		Gdiplus::Bitmap* bmp = ToBitmap(img);
		CLSID clsid;
		bool bOk = GetEncoderClsid(L"image/png", &clsid) && bmp->Save(pStream, &clsid, NULL) == Gdiplus::Ok;
		delete bmp;
		if (bOk) {
			STATSTG stat;
			pStream->Stat(&stat, STATFLAG_NONAME);
			out.resize((size_t)stat.cbSize.QuadPart);
			LARGE_INTEGER zero = {};
			pStream->Seek(zero, STREAM_SEEK_SET, NULL);
			ULONG nRead = 0;
			bOk = SUCCEEDED(pStream->Read(out.data(), (ULONG)out.size(), &nRead)) && nRead == out.size();
		}
		pStream->Release();
		return bOk;
	}

	bool CopyImageToClipboard(HWND hWnd, const Image& img) {
		if (img.Empty() || !OpenClipboard(hWnd)) return false;
		EmptyClipboard();
		// CF_DIBV5, 32 bit with alpha (Windows makes CF_DIB and CF_BITMAP from it)
		size_t nBytes = (size_t)img.W * img.H * 4;
		HGLOBAL hDib = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPV5HEADER) + nBytes);
		if (hDib) {
			BYTE* p = (BYTE*)GlobalLock(hDib);
			BITMAPV5HEADER* h = (BITMAPV5HEADER*)p;
			memset(h, 0, sizeof(*h));
			h->bV5Size = sizeof(BITMAPV5HEADER);
			h->bV5Width = img.W;
			h->bV5Height = img.H; // bottom up
			h->bV5Planes = 1;
			h->bV5BitCount = 32;
			h->bV5Compression = BI_BITFIELDS;
			h->bV5RedMask = 0x00FF0000; h->bV5GreenMask = 0x0000FF00; h->bV5BlueMask = 0x000000FF; h->bV5AlphaMask = 0xFF000000;
			h->bV5CSType = LCS_sRGB;
			h->bV5Intent = LCS_GM_IMAGES;
			h->bV5SizeImage = (DWORD)nBytes;
			uint32_t* dst = (uint32_t*)(p + sizeof(BITMAPV5HEADER));
			for (int y = 0; y < img.H; y++) {
				// premultiplied for the programs that read the alpha channel of a DIB
				const uint32_t* src = &img.Px[(size_t)(img.H - 1 - y) * img.W];
				for (int x = 0; x < img.W; x++) {
					uint32_t c = src[x];
					int a = ChA(c);
					dst[(size_t)y * img.W + x] = a == 255 ? c : MakePx(ChR(c) * a / 255, ChG(c) * a / 255, ChB(c) * a / 255, a);
				}
			}
			GlobalUnlock(hDib);
			if (!SetClipboardData(CF_DIBV5, hDib)) GlobalFree(hDib);
		}
		// PNG for programs that keep transparency (browsers, Office, chat apps)
		std::vector<BYTE> png;
		if (EncodePng(img, png)) {
			HGLOBAL hPng = GlobalAlloc(GMEM_MOVEABLE, png.size());
			if (hPng) {
				memcpy(GlobalLock(hPng), png.data(), png.size());
				GlobalUnlock(hPng);
				if (!SetClipboardData(RegisterClipboardFormatW(L"PNG"), hPng)) GlobalFree(hPng);
			}
		}
		ExcludeFromCloudClipboard();
		CloseClipboard();
		return true;
	}

	bool PasteImageFromClipboard(HWND hWnd, Image& img) {
		if (!OpenClipboard(hWnd)) return false;
		bool bOk = false;
		UINT cfPng = RegisterClipboardFormatW(L"PNG");
		HANDLE hPng = IsClipboardFormatAvailable(cfPng) ? GetClipboardData(cfPng) : NULL;
		if (hPng) {
			SIZE_T n = GlobalSize(hPng);
			HGLOBAL hCopy = GlobalAlloc(GMEM_MOVEABLE, n);
			if (hCopy) {
				memcpy(GlobalLock(hCopy), GlobalLock(hPng), n);
				GlobalUnlock(hPng);
				GlobalUnlock(hCopy);
				IStream* pStream = NULL;
				if (SUCCEEDED(CreateStreamOnHGlobal(hCopy, TRUE, &pStream))) {
					EnsureGdiplus();
					Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromStream(pStream);
					if (bmp && bmp->GetLastStatus() == Gdiplus::Ok) { img = FromBitmap(*bmp); bOk = !img.Empty(); }
					delete bmp;
					pStream->Release();
				} else {
					GlobalFree(hCopy);
				}
			}
		}
		if (!bOk && IsClipboardFormatAvailable(CF_DIB)) {
			HANDLE hDib = GetClipboardData(CF_DIB);
			BYTE* p = (hDib && GlobalSize(hDib) >= sizeof(BITMAPINFOHEADER)) ? (BYTE*)GlobalLock(hDib) : NULL;
			if (p) {
				BITMAPINFOHEADER* bi = (BITMAPINFOHEADER*)p;
				// the content comes from any program: every size is checked against the memory block
				SIZE_T nBlock = GlobalSize(hDib);
				int w = bi->biWidth, h = bi->biHeight == INT_MIN ? 0 : std::abs(bi->biHeight);
				bool bTopDown = bi->biHeight < 0;
				int bpp = bi->biBitCount;
				unsigned long long offset = (unsigned long long)bi->biSize + (bi->biCompression == BI_BITFIELDS && bi->biSize == sizeof(BITMAPINFOHEADER) ? 12 : 0) + (unsigned long long)bi->biClrUsed * 4;
				unsigned long long needed = offset + (unsigned long long)(((long long)w * bpp + 31) / 32 * 4) * (unsigned long long)h;
				bool bValid = nBlock >= sizeof(BITMAPINFOHEADER) && bi->biSize >= sizeof(BITMAPINFOHEADER) && bi->biSize <= 1024 && bi->biClrUsed <= 256 &&
					(bi->biCompression == BI_RGB || bi->biCompression == BI_BITFIELDS) && w > 0 && h > 0 && w <= 65536 && h <= 65536 &&
					(unsigned long long)w * h <= 400000000ULL && needed <= nBlock;
				if (bValid && (bpp == 32 || bpp == 24)) {
					img = Image(w, h, 0);
					const BYTE* bits = p + offset;
					int stride = ((w * bpp + 31) / 32) * 4;
					bool bAnyAlpha = false;
					for (int y = 0; y < h; y++) {
						const BYTE* row = bits + (size_t)(bTopDown ? y : h - 1 - y) * stride;
						for (int x = 0; x < w; x++) {
							const BYTE* px = row + (size_t)x * (bpp / 8);
							int a = bpp == 32 ? px[3] : 255;
							if (a) bAnyAlpha = true;
							img.Px[(size_t)y * w + x] = MakePx(px[2], px[1], px[0], a);
						}
					}
					// many programs leave the alpha byte of a 32 bit DIB at 0
					if (!bAnyAlpha) for (uint32_t& c : img.Px) c |= 0xFF000000;
					bOk = true;
				}
				GlobalUnlock(hDib);
			}
		}
		CloseClipboard();
		return bOk;
	}

	bool CopyTextToClipboard(HWND hWnd, const std::wstring& text) {
		if (!OpenClipboard(hWnd)) return false;
		EmptyClipboard();
		HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
		bool bOk = false;
		if (h) {
			memcpy(GlobalLock(h), text.c_str(), (text.size() + 1) * sizeof(wchar_t));
			GlobalUnlock(h);
			bOk = SetClipboardData(CF_UNICODETEXT, h) != NULL;
			if (!bOk) GlobalFree(h);
		}
		ExcludeFromCloudClipboard();
		CloseClipboard();
		return bOk;
	}

	std::wstring DefaultSaveFolder() {
		std::wstring folder;
		PWSTR p = NULL;
		if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, 0, NULL, &p)) && p) {
			folder = std::wstring(p) + L"\\Lucid Viewer";
			CoTaskMemFree(p);
		} else {
			wchar_t buf[MAX_PATH];
			GetTempPathW(MAX_PATH, buf);
			folder = std::wstring(buf) + L"Lucid Viewer";
		}
		CreateDirectoryW(folder.c_str(), NULL);
		return folder;
	}

	std::wstring TimestampName(const wchar_t* prefix, const wchar_t* ext) {
		SYSTEMTIME st;
		GetLocalTime(&st);
		wchar_t buf[128];
		swprintf(buf, 128, L"%ls %04d-%02d-%02d %02d.%02d.%02d.%ls", prefix, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, ext);
		return buf;
	}

	std::wstring AskSaveImagePath(HWND hWnd, const std::wstring& suggestedName, const std::wstring& folder) {
		wchar_t file[MAX_PATH * 2] = {};
		wcsncpy(file, suggestedName.c_str(), MAX_PATH);
		OPENFILENAMEW ofn = {};
		ofn.lStructSize = sizeof(ofn);
		ofn.hwndOwner = hWnd;
		ofn.lpstrFilter = L"PNG (*.png)\0*.png\0JPEG (*.jpg)\0*.jpg\0BMP (*.bmp)\0*.bmp\0";
		ofn.lpstrFile = file;
		ofn.nMaxFile = MAX_PATH * 2;
		ofn.lpstrInitialDir = folder.empty() ? NULL : folder.c_str();
		ofn.lpstrDefExt = L"png";
		ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
		if (!GetSaveFileNameW(&ofn)) return std::wstring();
		std::wstring path = file;
		// the extension follows the chosen type when the name has none of the image types
		std::wstring ext = LowerExt(path);
		if (ext != L"png" && ext != L"jpg" && ext != L"jpeg" && ext != L"bmp") path += ofn.nFilterIndex == 2 ? L".jpg" : ofn.nFilterIndex == 3 ? L".bmp" : L".png";
		return path;
	}

	std::vector<std::wstring> AskOpenImagePaths(HWND hWnd, bool bMulti) {
		std::vector<std::wstring> out;
		std::vector<wchar_t> buf(65536, 0);
		OPENFILENAMEW ofn = {};
		ofn.lStructSize = sizeof(ofn);
		ofn.hwndOwner = hWnd;
		ofn.lpstrFilter = L"G\u00f6r\u00fcnt\u00fcler\0*.png;*.jpg;*.jpeg;*.jfif;*.bmp;*.gif;*.tif;*.tiff;*.webp;*.heic;*.heif;*.avif;*.jxl;*.ico\0T\u00fcm dosyalar\0*.*\0";
		ofn.lpstrFile = buf.data();
		ofn.nMaxFile = (DWORD)buf.size();
		ofn.Flags = OFN_FILEMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR | (bMulti ? OFN_ALLOWMULTISELECT : 0);
		if (!GetOpenFileNameW(&ofn)) return out;
		std::wstring first = buf.data();
		const wchar_t* p = buf.data() + first.size() + 1;
		if (*p == 0) { out.push_back(first); return out; }
		while (*p) {
			out.push_back(first + L"\\" + p);
			p += wcslen(p) + 1;
		}
		return out;
	}

	int Dpi(HWND hWnd, int v) {
		typedef UINT(WINAPI* GetDpiForWindowFn)(HWND);
		static GetDpiForWindowFn pGetDpi = (GetDpiForWindowFn)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
		UINT dpi = 96;
		if (pGetDpi && hWnd) dpi = pGetDpi(hWnd);
		else { HDC dc = GetDC(NULL); dpi = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(NULL, dc); }
		if (dpi == 0) dpi = 96;
		return MulDiv(v, (int)dpi, 96);
	}
}
