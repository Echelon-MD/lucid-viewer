#pragma once

// Lucid Viewer Studio: public interface for the rest of the program (viewer and screenshot tool).
// Only standard headers and windows.h, so it can be included next to ATL/WTL.

#include <windows.h>
#include <string>
#include <vector>
#include <functional>
#include <cstdint>

namespace Studio {

	struct OcrWord {
		std::wstring Text;
		float Left = 0, Top = 0, Width = 0, Height = 0;
		int Line = 0;
	};

	// Services of the program that the Studio uses. All optional.
	// Colors of the interface, 0xRRGGBB (from the viewer's theme: dark / light, accent color, background tone)
	struct ThemeColors {
		uint32_t Window = 0x1A1A1D, Surface = 0x141417, Control = 0x26262B, ControlHot = 0x323239, Text = 0xF0F0F4,
			SubText = 0x989AA5, Border = 0x303038, Accent = 0x4CA3FF, Danger = 0xC43842;
		bool Dark = true;
	};

	struct Host {
		// Text recognition of 32 bit BGRA pixels (rows without padding). Returns false with error on failure.
		std::function<bool(const uint32_t* bgra, int width, int height, std::vector<OcrWord>& words, std::wstring& error)> Ocr;
		// Opens an image file in the viewer
		std::function<void(const std::wstring& path)> OpenInViewer;
		// Folder for saving (default: Pictures\Lucid Viewer)
		std::wstring SaveFolder;
		// Colors of the interface; asked before each paint, so a changed theme shows at once
		std::function<void(ThemeColors& colors)> Theme;
	};
	void SetHost(const Host& host);
	// repaints the open editor and collage windows (after the theme changed)
	void NotifyThemeChanged();

	// Editor window, runs modal with its own message loop until it is closed (the owner is disabled meanwhile).
	// bgra: 32 bit pixels B, G, R, A, straight alpha, rows without padding.
	void RunEditor(HWND hOwner, const uint32_t* bgra, int width, int height, const std::wstring& title);
	void RunEditorFile(HWND hOwner, const std::wstring& path);
	void RunEditorEmpty(HWND hOwner);

	// Free collage window (modal like the editor), optionally starting with some image files
	void RunCollage(HWND hOwner, const std::vector<std::wstring>& files);

	// Saves every monitor of a full screen capture as its own PNG in a background thread.
	// bgra: the whole virtual screen, monitors in the coordinates of that bitmap. WaitMonitorSaves blocks until done.
	void SaveMonitorsAsync(const uint32_t* bgra, int width, int height, const std::vector<RECT>& monitors, const std::wstring& folder);
	void WaitMonitorSaves();
}
