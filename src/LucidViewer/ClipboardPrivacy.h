#pragma once

// Lucid Viewer: screenshots and recognized text can contain private data. Content copied by the program is not
// uploaded to the cloud clipboard of Windows (sync to other devices). The local clipboard history (Win+V) still works.
// Call while the clipboard is open, after SetClipboardData.
#include <windows.h>

inline void ExcludeFromCloudClipboard() {
	static const UINT s_cf = ::RegisterClipboardFormatW(L"CanUploadToCloudClipboard");
	if (s_cf == 0) return;
	HGLOBAL h = ::GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
	if (h == NULL) return;
	DWORD* p = (DWORD*)::GlobalLock(h);
	if (p != NULL) { *p = 0; ::GlobalUnlock(h); }
	if (::SetClipboardData(s_cf, h) == NULL) ::GlobalFree(h);
}
