#pragma once

// Text in images: analysis of existing text (colors, ink, size), finding the closest installed font,
// removing text (filling from the background) and drawing new text.

#include "StudioWin.h"

namespace Studio {

	struct TextStyle {
		std::wstring Font = L"Segoe UI";
		float SizePx = 24;          // em size in pixels
		bool Bold = false, Italic = false, Underline = false, Strikeout = false;
		uint32_t Color = 0xFF000000;
		uint32_t Background = 0;    // alpha 0: none, else a filled box behind the text
		bool Shadow = false;        // soft shadow under the text
		uint32_t Outline = 0;       // alpha 0: none, else outline color (2 px)
	};

	struct TextAnalysis {
		RectI Rect;                 // analysed area
		uint32_t TextColor = 0xFF000000, BackColor = 0xFFFFFFFF;
		bool FlatBackground = true; // the background is one color (filled directly instead of inpainted)
		Mask Ink;                   // coverage of the text, size of the image
		RectI InkBounds;
		bool Valid() const { return !InkBounds.Empty(); }
	};

	// Separates the text from its background inside r (one or a few lines of text)
	TextAnalysis AnalyzeText(const Image& img, const RectI& r);

	struct FontMatch {
		TextStyle Style;            // font, size, bold/italic, color
		float Score = 0;            // 0..1
		float OriginX = 0, OriginY = 0; // where DrawText must start to put the text where the original text is
	};

	// Compares the text rendered in installed fonts with the analysed ink. text: the recognized text (OCR).
	// bAllFonts: every installed font family (slower), else a list of common fonts. Best match first.
	std::vector<FontMatch> MatchFont(const TextAnalysis& a, const std::wstring& text, bool bAllFonts, int nResults = 6);

	// Removes the analysed text: flat background filled with its color, else inpainted
	void EraseText(Image& img, const TextAnalysis& a);

	// Draws text, (x, y) is the origin of the layout box (top left). Multi line text with '\n'. Returns the box.
	RectI DrawText(Image& img, const std::wstring& text, const TextStyle& style, float x, float y);
	// Size of the text box without drawing
	RectI MeasureText(const std::wstring& text, const TextStyle& style);

	// Installed font families (sorted)
	std::vector<std::wstring> InstalledFonts();
}
