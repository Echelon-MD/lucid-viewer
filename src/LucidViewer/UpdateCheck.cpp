#include "StdAfx.h"
#include "UpdateCheck.h"
#include "MessageDef.h"
#include "TextUtils.h"
#include <process.h>
#include <string>


namespace UpdateCheck {

	const LPCTSTR RELEASES_PAGE = _T(""); // offline build: no download page is opened

	// Offline build: there is no update check, nothing is sent anywhere. The answer is always "unknown".
	void StartCheck(HWND hWnd) {
		::PostMessage(hWnd, WM_UPDATE_CHECKED, 0, (LPARAM)new CString());
	}

	int CompareVersions(LPCTSTR sVersion1, LPCTSTR sVersion2) {
		return TextUtils::CompareVersions(sVersion1, sVersion2);
	}
}
