#include "StdAfx.h"
#include "FolderGrid.h"
#include "NLS.h"
#include "DarkUI.h"
#include "CoreUtils.h"
#include "UIGraphics.h"
#include "ShellThumbnails.h"
#include <gdiplus.h>
#include <shobjidl.h>
#include <map>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <atomic>
#include <algorithm>

using namespace Gdiplus;

static const int TILE_SIZE_S = 110;
static const int TILE_SIZE_M = 150;  // default thumbnail area at 96 DPI
static const int TILE_SIZE_L = 210;
static const int TOP_BAR_HEIGHT = 44;
static const int LABEL_HEIGHT = 24;
static const int GAP = 12;
static const int HEADER_HEIGHT = 40;
static const int PADDING = 20;
static const size_t MAX_CACHED_THUMBNAILS = 1500;

///////////////////////////////////////////////////////////////////////////////////
// Thumbnails, loaded by the shell in background threads (only the visible ones are requested)
///////////////////////////////////////////////////////////////////////////////////

struct CFolderGrid::CThumbnails {
	std::mutex Lock;
	std::condition_variable Wake;
	std::deque<CString> Queue;
	std::set<CString> Loading;
	CoreUtils::CLruCache<CString, std::shared_ptr<Bitmap>> Images; // NULL: no thumbnail
	std::atomic<bool> Cancel;
	HWND Window;
	int Size;
	CThumbnails() : Images(MAX_CACHED_THUMBNAILS), Cancel(false), Window(NULL), Size(150) {}
};

static void ThumbnailWorker(std::shared_ptr<CFolderGrid::CThumbnails> pThumbnails) {
	HRESULT hr = ::CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
	for (;;) {
		CString sPath;
		int nSize;
		{
			std::unique_lock<std::mutex> lock(pThumbnails->Lock);
			pThumbnails->Wake.wait(lock, [&]() { return pThumbnails->Cancel || !pThumbnails->Queue.empty(); });
			if (pThumbnails->Cancel) break;
			sPath = pThumbnails->Queue.front();
			pThumbnails->Queue.pop_front();
			if (pThumbnails->Images.Contains(sPath) || pThumbnails->Loading.count(sPath) != 0) continue;
			pThumbnails->Loading.insert(sPath);
			nSize = pThumbnails->Size;
		}
		std::shared_ptr<Bitmap> pBitmap = ShellThumbnails::LoadThumbnail(sPath, nSize, false);
		HWND hWnd = NULL;
		{
			std::lock_guard<std::mutex> lock(pThumbnails->Lock);
			pThumbnails->Loading.erase(sPath);
			if (pThumbnails->Cancel) break;
			pThumbnails->Images.Put(sPath, pBitmap);
			hWnd = pThumbnails->Window;
		}
		if (hWnd != NULL) ::InvalidateRect(hWnd, NULL, FALSE);
	}
	if (SUCCEEDED(hr)) ::CoUninitialize();
}

///////////////////////////////////////////////////////////////////////////////////
// Grid
///////////////////////////////////////////////////////////////////////////////////

CFolderGrid::CFolderGrid(HWND hWnd) : m_hWnd(hWnd), m_nTileSize96(TILE_SIZE_M), m_bGroupByMonth(false), m_nFocus(-1), m_nAnchor(-1), m_nHover(-1),
	m_nHoverBar(-1), m_ePendingBatch(BATCH_NONE), m_nScroll(0), m_nContentHeight(0), m_clientRect(0, 0, 0, 0), m_nLayoutWidth(-1), m_nColumns(1) {
	HDC hDC = ::GetDC(NULL);
	m_nDpi = ::GetDeviceCaps(hDC, LOGPIXELSX);
	::ReleaseDC(NULL, hDC);
	m_pThumbnails = std::make_shared<CThumbnails>();
	m_pThumbnails->Window = hWnd;
	m_pThumbnails->Size = S(TILE_SIZE_L);
	unsigned nThreads = max(1u, min(3u, std::thread::hardware_concurrency()));
	for (unsigned i = 0; i < nThreads; i++) {
		m_workers.emplace_back(ThumbnailWorker, m_pThumbnails);
	}
}

struct CFolderGrid::CFonts {
	int Dpi;
	FontFamily Family;
	FontFamily Semibold;
	Font LabelFont, SmallBold, BadgeFont, HeaderFont, CheckFont;

	explicit CFonts(int nDpi)
		: Dpi(nDpi), Family(L"Segoe UI"), Semibold(L"Segoe UI Semibold"),
		  LabelFont(&Family, (REAL)::MulDiv(12, nDpi, 96), FontStyleRegular, UnitPixel),
		  SmallBold(&Semibold, (REAL)::MulDiv(11, nDpi, 96), FontStyleRegular, UnitPixel),
		  BadgeFont(&Semibold, (REAL)::MulDiv(10, nDpi, 96), FontStyleRegular, UnitPixel),
		  HeaderFont(&Semibold, (REAL)::MulDiv(17, nDpi, 96), FontStyleRegular, UnitPixel),
		  CheckFont(&Semibold, (REAL)::MulDiv(13, nDpi, 96), FontStyleRegular, UnitPixel) {}
};

void CFolderGrid::SetDpi(int nDpi) {
	if (nDpi > 0 && nDpi != m_nDpi) {
		m_nDpi = nDpi;
		m_nLayoutWidth = -1;
		m_pFonts.reset();
		m_surface.Release();
	}
}

CFolderGrid::~CFolderGrid() {
	{
		std::lock_guard<std::mutex> lock(m_pThumbnails->Lock);
		m_pThumbnails->Cancel = true;
		m_pThumbnails->Window = NULL;
		m_pThumbnails->Queue.clear();
	}
	m_pThumbnails->Wake.notify_all();
	for (std::thread& worker : m_workers) {
		if (worker.joinable()) worker.join();
	}
	m_workers.clear();
	// all workers have exited: GDI+ bitmaps are guaranteed to be released before GdiplusShutdown
	{
		std::lock_guard<std::mutex> lock(m_pThumbnails->Lock);
		m_pThumbnails->Images.Clear();
	}
	m_pFonts.reset();
	m_surface.Release();
}

void CFolderGrid::SetItems(const std::vector<CItem>& items, bool bGroupByMonth, LPCTSTR sFocus) {
	m_items = items;
	m_bGroupByMonth = bGroupByMonth;
	m_selection.clear();
	m_nFocus = m_nAnchor = m_nHover = -1;
	m_nLayoutWidth = -1;
	m_nScroll = 0;
	for (int i = 0; i < (int)m_items.size(); i++) {
		if (sFocus != NULL && m_items[i].Path.CompareNoCase(sFocus) == 0) {
			m_nFocus = m_nAnchor = i;
			m_selection.insert(i);
			break;
		}
	}
	if (m_nFocus < 0 && !m_items.empty()) m_nFocus = m_nAnchor = 0;
	if (m_clientRect.Width() > 0) {
		Layout(m_clientRect.Width());
		EnsureVisible(m_nFocus);
	}
}

static CString MonthText(__int64 nDate) {
	FILETIME utc = { (DWORD)(nDate & 0xFFFFFFFF), (DWORD)(nDate >> 32) };
	FILETIME local;
	SYSTEMTIME time;
	if (nDate <= 0 || !::FileTimeToLocalFileTime(&utc, &local) || !::FileTimeToSystemTime(&local, &time)) {
		return CNLS::GetString(_T("Unknown date"));
	}
	wchar_t sText[64] = { 0 };
	::GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &time, L"MMMM yyyy", sText, 64, NULL);
	return CString(sText);
}

static int MonthKey(__int64 nDate) {
	FILETIME utc = { (DWORD)(nDate & 0xFFFFFFFF), (DWORD)(nDate >> 32) };
	FILETIME local;
	SYSTEMTIME time;
	if (nDate <= 0 || !::FileTimeToLocalFileTime(&utc, &local) || !::FileTimeToSystemTime(&local, &time)) return 0;
	return time.wYear * 100 + time.wMonth;
}

void CFolderGrid::Layout(int nWidth) {
	m_nLayoutWidth = nWidth;
	m_itemRects.assign(m_items.size(), CRect(0, 0, 0, 0));
	m_headers.clear();
	int nTile = S(m_nTileSize96), nGap = S(GAP), nPad = S(PADDING), nLabel = S(LABEL_HEIGHT);
	m_nColumns = max(1, (nWidth - 2 * nPad + nGap) / (nTile + nGap));
	int y = S(TOP_BAR_HEIGHT) + nPad;
	int nColumn = 0;
	int nLastMonth = -1;
	for (int i = 0; i < (int)m_items.size(); i++) {
		if (m_bGroupByMonth) {
			int nMonth = MonthKey(m_items[i].Date);
			if (nMonth != nLastMonth) {
				if (nColumn > 0) y += nTile + nLabel + nGap;
				nColumn = 0;
				CHeader header = { y, MonthText(m_items[i].Date) };
				m_headers.push_back(header);
				y += S(HEADER_HEIGHT);
				nLastMonth = nMonth;
			}
		}
		int x = nPad + nColumn * (nTile + nGap);
		m_itemRects[i] = CRect(x, y, x + nTile, y + nTile + nLabel);
		if (++nColumn >= m_nColumns) {
			nColumn = 0;
			y += nTile + nLabel + nGap;
		}
	}
	if (nColumn > 0) y += nTile + nLabel + nGap;
	m_nContentHeight = y + nPad + S(56); // leave breathing room for floating multi-selection bar
}

void CFolderGrid::ClampScroll() {
	m_nScroll = max(0, min(m_nScroll, m_nContentHeight - m_clientRect.Height()));
}

void CFolderGrid::EnsureVisible(int nIndex) {
	if (nIndex < 0 || nIndex >= (int)m_itemRects.size()) return;
	const CRect& rect = m_itemRects[nIndex];
	int nTopOffset = S(TOP_BAR_HEIGHT) + S(8);
	if (rect.top - nTopOffset < m_nScroll) {
		m_nScroll = rect.top - nTopOffset;
	} else if (rect.bottom + S(56) > m_nScroll + m_clientRect.Height()) {
		m_nScroll = rect.bottom + S(56) - m_clientRect.Height();
	}
	ClampScroll();
}

int CFolderGrid::HitTestBar(int nX, int nY) const {
	for (int i = (int)m_barButtons.size() - 1; i >= 0; i--) {
		if (m_barButtons[i].Rect.PtInRect(CPoint(nX, nY))) return i;
	}
	return -1;
}

int CFolderGrid::HitTest(int nX, int nY) const {
	if (m_nLayoutWidth < 0) return -1;
	if (nY - m_clientRect.top < S(TOP_BAR_HEIGHT)) return -1;
	if (HitTestBar(nX, nY) >= 0) return -1;
	int x = nX - m_clientRect.left, y = nY - m_clientRect.top + m_nScroll;
	for (int i = 0; i < (int)m_itemRects.size(); i++) {
		if (m_itemRects[i].PtInRect(CPoint(x, y))) return i;
	}
	return -1;
}

static Color GridColor(COLORREF color, BYTE nAlpha = 255) {
	return Color(nAlpha, GetRValue(color), GetGValue(color), GetBValue(color));
}

static CString FormatBadgeForPath(const CString& sPath) {
	int nDot = sPath.ReverseFind(_T('.'));
	if (nDot < 0) return CString();
	CString sExt = sPath.Mid(nDot + 1);
	sExt.MakeUpper();
	if (sExt == _T("JPG") || sExt == _T("JPEG") || sExt == _T("JFIF")) return CString();
	if (sExt == _T("DNG") || sExt == _T("CR2") || sExt == _T("CR3") || sExt == _T("NEF") || sExt == _T("ARW") || sExt == _T("ORF") || sExt == _T("RW2") || sExt == _T("RAF")) return _T("RAW");
	if (sExt.GetLength() > 4) sExt = sExt.Left(4);
	return sExt;
}

void CFolderGrid::Paint(HDC hDC, const CRect& clientRect) {
	bool bSizeChanged = clientRect.Width() != m_clientRect.Width() || clientRect.Height() != m_clientRect.Height();
	m_clientRect = clientRect;
	int nW = clientRect.Width(), nH = clientRect.Height();
	if (nW <= 0 || nH <= 0) return;
	if (m_nLayoutWidth != nW) {
		Layout(nW);
		if (bSizeChanged) EnsureVisible(m_nFocus);
	}
	ClampScroll();
	m_barButtons.clear();

	HDC hMemDC = m_surface.Prepare(hDC, nW, nH);
	if (hMemDC == NULL) return;
	if (!m_pFonts || m_pFonts->Dpi != m_nDpi) {
		m_pFonts.reset(new CFonts(m_nDpi));
	}
	std::vector<CString> missing;
	{
		Graphics g(hMemDC);
		g.SetSmoothingMode(SmoothingModeAntiAlias);
		g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
		g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
		g.SetPixelOffsetMode(PixelOffsetModeHalf);
		const DarkUI::CPalette& colors = DarkUI::Colors();
		g.Clear(GridColor(colors.Window));
		const Font& labelFont = m_pFonts->LabelFont;
		const Font& smallBold = m_pFonts->SmallBold;
		const Font& badgeFont = m_pFonts->BadgeFont;
		const Font& headerFont = m_pFonts->HeaderFont;
		const Font& checkFont = m_pFonts->CheckFont;
		StringFormat labelFormat;
		labelFormat.SetAlignment(StringAlignmentCenter);
		labelFormat.SetLineAlignment(StringAlignmentCenter);
		labelFormat.SetTrimming(StringTrimmingEllipsisCharacter);
		labelFormat.SetFormatFlags(StringFormatFlagsNoWrap);
		StringFormat leftFormat;
		leftFormat.SetAlignment(StringAlignmentNear);
		leftFormat.SetLineAlignment(StringAlignmentCenter);
		leftFormat.SetTrimming(StringTrimmingEllipsisCharacter);
		leftFormat.SetFormatFlags(StringFormatFlagsNoWrap);
		SolidBrush textBrush(GridColor(colors.Text)), subBrush(GridColor(colors.SubText));

		int nTopBarH = S(TOP_BAR_HEIGHT);
		int nTile = S(m_nTileSize96);

		// Clip scrollable grid below the pinned top bar
		GraphicsState gridState = g.Save();
		g.SetClip(Rect(0, nTopBarH, nW, max(0, nH - nTopBarH)));

		if (m_items.empty()) {
			RectF all(0, (REAL)nTopBarH, (REAL)nW, (REAL)max(1, nH - nTopBarH));
			g.DrawString(CNLS::GetString(_T("No images in this folder")), -1, &headerFont, all, &labelFormat, &subBrush);
		}
		for (const CHeader& header : m_headers) {
			int y = header.Y - m_nScroll;
			if (y + S(HEADER_HEIGHT) < nTopBarH || y > nH) continue;
			RectF rect((REAL)S(PADDING), (REAL)y, (REAL)(nW - 2 * S(PADDING)), (REAL)S(HEADER_HEIGHT) - S(8));
			g.DrawString(header.Text, -1, &headerFont, rect, &leftFormat, &textBrush);
		}

		{
			std::lock_guard<std::mutex> lock(m_pThumbnails->Lock);
			for (int i = 0; i < (int)m_items.size(); i++) {
				CRect rect = m_itemRects[i];
				rect.OffsetRect(0, -m_nScroll);
				if (rect.bottom < nTopBarH || rect.top > nH) continue;
				bool bSelected = m_selection.count(i) != 0;
				bool bHover = (i == m_nHover);
				CRect cardRc(rect.left - S(4), rect.top - S(4), rect.right + S(4), rect.bottom + S(2));
				COLORREF cardFill = bSelected ? colors.AccentSoft : (bHover ? colors.ControlHot : colors.Surface);
				COLORREF cardBorder = (i == m_nFocus || bSelected) ? colors.Accent : (bHover ? colors.BorderStrong : colors.Border);
				UIGraphics::FillRoundRect(g, cardRc, cardFill, (float)S(8), cardBorder, (i == m_nFocus || bSelected) ? (float)max(2, S(2)) : 1.0f);

				RectF tile((REAL)rect.left, (REAL)rect.top, (REAL)rect.Width(), (REAL)nTile);
				CRect tileRc(rect.left, rect.top, rect.right, rect.top + nTile);
				auto pEntry = m_pThumbnails->Images.Get(m_items[i].Path);
				if (pEntry == nullptr) {
					missing.push_back(m_items[i].Path);
					UIGraphics::FillRoundRect(g, tileRc, colors.Control, (float)S(6));
				} else if (*pEntry) {
					Bitmap* pBitmap = pEntry->get();
					float fWidth = (float)pBitmap->GetWidth(), fHeight = (float)pBitmap->GetHeight();
					if (fWidth > 0 && fHeight > 0) {
						float fScale = min(tile.Width / fWidth, tile.Height / fHeight);
						RectF target(tile.X + (tile.Width - fWidth * fScale) / 2, tile.Y + (tile.Height - fHeight * fScale) / 2, fWidth * fScale, fHeight * fScale);
						GraphicsPath clipPath;
						UIGraphics::AddRoundRect(clipPath, target.X, target.Y, target.Width, target.Height, (float)S(5));
						GraphicsState imgSt = g.Save();
						g.SetClip(&clipPath, CombineModeIntersect);
						g.DrawImage(pBitmap, target);
						g.Restore(imgSt);
					}
				} else {
					UIGraphics::FillRoundRect(g, tileRc, colors.Control, (float)S(6));
				}

				// Non-JPEG format badge pill (RAW, HEIC, PNG, GIF, WEBP, AVIF, JXL)
				CString sBadge = FormatBadgeForPath(m_items[i].Path);
				if (!sBadge.IsEmpty()) {
					int nBW = S(34), nBH = S(16);
					CRect badgeRc(rect.right - nBW - S(4), rect.top + nTile - nBH - S(4), rect.right - S(4), rect.top + nTile - S(4));
					UIGraphics::FillRoundRect(g, badgeRc, RGB(18, 18, 22), (float)S(4), RGB(255, 255, 255), 1.0f, 195, 45);
					SolidBrush badgeText(Color(240, 240, 245));
					g.DrawString(sBadge, -1, &badgeFont, RectF((REAL)badgeRc.left, (REAL)badgeRc.top, (REAL)badgeRc.Width(), (REAL)badgeRc.Height()), &labelFormat, &badgeText);
				}

				LPCTSTR sName = _tcsrchr(m_items[i].Path, _T('\\'));
				RectF label((REAL)rect.left + S(2), (REAL)(rect.top + nTile + S(2)), (REAL)rect.Width() - S(4), (REAL)S(LABEL_HEIGHT - 2));
				g.DrawString(sName != NULL ? sName + 1 : (LPCTSTR)m_items[i].Path, -1, &labelFont, label, &labelFormat, &textBrush);

				if (bSelected) {
					RectF mark((REAL)rect.left + S(6), (REAL)rect.top + S(6), (REAL)S(20), (REAL)S(20));
					SolidBrush accent(GridColor(colors.Accent));
					g.FillEllipse(&accent, mark);
					SolidBrush accentText(GridColor(colors.AccentText));
					g.DrawString(L"\x2713", -1, &checkFont, mark, &labelFormat, &accentText);
				}
			}
		}

		// Rounded scrollbar
		if (m_nContentHeight > nH) {
			int nScrollArea = max(1, nH - nTopBarH - S(8));
			int nThumb = max(S(30), (int)((__int64)nScrollArea * (nH - nTopBarH) / max(1, m_nContentHeight)));
			int nTop = nTopBarH + S(4) + (int)((__int64)(nScrollArea - nThumb) * m_nScroll / max(1, m_nContentHeight - nH));
			CRect sbRc(nW - S(8), nTop, nW - S(3), nTop + nThumb);
			UIGraphics::FillRoundRect(g, sbRc, colors.BorderStrong, (float)S(3));
		}
		g.Restore(gridState);

		// ---- Pinned Top Utility Bar (count, S/M/L tile size pills, Select all, Close)
		{
			SolidBrush topBg(GridColor(colors.Surface));
			g.FillRectangle(&topBg, 0, 0, nW, nTopBarH);
			Pen topSep(GridColor(colors.Border), 1.0f);
			g.DrawLine(&topSep, 0, nTopBarH - 1, nW, nTopBarH - 1);

			CString sSummary;
			if (m_selection.size() > 1) {
				sSummary.Format(_T("%d %s  \x00B7  %d %s"), (int)m_items.size(), CNLS::GetString(_T("Images")),
					(int)m_selection.size(), CNLS::GetString(_T("selected")));
			} else {
				sSummary.Format(_T("%d %s"), (int)m_items.size(), CNLS::GetString(_T("Images")));
			}
			int nBtnH = S(28);
			int nBtnY = (nTopBarH - nBtnH) / 2;
			int nRight = nW - S(PADDING);

			auto DrawBarPill = [&](int nWidth, LPCTSTR sText, EBarCmd cmd, bool bActive, bool bAccent = false) {
				CRect localRc(nRight - nWidth, nBtnY, nRight, nBtnY + nBtnH);
				CRect hitRc = localRc;
				hitRc.OffsetRect(clientRect.TopLeft());
				int nIdx = (int)m_barButtons.size();
				m_barButtons.push_back({ hitRc, cmd });
				bool bHover = (m_nHoverBar == nIdx);
				COLORREF fill = bAccent ? colors.Accent : (bActive ? colors.AccentSoft : (bHover ? colors.ControlHot : colors.Control));
				COLORREF border = bAccent ? colors.Accent : (bActive ? colors.Accent : (bHover ? colors.BorderStrong : colors.Border));
				COLORREF fg = bAccent ? colors.AccentText : (bActive ? colors.Accent : colors.Text);
				UIGraphics::FillRoundRect(g, localRc, fill, (float)S(6), border, 1.0f);
				SolidBrush fgBrush(GridColor(fg));
				g.DrawString(sText, -1, &smallBold, RectF((REAL)localRc.left, (REAL)localRc.top, (REAL)localRc.Width(), (REAL)localRc.Height()), &labelFormat, &fgBrush);
				nRight = localRc.left - S(6);
			};

			DrawBarPill(S(68), CNLS::GetString(_T("Close")), BAR_CLOSE, false);
			DrawBarPill(S(88), CNLS::GetString(_T("Select all")), BAR_SELECT_ALL, false);
			nRight -= S(4);
			DrawBarPill(S(28), _T("L"), BAR_SIZE_L, m_nTileSize96 == TILE_SIZE_L);
			DrawBarPill(S(28), _T("M"), BAR_SIZE_M, m_nTileSize96 == TILE_SIZE_M);
			DrawBarPill(S(28), _T("S"), BAR_SIZE_S, m_nTileSize96 == TILE_SIZE_S);

			RectF sumRc((REAL)S(PADDING), 0.0f, (REAL)max(S(60), nRight - S(PADDING)), (REAL)nTopBarH);
			g.DrawString(sSummary, -1, &smallBold, sumRc, &leftFormat, &textBrush);
		}

		// ---- Floating Multi-Selection Action Bar (when 2+ photos are selected)
		if (m_selection.size() >= 2 && nW > S(380)) {
			struct CFloatAct { LPCTSTR Label; EBarCmd Cmd; int Width; bool Danger; };
			std::vector<CFloatAct> actions;
			if (m_selection.size() == 2) {
				actions.push_back({ CNLS::GetString(_T("Compare")), BAR_BATCH_COMPARE, S(86), false });
			}
			actions.push_back({ CNLS::GetString(_T("PDF")), BAR_BATCH_PDF, S(58), false });
			actions.push_back({ CNLS::GetString(_T("Rename")), BAR_BATCH_RENAME, S(78), false });
			actions.push_back({ CNLS::GetString(_T("Delete")), BAR_BATCH_RECYCLE, S(70), true });
			actions.push_back({ CNLS::GetString(_T("Clear")), BAR_BATCH_CLEAR, S(64), false });

			CString sSel;
			sSel.Format(_T("%d %s"), (int)m_selection.size(), CNLS::GetString(_T("selected")));
			int nCountW = S(84);
			int nBarH = S(42);
			int nPad = S(10);
			int nGap = S(6);
			int nTotalW = nPad * 2 + nCountW;
			for (const auto& act : actions) nTotalW += act.Width + nGap;
			int nBarX = max(S(12), (nW - nTotalW) / 2);
			int nBarY = nH - nBarH - S(14);
			CRect barRc(nBarX, nBarY, min(nW - S(12), nBarX + nTotalW), nBarY + nBarH);
			UIGraphics::FillRoundRect(g, barRc, colors.Surface, nBarH * 0.5f, colors.BorderStrong, 1.0f, 244, 220);

			SolidBrush accentBrush(GridColor(colors.Accent));
			g.DrawString(sSel, -1, &smallBold, RectF((REAL)(barRc.left + nPad), (REAL)barRc.top, (REAL)nCountW, (REAL)barRc.Height()), &labelFormat, &accentBrush);

			int nX = barRc.left + nPad + nCountW + nGap;
			int nBtnH = S(28);
			int nBtnY = barRc.top + (barRc.Height() - nBtnH) / 2;
			for (const auto& act : actions) {
				if (nX + act.Width > barRc.right - nPad + 2) break;
				CRect localRc(nX, nBtnY, nX + act.Width, nBtnY + nBtnH);
				CRect hitRc = localRc;
				hitRc.OffsetRect(clientRect.TopLeft());
				int nIdx = (int)m_barButtons.size();
				m_barButtons.push_back({ hitRc, act.Cmd });
				bool bHover = (m_nHoverBar == nIdx);
				COLORREF fill = (act.Danger && bHover) ? UIGraphics::BlendColor(colors.Surface, colors.Danger, 0.25f) : (bHover ? colors.ControlHot : colors.Control);
				COLORREF border = (act.Danger && bHover) ? colors.Danger : (bHover ? colors.BorderStrong : colors.Border);
				COLORREF fg = (act.Danger && bHover) ? colors.Danger : colors.Text;
				UIGraphics::FillRoundRect(g, localRc, fill, nBtnH * 0.5f, border, 1.0f);
				SolidBrush fgBrush(GridColor(fg));
				g.DrawString(act.Label, -1, &smallBold, RectF((REAL)localRc.left, (REAL)localRc.top, (REAL)localRc.Width(), (REAL)localRc.Height()), &labelFormat, &fgBrush);
				nX += act.Width + nGap;
			}
		}
	}
	::BitBlt(hDC, clientRect.left, clientRect.top, nW, nH, hMemDC, 0, 0, SRCCOPY);
	if (!missing.empty()) RequestThumbnails(missing);
}

void CFolderGrid::RequestThumbnails(const std::vector<CString>& files) {
	std::lock_guard<std::mutex> lock(m_pThumbnails->Lock);
	// only the visible ones are loaded: the queue is replaced
	m_pThumbnails->Queue.clear();
	for (const CString& sFile : files) {
		if (m_pThumbnails->Loading.count(sFile) == 0) m_pThumbnails->Queue.push_back(sFile);
	}
	m_pThumbnails->Wake.notify_all();
}

bool CFolderGrid::OnMouseMove(int nX, int nY) {
	int nHoverBar = HitTestBar(nX, nY);
	int nHover = (nHoverBar >= 0) ? -1 : HitTest(nX, nY);
	if (nHover == m_nHover && nHoverBar == m_nHoverBar) return false;
	m_nHover = nHover;
	m_nHoverBar = nHoverBar;
	return true;
}

void CFolderGrid::SelectRange(int nFrom, int nTo, bool bAdd) {
	if (!bAdd) m_selection.clear();
	for (int i = min(nFrom, nTo); i <= max(nFrom, nTo); i++) {
		if (i >= 0 && i < (int)m_items.size()) m_selection.insert(i);
	}
}

CFolderGrid::EAction CFolderGrid::OnClick(int nX, int nY, bool bCtrl, bool bShift) {
	m_ePendingBatch = BATCH_NONE;
	int nBar = HitTestBar(nX, nY);
	if (nBar >= 0) {
		switch (m_barButtons[nBar].Cmd) {
			case BAR_SIZE_S: m_nTileSize96 = TILE_SIZE_S; m_nLayoutWidth = -1; return ACTION_REPAINT;
			case BAR_SIZE_M: m_nTileSize96 = TILE_SIZE_M; m_nLayoutWidth = -1; return ACTION_REPAINT;
			case BAR_SIZE_L: m_nTileSize96 = TILE_SIZE_L; m_nLayoutWidth = -1; return ACTION_REPAINT;
			case BAR_SELECT_ALL: SelectAll(); return ACTION_REPAINT;
			case BAR_CLOSE: return ACTION_CLOSE;
			case BAR_BATCH_COMPARE: m_ePendingBatch = BATCH_COMPARE; return ACTION_BATCH;
			case BAR_BATCH_PDF: m_ePendingBatch = BATCH_COMBINE_PDF; return ACTION_BATCH;
			case BAR_BATCH_RENAME: m_ePendingBatch = BATCH_RENAME; return ACTION_BATCH;
			case BAR_BATCH_RECYCLE: m_ePendingBatch = BATCH_RECYCLE; return ACTION_BATCH;
			case BAR_BATCH_CLEAR:
				m_selection.clear();
				if (m_nFocus >= 0) m_selection.insert(m_nFocus);
				return ACTION_REPAINT;
			default: break;
		}
	}
	int nIndex = HitTest(nX, nY);
	if (nIndex < 0) {
		if (!bCtrl && !bShift && !m_selection.empty() && (nY - m_clientRect.top >= S(TOP_BAR_HEIGHT))) {
			m_selection.clear();
			return ACTION_REPAINT;
		}
		return ACTION_NONE;
	}
	if (bShift && m_nAnchor >= 0) {
		SelectRange(m_nAnchor, nIndex, bCtrl);
	} else if (bCtrl) {
		if (m_selection.count(nIndex) != 0) m_selection.erase(nIndex);
		else m_selection.insert(nIndex);
		m_nAnchor = nIndex;
	} else {
		m_selection.clear();
		m_selection.insert(nIndex);
		m_nAnchor = nIndex;
	}
	m_nFocus = nIndex;
	return ACTION_REPAINT;
}

CFolderGrid::EAction CFolderGrid::OnDoubleClick(int nX, int nY) {
	int nIndex = HitTest(nX, nY);
	if (nIndex < 0) return ACTION_NONE;
	m_nFocus = nIndex;
	return ACTION_OPEN;
}

bool CFolderGrid::OnRightClick(int nX, int nY) {
	int nIndex = HitTest(nX, nY);
	if (nIndex < 0) return false;
	if (m_selection.count(nIndex) == 0) {
		m_selection.clear();
		m_selection.insert(nIndex);
		m_nAnchor = nIndex;
	}
	m_nFocus = nIndex;
	return true;
}

bool CFolderGrid::OnMouseWheel(int nDelta) {
	int nOld = m_nScroll;
	m_nScroll -= nDelta * S(m_nTileSize96 + LABEL_HEIGHT + GAP) / WHEEL_DELTA;
	ClampScroll();
	return m_nScroll != nOld;
}

int CFolderGrid::ItemInNextRow(int nIndex, int nDirection) const {
	if (nIndex < 0 || nIndex >= (int)m_itemRects.size()) return nIndex;
	const CRect& current = m_itemRects[nIndex];
	int nBest = nIndex, nBestDistance = 0x7FFFFFFF;
	int nTargetRowTop = -1;
	for (int i = nIndex + nDirection; i >= 0 && i < (int)m_itemRects.size(); i += nDirection) {
		const CRect& rect = m_itemRects[i];
		if (rect.top == current.top) continue;
		if (nTargetRowTop < 0) nTargetRowTop = rect.top;
		if (rect.top != nTargetRowTop) break;
		int nDistance = abs(rect.left - current.left);
		if (nDistance < nBestDistance) {
			nBestDistance = nDistance;
			nBest = i;
		}
	}
	return nBest;
}

void CFolderGrid::MoveFocus(int nNewFocus, bool bShift, bool bCtrl) {
	if (m_items.empty()) return;
	nNewFocus = max(0, min((int)m_items.size() - 1, nNewFocus));
	if (bShift) {
		if (m_nAnchor < 0) m_nAnchor = m_nFocus >= 0 ? m_nFocus : nNewFocus;
		SelectRange(m_nAnchor, nNewFocus, false);
	} else if (!bCtrl) {
		m_selection.clear();
		m_selection.insert(nNewFocus);
		m_nAnchor = nNewFocus;
	}
	m_nFocus = nNewFocus;
	EnsureVisible(m_nFocus);
}

CFolderGrid::EAction CFolderGrid::OnKey(int nVirtualKey, bool bCtrl, bool bShift) {
	int nFocus = m_nFocus < 0 ? 0 : m_nFocus;
	int nPage = max(1, m_clientRect.Height() / max(1, S(m_nTileSize96 + LABEL_HEIGHT + GAP))) * m_nColumns;
	switch (nVirtualKey) {
		case VK_LEFT: MoveFocus(nFocus - 1, bShift, bCtrl); return ACTION_REPAINT;
		case VK_RIGHT: MoveFocus(nFocus + 1, bShift, bCtrl); return ACTION_REPAINT;
		case VK_UP: MoveFocus(ItemInNextRow(nFocus, -1), bShift, bCtrl); return ACTION_REPAINT;
		case VK_DOWN: MoveFocus(ItemInNextRow(nFocus, 1), bShift, bCtrl); return ACTION_REPAINT;
		case VK_PRIOR: MoveFocus(nFocus - nPage, bShift, bCtrl); return ACTION_REPAINT;
		case VK_NEXT: MoveFocus(nFocus + nPage, bShift, bCtrl); return ACTION_REPAINT;
		case VK_HOME: MoveFocus(0, bShift, bCtrl); return ACTION_REPAINT;
		case VK_END: MoveFocus((int)m_items.size() - 1, bShift, bCtrl); return ACTION_REPAINT;
		case VK_SPACE:
			if (m_nFocus >= 0) {
				if (m_selection.count(m_nFocus) != 0 && bCtrl) m_selection.erase(m_nFocus);
				else m_selection.insert(m_nFocus);
			}
			return ACTION_REPAINT;
		case VK_RETURN:
			return m_nFocus >= 0 ? ACTION_OPEN : ACTION_NONE;
		case VK_ESCAPE:
			if (m_selection.size() > 1) {
				m_selection.clear();
				if (m_nFocus >= 0) m_selection.insert(m_nFocus);
				return ACTION_REPAINT;
			}
			return ACTION_CLOSE;
		case 'A':
			if (bCtrl) {
				SelectAll();
				return ACTION_REPAINT;
			}
			break;
	}
	return ACTION_NONE;
}

void CFolderGrid::SelectAll() {
	for (int i = 0; i < (int)m_items.size(); i++) m_selection.insert(i);
}

std::vector<CString> CFolderGrid::GetSelection() const {
	std::vector<CString> files;
	for (int nIndex : m_selection) {
		if (nIndex >= 0 && nIndex < (int)m_items.size()) files.push_back(m_items[nIndex].Path);
	}
	return files;
}

CString CFolderGrid::GetFocusedFile() const {
	return (m_nFocus >= 0 && m_nFocus < (int)m_items.size()) ? m_items[m_nFocus].Path : CString();
}
