// Connects Lucid Viewer Studio (editor, collage) with the services of the program: text recognition (Windows OCR)
// and opening files in the viewer. Compiled without the precompiled header, like Ocr.cpp.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include "Studio/Studio.h"
#include "Ocr.h"
#include "StudioHost.h"
#include "DarkUI.h"

namespace StudioHost {

	void Install() {
		Studio::Host host;
		host.Ocr = [](const uint32_t* bgra, int width, int height, std::vector<Studio::OcrWord>& words, std::wstring& error) {
			std::vector<Ocr::CWord> found;
			// 4 channels BGRA, no row padding
			if (!Ocr::RecognizeWords(bgra, width, height, 4, found, error)) return false;
			for (const Ocr::CWord& w : found) {
				Studio::OcrWord o;
				o.Text = w.Text;
				o.Left = w.Left; o.Top = w.Top; o.Width = w.Width; o.Height = w.Height;
				o.Line = w.Line;
				words.push_back(o);
			}
			return true;
		};
		host.OpenInViewer = [](const std::wstring& path) {
			wchar_t exe[MAX_PATH];
			if (::GetModuleFileNameW(NULL, exe, MAX_PATH) == 0) return;
			std::wstring args = L"\"" + path + L"\"";
			::ShellExecuteW(NULL, L"open", exe, args.c_str(), NULL, SW_SHOWNORMAL);
		};
		// the editor and collage windows use the colors of the viewer: dark / light, accent color, background tone
		host.Theme = [](Studio::ThemeColors& c) {
			const DarkUI::CPalette& p = DarkUI::Colors();
			auto rgb = [](COLORREF v) { return ((uint32_t)GetRValue(v) << 16) | ((uint32_t)GetGValue(v) << 8) | GetBValue(v); };
			c.Window = rgb(p.Window); c.Surface = rgb(p.Surface); c.Control = rgb(p.Control); c.ControlHot = rgb(p.ControlHot);
			c.Text = rgb(p.Text); c.SubText = rgb(p.SubText); c.Border = rgb(p.Border); c.Accent = rgb(p.Accent); c.Danger = rgb(p.Danger);
			c.Dark = DarkUI::IsDark();
		};
		Studio::SetHost(host);
	}
}
