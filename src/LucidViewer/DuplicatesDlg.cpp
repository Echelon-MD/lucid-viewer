#include "StdAfx.h"
#include "resource.h"
#include "DuplicatesDlg.h"
#include "CoreUtils.h"
#include "MainDlg.h"
#include "FileList.h"
#include "HelpersGUI.h"
#include "NLS.h"
#include "Share.h"
#include "DarkUI.h"
#include <process.h>
#include <bitset>

static const LPCTSTR DUPLICATES_CLASS = _T("LucidViewerDuplicates");
static const UINT WM_SCAN_PROGRESS = WM_APP + 1;
static const UINT WM_SCAN_DONE = WM_APP + 2;
static const int ID_SHOW = 201, ID_RECYCLE = 202, ID_LIST = 203, ID_RECYCLE_SMALLER = 204;
static const int MAX_HASH_DISTANCE = 6; // of 64 bits, smaller is more similar

// Reusable GDI resources for computing dHash (9 x 8 gray pixels) without reallocating DC/DIB per image
class CReusableHasher {
public:
	CReusableHasher() : m_hScreen(NULL), m_hSource(NULL), m_hTarget(NULL), m_hSmall(NULL), m_hOldTarget(NULL), m_pBits(NULL) {
		m_hScreen = ::GetDC(NULL);
		if (m_hScreen != NULL) {
			m_hSource = ::CreateCompatibleDC(m_hScreen);
			m_hTarget = ::CreateCompatibleDC(m_hScreen);
			BITMAPINFO bmi{ 0 };
			bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
			bmi.bmiHeader.biWidth = 9;
			bmi.bmiHeader.biHeight = -8;
			bmi.bmiHeader.biPlanes = 1;
			bmi.bmiHeader.biBitCount = 32;
			m_hSmall = ::CreateDIBSection(m_hScreen, &bmi, DIB_RGB_COLORS, &m_pBits, NULL, 0);
			if (m_hTarget != NULL && m_hSmall != NULL) {
				m_hOldTarget = ::SelectObject(m_hTarget, m_hSmall);
				::SetStretchBltMode(m_hTarget, HALFTONE);
			}
		}
	}
	~CReusableHasher() {
		if (m_hTarget != NULL && m_hOldTarget != NULL) ::SelectObject(m_hTarget, m_hOldTarget);
		if (m_hSmall != NULL) ::DeleteObject(m_hSmall);
		if (m_hSource != NULL) ::DeleteDC(m_hSource);
		if (m_hTarget != NULL) ::DeleteDC(m_hTarget);
		if (m_hScreen != NULL) ::ReleaseDC(NULL, m_hScreen);
	}
	bool Compute(HBITMAP hThumbnail, unsigned __int64& nHash) {
		if (m_hSource == NULL || m_hTarget == NULL || m_hSmall == NULL || m_pBits == NULL) return false;
		BITMAP info;
		if (::GetObject(hThumbnail, sizeof(info), &info) == 0 || info.bmWidth <= 0 || info.bmHeight == 0) return false;
		HGDIOBJ hOldSource = ::SelectObject(m_hSource, hThumbnail);
		::StretchBlt(m_hTarget, 0, 0, 9, 8, m_hSource, 0, 0, info.bmWidth, abs(info.bmHeight), SRCCOPY);
		::GdiFlush();
		::SelectObject(m_hSource, hOldSource);
		const BYTE* p = (const BYTE*)m_pBits;
		nHash = 0;
		for (int y = 0; y < 8; y++) {
			for (int x = 0; x < 8; x++) {
				const BYTE* a = p + (y * 9 + x) * 4;
				const BYTE* b = a + 4;
				int nGrayA = a[0] + 2 * a[1] + a[2], nGrayB = b[0] + 2 * b[1] + b[2];
				nHash = (nHash << 1) | (nGrayA > nGrayB ? 1ULL : 0ULL);
			}
		}
		return true;
	}
private:
	HDC m_hScreen, m_hSource, m_hTarget;
	HBITMAP m_hSmall;
	HGDIOBJ m_hOldTarget;
	void* m_pBits;
};

CDuplicatesDlg::CDuplicatesDlg(CMainDlg* pMainDlg)
	: m_bCancel(false), m_bProgressPosted(false) {
	m_pMainDlg = pMainDlg;
	m_hWnd = m_hList = m_hStatus = NULL;
	m_hFont = NULL;
	m_bDone = false;
	m_hThread = NULL;
	m_nScanned = 0;
}

void CDuplicatesDlg::DoModal() {
	CFileList* pFileList = m_pMainDlg->GetFileList();
	if (pFileList == NULL) {
		return;
	}
	for (const CFileDesc& file : pFileList->GetFileList()) {
		m_files.push_back(file.GetName());
	}
	m_hashes.assign(m_files.size(), 0);
	m_hashValid.assign(m_files.size(), false);
	m_fileSizes.assign(m_files.size(), -1);
	m_deleted.assign(m_files.size(), false);

	HINSTANCE hInstance = ::GetModuleHandle(NULL);
	WNDCLASS wndClass{ 0 };
	wndClass.lpfnWndProc = WndProc;
	wndClass.hInstance = hInstance;
	wndClass.hCursor = ::LoadCursor(NULL, IDC_ARROW);
	wndClass.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
	wndClass.lpszClassName = DUPLICATES_CLASS;
	::RegisterClass(&wndClass);

	HWND hParent = m_pMainDlg->GetHWND();
	int nW = HelpersGUI::ScaleToScreen(640), nH = HelpersGUI::ScaleToScreen(460);
	CRect parentRect;
	::GetWindowRect(hParent, &parentRect);
	// not modal: the main window shows the images selected in the list
	m_hWnd = ::CreateWindowEx(WS_EX_TOOLWINDOW, DUPLICATES_CLASS, CNLS::GetString(_T("Find similar photos")), WS_POPUP | WS_CAPTION | WS_SYSMENU,
		parentRect.right - nW - HelpersGUI::ScaleToScreen(20), parentRect.top + HelpersGUI::ScaleToScreen(80), nW, nH, hParent, NULL, hInstance, this);
	if (m_hWnd == NULL) {
		return;
	}
	CreateControls();
	DarkUI::ApplyToWindow(m_hWnd);
	::ShowWindow(m_hWnd, SW_SHOWNORMAL);
	m_hThread = (HANDLE)_beginthreadex(NULL, 0, ScanThread, this, 0, NULL);
	MSG msg;
	while (!m_bDone && ::GetMessage(&msg, NULL, 0, 0) > 0) {
		if (!::IsDialogMessage(m_hWnd, &msg)) {
			::TranslateMessage(&msg);
			::DispatchMessage(&msg);
		}
	}
	m_bCancel = true;
	if (m_hThread != NULL) {
		::WaitForSingleObject(m_hThread, INFINITE);
		::CloseHandle(m_hThread);
	}
	::DestroyWindow(m_hWnd);
	::DeleteObject(m_hFont);
	::SetActiveWindow(hParent);
}

void CDuplicatesDlg::CreateControls() {
	NONCLIENTMETRICS metrics{ 0 };
	metrics.cbSize = sizeof(metrics);
	::SystemParametersInfo(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
	m_hFont = ::CreateFontIndirect(&metrics.lfMessageFont);
	auto S = [](int n) { return HelpersGUI::ScaleToScreen(n); };
	HINSTANCE hInstance = ::GetModuleHandle(NULL);
	m_hStatus = ::CreateWindow(_T("STATIC"), _T(""), WS_CHILD | WS_VISIBLE | SS_LEFT, S(12), S(10), S(600), S(20), m_hWnd, NULL, hInstance, NULL);
	m_hList = ::CreateWindowEx(WS_EX_CLIENTEDGE, _T("LISTBOX"), _T(""), WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
		S(12), S(36), S(600), S(330), m_hWnd, (HMENU)(INT_PTR)ID_LIST, hInstance, NULL);
	HWND hShow = ::CreateWindow(_T("BUTTON"), CNLS::GetString(_T("Show")), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
		S(12), S(378), S(95), S(28), m_hWnd, (HMENU)(INT_PTR)ID_SHOW, hInstance, NULL);
	HWND hRecycle = ::CreateWindow(_T("BUTTON"), CNLS::GetString(_T("Move to recycle bin")), WS_CHILD | WS_VISIBLE | WS_TABSTOP,
		S(115), S(378), S(165), S(28), m_hWnd, (HMENU)(INT_PTR)ID_RECYCLE, hInstance, NULL);
	HWND hRecycleSmaller = ::CreateWindow(_T("BUTTON"), CNLS::GetString(_T("Recycle smaller copies")), WS_CHILD | WS_VISIBLE | WS_TABSTOP,
		S(288), S(378), S(210), S(28), m_hWnd, (HMENU)(INT_PTR)ID_RECYCLE_SMALLER, hInstance, NULL);
	HWND hClose = ::CreateWindow(_T("BUTTON"), CNLS::GetString(_T("Close")), WS_CHILD | WS_VISIBLE | WS_TABSTOP,
		S(506), S(378), S(106), S(28), m_hWnd, (HMENU)IDCANCEL, hInstance, NULL);
	HWND controls[] = { m_hStatus, m_hList, hShow, hRecycle, hRecycleSmaller, hClose };
	for (HWND hControl : controls) {
		::SendMessage(hControl, WM_SETFONT, (WPARAM)m_hFont, FALSE);
	}
}

unsigned __stdcall CDuplicatesDlg::ScanThread(void* pParam) {
	CDuplicatesDlg* pThis = (CDuplicatesDlg*)pParam;
	::CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
	CReusableHasher hasher;
	for (size_t i = 0; i < pThis->m_files.size() && !pThis->m_bCancel; i++) {
		WIN32_FILE_ATTRIBUTE_DATA data;
		if (::GetFileAttributesEx(pThis->m_files[i], GetFileExInfoStandard, &data)) {
			pThis->m_fileSizes[i] = ((__int64)data.nFileSizeHigh << 32) | data.nFileSizeLow;
		}
		HBITMAP hThumbnail = Share::GetThumbnail(pThis->m_files[i], 64);
		if (hThumbnail != NULL) {
			unsigned __int64 nHash;
			if (hasher.Compute(hThumbnail, nHash)) {
				pThis->m_hashes[i] = nHash;
				pThis->m_hashValid[i] = true;
			}
			::DeleteObject(hThumbnail);
		}
		::InterlockedIncrement(&pThis->m_nScanned);
		if (!pThis->m_bProgressPosted.exchange(true)) {
			::PostMessage(pThis->m_hWnd, WM_SCAN_PROGRESS, 0, 0);
		}
	}
	if (!pThis->m_bCancel) {
		pThis->m_groups = CoreUtils::FindSimilarGroups(pThis->m_hashes, pThis->m_hashValid, MAX_HASH_DISTANCE);
	}
	::CoUninitialize();
	if (!pThis->m_bCancel) {
		::PostMessage(pThis->m_hWnd, WM_SCAN_DONE, 0, 0);
	}
	return 0;
}

void CDuplicatesDlg::ShowResult() {
	::SendMessage(m_hList, LB_RESETCONTENT, 0, 0);
	int nGroups = 0;
	for (const std::vector<size_t>& members : m_groups) {
		std::vector<size_t> active;
		for (size_t nFile : members) {
			if (nFile < m_deleted.size() && !m_deleted[nFile]) active.push_back(nFile);
		}
		if (active.size() < 2) continue;
		nGroups++;
		CString sHeader;
		sHeader.Format(_T("%s %d (%d)"), CNLS::GetString(_T("Group")), nGroups, (int)active.size());
		int nItem = (int)::SendMessage(m_hList, LB_ADDSTRING, 0, (LPARAM)(LPCTSTR)sHeader);
		::SendMessage(m_hList, LB_SETITEMDATA, nItem, (LPARAM)-1);
		for (size_t nFile : active) {
			const CString& sFile = m_files[nFile];
			CString sSize;
			if (m_fileSizes[nFile] >= 0) {
				sSize.Format(_T("  (%.1f MB)"), m_fileSizes[nFile] / (1024.0 * 1024.0));
			}
			CString sLine = CString(_T("      ")) + sFile.Mid(sFile.ReverseFind(_T('\\')) + 1) + sSize;
			nItem = (int)::SendMessage(m_hList, LB_ADDSTRING, 0, (LPARAM)(LPCTSTR)sLine);
			::SendMessage(m_hList, LB_SETITEMDATA, nItem, (LPARAM)nFile);
		}
	}
	CString sStatus;
	if (nGroups == 0) {
		sStatus.Format(CNLS::GetString(_T("No similar photos found in %d files.")), (int)m_files.size());
	} else {
		int nSmallerCount = 0;
		__int64 nSavingsBytes = 0;
		for (const std::vector<size_t>& members : m_groups) {
			__int64 nMaxSize = -2;
			size_t nKeep = SIZE_MAX;
			int nActive = 0;
			for (size_t nFile : members) {
				if (nFile < m_deleted.size() && !m_deleted[nFile]) {
					nActive++;
					if (m_fileSizes[nFile] > nMaxSize) { nMaxSize = m_fileSizes[nFile]; nKeep = nFile; }
				}
			}
			if (nActive < 2) continue;
			for (size_t nFile : members) {
				if (nFile < m_deleted.size() && !m_deleted[nFile] && nFile != nKeep) {
					nSmallerCount++;
					if (m_fileSizes[nFile] > 0) nSavingsBytes += m_fileSizes[nFile];
				}
			}
		}
		sStatus.Format(CNLS::GetString(_T("%d groups of similar photos found in %d files.")), nGroups, (int)m_files.size());
		if (nSmallerCount > 0 && nSavingsBytes > 0) {
			CString sExtra;
			sExtra.Format(_T("  \x00B7  %.1f MB"), nSavingsBytes / (1024.0 * 1024.0));
			sStatus += sExtra;
		}
	}
	::SetWindowText(m_hStatus, sStatus);
}

void CDuplicatesDlg::RecycleSmallerCopies() {
	std::vector<size_t> toRecycle;
	__int64 nTotalBytes = 0;
	for (const std::vector<size_t>& members : m_groups) {
		size_t nKeep = SIZE_MAX;
		__int64 nMaxSize = -2;
		int nActive = 0;
		for (size_t nFile : members) {
			if (nFile >= m_deleted.size() || m_deleted[nFile]) continue;
			nActive++;
			if (m_fileSizes[nFile] > nMaxSize) {
				nMaxSize = m_fileSizes[nFile];
				nKeep = nFile;
			}
		}
		if (nActive < 2 || nKeep == SIZE_MAX) continue;
		for (size_t nFile : members) {
			if (nFile >= m_deleted.size() || m_deleted[nFile] || nFile == nKeep) continue;
			toRecycle.push_back(nFile);
			if (m_fileSizes[nFile] > 0) nTotalBytes += m_fileSizes[nFile];
		}
	}
	if (toRecycle.empty()) return;
	CString sQuestion;
	sQuestion.Format(CNLS::GetString(_T("Move %d smaller duplicate photos (%.1f MB) to the recycle bin? The largest file in each group is kept.")),
		(int)toRecycle.size(), nTotalBytes / (1024.0 * 1024.0));
	if (::MessageBox(m_hWnd, sQuestion, CNLS::GetString(_T("Find similar photos")), MB_YESNO | MB_ICONQUESTION) != IDYES) return;

	std::vector<TCHAR> fromList;
	for (size_t nFile : toRecycle) {
		const CString& sFile = m_files[nFile];
		fromList.insert(fromList.end(), (LPCTSTR)sFile, (LPCTSTR)sFile + sFile.GetLength());
		fromList.push_back(_T('\0'));
	}
	fromList.push_back(_T('\0'));
	SHFILEOPSTRUCT operation{ 0 };
	operation.hwnd = m_hWnd;
	operation.wFunc = FO_DELETE;
	operation.pFrom = fromList.data();
	operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
	if (::SHFileOperation(&operation) == 0 && !operation.fAnyOperationsAborted) {
		for (size_t nFile : toRecycle) m_deleted[nFile] = true;
		ShowResult();
	}
}

CString CDuplicatesDlg::GetSelectedFile() {
	int nItem = (int)::SendMessage(m_hList, LB_GETCURSEL, 0, 0);
	if (nItem < 0) return CString();
	LPARAM nFile = ::SendMessage(m_hList, LB_GETITEMDATA, nItem, 0);
	return (nFile >= 0 && (size_t)nFile < m_files.size()) ? m_files[nFile] : CString();
}

LRESULT CALLBACK CDuplicatesDlg::WndProc(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam) {
	LRESULT lDarkRes = 0;
	if (DarkUI::HandleWndProcMessage(hWnd, nMsg, wParam, lParam, lDarkRes)) {
		return lDarkRes;
	}
	CDuplicatesDlg* pThis = (CDuplicatesDlg*)::GetWindowLongPtr(hWnd, GWLP_USERDATA);
	switch (nMsg) {
		case WM_NCCREATE:
			::SetWindowLongPtr(hWnd, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCT*)lParam)->lpCreateParams);
			break;
		case WM_SCAN_PROGRESS:
			if (pThis != NULL) {
				pThis->m_bProgressPosted = false;
				CString sStatus;
				sStatus.Format(CNLS::GetString(_T("Comparing photos: %d / %d")), (int)pThis->m_nScanned, (int)pThis->m_files.size());
				::SetWindowText(pThis->m_hStatus, sStatus);
			}
			return 0;
		case WM_SCAN_DONE:
			if (pThis != NULL) pThis->ShowResult();
			return 0;
		case WM_COMMAND:
			if (pThis == NULL) break;
			if (LOWORD(wParam) == IDCANCEL) {
				pThis->m_bDone = true;
				::PostMessage(hWnd, WM_NULL, 0, 0);
				return 0;
			}
			if (LOWORD(wParam) == ID_SHOW || LOWORD(wParam) == IDOK || (LOWORD(wParam) == ID_LIST && HIWORD(wParam) == LBN_DBLCLK)) {
				CString sFile = pThis->GetSelectedFile();
				if (!sFile.IsEmpty()) pThis->m_pMainDlg->ShowFile(sFile);
				return 0;
			}
			if (LOWORD(wParam) == ID_RECYCLE_SMALLER) {
				pThis->RecycleSmallerCopies();
				return 0;
			}
			if (LOWORD(wParam) == ID_RECYCLE) {
				int nItem = (int)::SendMessage(pThis->m_hList, LB_GETCURSEL, 0, 0);
				if (nItem < 0) return 0;
				LPARAM nFileIdx = ::SendMessage(pThis->m_hList, LB_GETITEMDATA, nItem, 0);
				if (nFileIdx < 0 || (size_t)nFileIdx >= pThis->m_files.size()) return 0;
				CString sFile = pThis->m_files[nFileIdx];
				if (sFile.IsEmpty()) return 0;
				std::vector<TCHAR> fromList((LPCTSTR)sFile, (LPCTSTR)sFile + sFile.GetLength());
				fromList.push_back(_T('\0'));
				fromList.push_back(_T('\0'));
				SHFILEOPSTRUCT operation{ 0 };
				operation.hwnd = hWnd;
				operation.wFunc = FO_DELETE;
				operation.pFrom = fromList.data();
				operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
				if (::SHFileOperation(&operation) == 0 && !operation.fAnyOperationsAborted) {
					pThis->m_deleted[nFileIdx] = true;
					pThis->ShowResult();
				}
				return 0;
			}
			break;
		case WM_CLOSE:
			if (pThis != NULL) pThis->m_bDone = true;
			::PostMessage(hWnd, WM_NULL, 0, 0);
			return 0;
	}
	return ::DefWindowProc(hWnd, nMsg, wParam, lParam);
}
