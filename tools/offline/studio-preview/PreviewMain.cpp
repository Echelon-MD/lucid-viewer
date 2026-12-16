// Studio preview: the editor and the free collage of Lucid Viewer as one portable program, before the full
// program (viewer, screenshot tool, Windows OCR) is built with Visual Studio. No installation, no network.
//   LucidViewer-Studio.exe [file]      editor (with an image file: opens it)
//   LucidViewer-Studio.exe /collage    free collage
#include "StudioWin.h"
#include "Studio.h"
#include <string>
int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
	Studio::Host host;
	host.Ocr = [](const uint32_t*, int, int, std::vector<Studio::OcrWord>&, std::wstring& error) {
		error = L"Bu önizlemede yazı tanıma (Windows OCR) yok; tam programda olacak.";
		return false;
	};
	Studio::SetHost(host); // save folder: Pictures\Lucid Viewer, colors: dark theme, blue
	int argc = 0;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	std::wstring a1 = argc > 1 ? argv[1] : L"";
	if (a1 == L"/collage" || a1 == L"-collage") Studio::RunCollage(NULL, {});
	else if (!a1.empty()) Studio::RunEditorFile(NULL, a1);
	else Studio::RunEditorEmpty(NULL);
	LocalFree(argv);
	CoUninitialize();
	return 0;
}
