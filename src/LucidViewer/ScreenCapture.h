#pragma once

// Screenshot tool: frozen screen with a selection, drawing tools, copy, save, open in the viewer and text recognition (OCR).
// It runs in its own process: once (/capture, /capturetext) or resident in the notification area with global hotkeys (/tray).
namespace ScreenCapture {

	// MODE_INSTANT: the whole screen is saved at once, without the overlay (for games: no window takes the focus)
	enum EMode { MODE_CAPTURE, MODE_TEXT, MODE_INSTANT };

	// True if the command line starts the screenshot tool (/tray, /capture, /capturetext)
	bool IsCommandLine(LPCTSTR sCommandLine);

	// Runs the screenshot tool as given on the command line, returns the exit code
	int RunCommandLine(LPCTSTR sCommandLine);

	// Starts the screenshot tool in a new process (from the viewer), optionally after nDelaySeconds
	void Start(EMode eMode, int nDelaySeconds = 0);
	void StartTray();

	// Folder of the saved screenshots (setting ScreenshotFolder, else Pictures\Screenshots)
	CString GetScreenshotFolder();
}
