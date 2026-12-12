#pragma once

#include <atomic>
#include <vector>

class CMainDlg;

// Finds similar and duplicate photos of the current folder (Tools > Find similar photos...).
// A perceptual hash (dHash) of the thumbnail of each file is compared, the scan runs in a background thread.
class CDuplicatesDlg
{
public:
	CDuplicatesDlg(CMainDlg* pMainDlg);

	void DoModal();

private:
	CMainDlg* m_pMainDlg;
	HWND m_hWnd, m_hList, m_hStatus;
	HFONT m_hFont;
	bool m_bDone;
	std::atomic<bool> m_bCancel;
	std::atomic<bool> m_bProgressPosted;
	HANDLE m_hThread;
	std::vector<CString> m_files;
	std::vector<unsigned __int64> m_hashes;
	std::vector<bool> m_hashValid;
	std::vector<__int64> m_fileSizes;
	std::vector<std::vector<size_t>> m_groups;
	std::vector<bool> m_deleted;
	volatile LONG m_nScanned;

	void CreateControls();
	void ShowResult();
	void RecycleSmallerCopies();
	CString GetSelectedFile();
	static unsigned __stdcall ScanThread(void* pParam);
	static LRESULT CALLBACK WndProc(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam);
};
