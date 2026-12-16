// LucidViewer.cpp : main entry point for LucidViewer.exe

#include "stdafx.h"
#include <locale.h>
#include <gdiplus.h>
#include "resource.h"
#include "MainDlg.h"
#include "SettingsProvider.h"
#include "StartupTrace.h"
#include "Converter.h"
#include "ScreenCapture.h"
#include "UITest.h"

#include <dbghelp.h>
#include "StudioHost.h"

// _CrtDumpMemoryLeaks

CAppModule _Module;

static HWND _HWNDOtherInstance = NULL;

static BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lParam) {
	// the main window of a running instance carries this property, also on the start screen where the title has no file name
	if (::GetProp(hwnd, MAIN_WINDOW_PROP) != NULL) {
		_HWNDOtherInstance = hwnd;
		return FALSE;
	}
	return TRUE;
}

// Brings the window of the running instance to the front, restored if it was minimized. The new process was started
// by the user and may set the foreground window.
static void ActivateOtherInstance(HWND hWnd) {
	if (::IsIconic(hWnd)) {
		::ShowWindowAsync(hWnd, SW_RESTORE);
	}
	::SetForegroundWindow(hWnd);
}

static CString ParseCommandLineForStartupFile(LPCTSTR sCommandLine) { 
	CString sStartupFile = sCommandLine;
	if (sStartupFile.GetLength() == 0) {
		return CString(_T(""));
	}
	if (sCommandLine[0] == _T('/')) { // parameter
		return CString(_T(""));
	}

	// Extract the startup file or directory from the command line parameter string
	int nHyphen = sStartupFile.Find(_T('"'));
	if (nHyphen == -1) {
		// not enclosed with "", use part until first space is found
		int nSpace = sStartupFile.Find(_T(' '));
		if (nSpace > 0) {
			sStartupFile = sStartupFile.Left(nSpace);
		} // else we use the whole command line (as there is no space character in it)
	} else {
		// enclosed in "", take first string enclosed in ""
		int nHyphenNext = sStartupFile.Find(_T('"'), nHyphen + 1);
		if (nHyphenNext > nHyphen) {
			sStartupFile = sStartupFile.Mid(nHyphen + 1, nHyphenNext - nHyphen - 1);
		}
	}
	// if it's a directory, add a trailing backslash
	if (sStartupFile.GetLength() > 0) {
		DWORD nAttributes = ::GetFileAttributes(sStartupFile);
		if (nAttributes != INVALID_FILE_ATTRIBUTES && (nAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
			if (sStartupFile[sStartupFile.GetLength() -1] != _T('\\')) {
				sStartupFile += _T('\\');
			}
		}
	}

	if (sStartupFile.Find(_T('\\')) == -1)
		return _T(".\\") + sStartupFile;

	return sStartupFile;
}

static int ParseCommandLineForAutostart(LPCTSTR sCommandLine) {
	LPCTSTR sAutoStart = Helpers::stristr(sCommandLine, _T("/slideshow"));
	if (sAutoStart == NULL) {
		return 0;
	}
	int interval = _ttoi(sAutoStart + _tcslen(_T("/slideshow")));
	return (interval == 0) ? 5 : interval;
}

static bool ParseCommandLineForFullScreen(LPCTSTR sCommandLine) {
	return Helpers::stristr(sCommandLine, _T("/fullscreen")) != NULL;
}

// '/newwindow': opens a window of its own also in single instance mode (Open in new window)
static bool ParseCommandLineForNewWindow(LPCTSTR sCommandLine) {
	return Helpers::stristr(sCommandLine, _T("/newwindow")) != NULL;
}

static bool ParseCommandLineForAutoExit(LPCTSTR sCommandLine) {
	return Helpers::stristr(sCommandLine, _T("/autoexit")) != NULL;
}

static int ParseCommandLineForDisplayMonitor(LPCTSTR sCommandLine) {
	LPCTSTR sMonitor = Helpers::stristr(sCommandLine, _T("/monitor"));
	if (sMonitor == NULL) {
		return -1;
	}
	return _ttoi(sMonitor + _tcslen(_T("/monitor")));
}

static Helpers::ESorting ParseCommandLineForSorting(LPCTSTR sCommandLine) {
	LPCTSTR sSorting = Helpers::stristr(sCommandLine, _T("/order"));
	if (sSorting == NULL) {
		return Helpers::FS_Undefined;
	}
	LPCTSTR sSortingMode = sSorting + _tcslen(_T("/order"));
	if (sSortingMode[0] != 0) {
		return 
			(_totupper(sSortingMode[1]) == _T('M')) ? Helpers::FS_LastModTime :
			(_totupper(sSortingMode[1]) == _T('C')) ? Helpers::FS_CreationTime :
			(_totupper(sSortingMode[1]) == _T('N')) ? Helpers::FS_FileName :
			(_totupper(sSortingMode[1]) == _T('Z')) ? Helpers::FS_Random :
			(_totupper(sSortingMode[1]) == _T('S')) ? Helpers::FS_FileSize : Helpers::FS_Undefined;
	}
	return Helpers::FS_Undefined; 
}

static Helpers::ETransitionEffect ParseCommandLineForSlideShowEffect(LPCTSTR sCommandLine) {
	LPCTSTR sEffect = Helpers::stristr(sCommandLine, _T("/effect"));
	if (sEffect == NULL) {
		return (Helpers::ETransitionEffect)(-1);
	}
	sEffect = sEffect + _tcslen(_T("/effect")) + 1;
	LPCTSTR posSpace = _tcschr(sEffect, _T(' '));
	CString effect = (posSpace == NULL) ? CString(sEffect) : CString(sEffect, (int)(posSpace - sEffect));
	return Helpers::ConvertTransitionEffectFromString(effect);
}

static int ParseCommandLineForTransitionTime(LPCTSTR sCommandLine) {
	LPCTSTR sTransitionTime = Helpers::stristr(sCommandLine, _T("/transitiontime"));
	if (sTransitionTime == NULL) {
		return 0;
	}
	return max(100, min(5000, _ttoi(sTransitionTime + _tcslen(_T("/transitiontime")))));
}

// Writes a minidump to the data folder of the program (%APPDATA%\LucidViewer) when the program crashes, also in release
// builds. The file stays on this PC, it is not sent anywhere. dbghelp.dll is loaded from the system folder only when needed.
static CRITICAL_SECTION s_lock;

static BOOL GenerateDump(EXCEPTION_POINTERS* pExceptionPointers)
{
	typedef BOOL(WINAPI* MiniDumpWriteDumpFunc)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
		PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);
	HMODULE hDbgHelp = ::LoadLibrary(Helpers::SystemProgramPath(_T("dbghelp.dll")));
	MiniDumpWriteDumpFunc pWriteDump = hDbgHelp == NULL ? NULL : (MiniDumpWriteDumpFunc)::GetProcAddress(hDbgHelp, "MiniDumpWriteDump");
	if (pWriteDump == NULL) {
		return FALSE;
	}

	SYSTEMTIME stLocalTime;
	::GetLocalTime(&stLocalTime);

	CString fileName;
	fileName.Format(_T("%s%s-%04d%02d%02d-%02d%02d%02d-%ld-%ld.dmp"),
		Helpers::AppDataPath(), _T("Lucid Viewer"),
		stLocalTime.wYear, stLocalTime.wMonth, stLocalTime.wDay,
		stLocalTime.wHour, stLocalTime.wMinute, stLocalTime.wSecond,
		::GetCurrentProcessId(), ::GetCurrentThreadId());

	::CreateDirectory(Helpers::AppDataPath(), NULL);
	HANDLE hDumpFile = ::CreateFile(fileName, GENERIC_READ | GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
	if (hDumpFile == INVALID_HANDLE_VALUE) {
		return FALSE;
	}

	MINIDUMP_EXCEPTION_INFORMATION ExpParam;
	ExpParam.ThreadId = ::GetCurrentThreadId();
	ExpParam.ExceptionPointers = pExceptionPointers;
	ExpParam.ClientPointers = TRUE;

	// no image data in release builds: only stacks and thread information
#ifdef DEBUG
	MINIDUMP_TYPE eType = MiniDumpWithDataSegs;
#else
	MINIDUMP_TYPE eType = (MINIDUMP_TYPE)(MiniDumpNormal | MiniDumpWithThreadInfo);
#endif
	BOOL bOk = pWriteDump(::GetCurrentProcess(), ::GetCurrentProcessId(), hDumpFile, eType, &ExpParam, NULL, NULL);
	::CloseHandle(hDumpFile);
	return bOk;
}

static LONG WINAPI CrashHandler(EXCEPTION_POINTERS * pExceptionInfo)
{
	::EnterCriticalSection(&s_lock);
	BOOL bDumpWritten = GenerateDump(pExceptionInfo);
	if (Helpers::stristr(::GetCommandLine(), _T("/silent")) != NULL)
	{
		// conversions from scripts: no window, the exit code is the exception code
	}
	else if (bDumpWritten)
	{
		::MessageBox(NULL, CString(_T("Unhandled exception\nMinidump file written to:\n")) + Helpers::AppDataPath(), _T("Unhandled exception"), MB_OK);
	}
	else
	{
		::MessageBox(NULL, _T("Unhandled exception\nError writing minidump file"), _T("Error writing minidump"), MB_OK);
	}
	::LeaveCriticalSection(&s_lock);
	return EXCEPTION_EXECUTE_HANDLER;
}

int WINAPI _tWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, LPTSTR lpstrCmdLine, int /*nCmdShow*/)
{
	// DLLs are not loaded from the current folder (often the folder of the opened image), only from the folder of
	// the program and the system folders
	::SetDllDirectory(_T(""));
	::SetSearchPathMode(BASE_SEARCH_PATH_ENABLE_SAFE_SEARCHMODE | BASE_SEARCH_PATH_PERMANENT);
	// Lucid Viewer: DLLs loaded later come only from the program folder and System32 (not from PATH or the current
	// folder); no DLLs from network shares or with a low integrity label; DLL names of Windows prefer System32.
	{
		typedef BOOL(WINAPI* SetDefaultDllDirectoriesFn)(DWORD);
		typedef BOOL(WINAPI* SetProcessMitigationPolicyFn)(int, PVOID, SIZE_T);
		HMODULE hKernel = ::GetModuleHandle(_T("kernel32.dll"));
		SetDefaultDllDirectoriesFn pSetDefault = (SetDefaultDllDirectoriesFn)::GetProcAddress(hKernel, "SetDefaultDllDirectories");
		if (pSetDefault != NULL) pSetDefault(0x00000200 | 0x00000800 | 0x00000400); // APPLICATION_DIR | SYSTEM32 | USER_DIRS
		SetProcessMitigationPolicyFn pSetPolicy = (SetProcessMitigationPolicyFn)::GetProcAddress(hKernel, "SetProcessMitigationPolicy");
		if (pSetPolicy != NULL) {
			DWORD nImageLoadPolicy = 0x1 | 0x2 | 0x4; // NoRemoteImages | NoLowMandatoryLabelImages | PreferSystem32Images
			pSetPolicy(10 /* ProcessImageLoadPolicy */, &nImageLoadPolicy, sizeof(nImageLoadPolicy));
		}
	}

	HRESULT hRes = ::CoInitialize(NULL);
	StudioHost::Install();
	StartupTrace::Mark("WinMain, COM");

	::InitializeCriticalSection(&s_lock);
	::SetUnhandledExceptionFilter(CrashHandler);

	// started again by this program (restart after settings were changed): first the old process must have ended
	Helpers::WaitForProcessFromCommandLine(lpstrCmdLine);

	// use the locale from the operating system, however for numeric input/output always use 'C' locale
	// with the OS locale the INI file can not be read correctly (due to the different decimal point characters)
	_tsetlocale(LC_ALL, _T(""));
	_tsetlocale(LC_NUMERIC, _T("C"));

	srand(::GetTickCount());

	// this resolves ATL window thunking problem when Microsoft Layer for Unicode (MSLU) is used
	::DefWindowProc(NULL, 0, 0, 0L);

	AtlInitCommonControls(ICC_BAR_CLASSES);	// add flags to support other controls

	hRes = _Module.Init(NULL, hInstance);
	ATLASSERT(SUCCEEDED(hRes));

	// Explorer context menu conversions run without window and without the single instance handling
	if (Converter::IsConverterCommandLine(lpstrCmdLine)) {
		Gdiplus::GdiplusStartupInput gdiplusStartupInput;
		ULONG_PTR gdiplusToken;
		Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);
		int nExitCode = Converter::RunCommandLine();
		Gdiplus::GdiplusShutdown(gdiplusToken);
		_Module.Term();
		::CoUninitialize();
		return nExitCode;
	}

	// the screenshot tool runs in its own process, also without the single instance handling
	if (ScreenCapture::IsCommandLine(lpstrCmdLine)) {
		Gdiplus::GdiplusStartupInput gdiplusStartupInput;
		ULONG_PTR gdiplusToken;
		Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);
		int nExitCode = ScreenCapture::RunCommandLine(lpstrCmdLine);
		Gdiplus::GdiplusShutdown(gdiplusToken);
		_Module.Term();
		::CoUninitialize();
		return nExitCode;
	}

	// pictures of the windows for testing, without the screen
	if (UITest::IsCommandLine(lpstrCmdLine)) {
		Gdiplus::GdiplusStartupInput gdiplusStartupInput;
		ULONG_PTR gdiplusToken;
		Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);
		int nExitCode = UITest::Run(::GetCommandLine());
		Gdiplus::GdiplusShutdown(gdiplusToken);
		_Module.Term();
		::CoUninitialize();
		return nExitCode;
	}

	CString sStartupFile = ParseCommandLineForStartupFile(lpstrCmdLine);
	int nAutostartSlideShow = (sStartupFile.GetLength() == 0) ? 0 : ParseCommandLineForAutostart(lpstrCmdLine);
	bool bForceFullScreen = ParseCommandLineForFullScreen(lpstrCmdLine);
	bool bAutoExit = ParseCommandLineForAutoExit(lpstrCmdLine);
	Helpers::ESorting eSorting = ParseCommandLineForSorting(lpstrCmdLine);
	Helpers::ETransitionEffect eTransitionEffect = ParseCommandLineForSlideShowEffect(lpstrCmdLine);
	int nTransitionTime = ParseCommandLineForTransitionTime(lpstrCmdLine);
	int nDisplayMonitor = ParseCommandLineForDisplayMonitor(lpstrCmdLine);

	// Searches for other instances and terminates them
	bool bFileLoadedByExistingInstance = false;
	HANDLE hMutex = ::CreateMutex(NULL, FALSE, _T("LucidViewer.Instance"));
	if (::GetLastError() == ERROR_ALREADY_EXISTS && !ParseCommandLineForNewWindow(lpstrCmdLine)) {
		::EnumWindows((WNDENUMPROC)EnumWindowsProc, 0);
		if (_HWNDOtherInstance != NULL) {
			// Other instance found, send the filename to be loaded to this instance
			COPYDATASTRUCT copyData{ 0 };
			copyData.dwData = KEY_MAGIC;
			copyData.cbData = (sStartupFile.GetLength() + 1) * sizeof(TCHAR);
			copyData.lpData = (LPVOID)(LPCTSTR)sStartupFile;
			ULONG_PTR result = 0;
			PDWORD_PTR resultPtr = &result;
			LRESULT res = ::SendMessageTimeout(_HWNDOtherInstance, WM_COPYDATA, 0, (LPARAM)&copyData, 0, 250, resultPtr);
			bFileLoadedByExistingInstance = res != 0 && *resultPtr == (ULONG_PTR)KEY_MAGIC;
			if (bFileLoadedByExistingInstance) {
				ActivateOtherInstance(_HWNDOtherInstance);
			}
		}
	}

	int nRet = 0;
	//Run application
	if (!bFileLoadedByExistingInstance) {
		// Initialize GDI+
		Gdiplus::GdiplusStartupInput gdiplusStartupInput;
		ULONG_PTR gdiplusToken;
		Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);

		StartupTrace::Mark("GDI+ started");
		{
			// own scope: the main window and everything it owns (start screen thumbnails, drawings) holds GDI+ objects,
			// they must be deleted before GDI+ is shut down
			CMainDlg dlgMain(bForceFullScreen);
			StartupTrace::Mark("CMainDlg constructed");

			dlgMain.SetStartupInfo(sStartupFile, nAutostartSlideShow, eSorting, eTransitionEffect, nTransitionTime, bAutoExit, nDisplayMonitor);

			try {
				nRet = (int)dlgMain.DoModal();
				if (CSettingsProvider::This().StickyWindowSize() && !dlgMain.IsFullScreenMode()) {
					CSettingsProvider::This().SaveStickyWindowRect(dlgMain.WindowRectOnClose());
				}
				::ShowCursor(TRUE);
			}
			catch (...) {
				::ShowCursor(TRUE);
			}
		}

		// Shut down GDI+
		Gdiplus::GdiplusShutdown(gdiplusToken);
	}

	::CloseHandle(hMutex);

	_Module.Term();
	::CoUninitialize();

	return nRet;
}

