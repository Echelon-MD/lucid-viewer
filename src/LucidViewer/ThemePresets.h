#pragma once
// Lucid Viewer: accent colors and background tones of the interface, shared by the viewer (DarkUI) and the
// Studio windows. Header only, no Windows dependency.

#include <cstdint>
#include <cmath>

namespace ThemePresets {

	struct Rgb { uint8_t R, G, B; };

	struct Accent {
		const wchar_t* Key;   // value of AccentColor in the INI file
		const wchar_t* Name;  // English menu text (translated by strings_xx.txt)
		Rgb Dark;             // on the dark theme: bright enough to read on dark gray
		Rgb Light;            // on the light theme: dark enough for white text
	};

	static const Accent ACCENTS[] = {
		{ L"blue",   L"Blue",   {  76, 163, 255 }, {   0, 103, 192 } },
		{ L"teal",   L"Teal",   {  38, 198, 190 }, {   0, 122, 122 } },
		{ L"green",  L"Green",  {  86, 202, 120 }, {  16, 124,  65 } },
		{ L"purple", L"Purple", { 170, 132, 255 }, { 108,  72, 200 } },
		{ L"pink",   L"Pink",   { 255, 112, 182 }, { 191,  26, 110 } },
		{ L"red",    L"Red",    { 255, 102,  98 }, { 192,  40,  40 } },
		{ L"orange", L"Orange", { 255, 152,  64 }, { 196,  78,  12 } },
		{ L"gold",   L"Gold",   { 236, 196,  64 }, { 146, 104,   0 } },
	};
	static const int ACCENT_COUNT = (int)(sizeof(ACCENTS) / sizeof(ACCENTS[0]));
	static const wchar_t* const ACCENT_SYSTEM = L"system";  // the Windows accent color

	enum ETone { TONE_NEUTRAL = 0, TONE_TINTED = 1, TONE_BLACK = 2, TONE_COUNT = 3 };
	static const wchar_t* const TONE_KEYS[TONE_COUNT] = { L"neutral", L"tinted", L"black" };
	static const wchar_t* const TONE_NAMES[TONE_COUNT] = { L"Neutral gray", L"Tinted with the accent color", L"Black" };

	inline bool SameKey(const wchar_t* a, const wchar_t* b) {
		if (a == nullptr || b == nullptr) return false;
		for (; *a && *b; a++, b++) {
			wchar_t ca = (*a >= L'A' && *a <= L'Z') ? (wchar_t)(*a + 32) : *a;
			wchar_t cb = (*b >= L'A' && *b <= L'Z') ? (wchar_t)(*b + 32) : *b;
			if (ca != cb) return false;
		}
		return *a == 0 && *b == 0;
	}

	// index into ACCENTS, -1 for "system", 0 (blue) for unknown values
	inline int FindAccent(const wchar_t* key) {
		if (SameKey(key, ACCENT_SYSTEM)) return -1;
		for (int i = 0; i < ACCENT_COUNT; i++) if (SameKey(key, ACCENTS[i].Key)) return i;
		return 0;
	}

	inline ETone FindTone(const wchar_t* key) {
		for (int i = 0; i < TONE_COUNT; i++) if (SameKey(key, TONE_KEYS[i])) return (ETone)i;
		return TONE_NEUTRAL;
	}

	inline Rgb Mix(Rgb a, Rgb b, float t) {
		auto m = [t](uint8_t x, uint8_t y) { return (uint8_t)(x + (y - x) * t + 0.5f); };
		return Rgb{ m(a.R, b.R), m(a.G, b.G), m(a.B, b.B) };
	}

	inline float Luminance(Rgb c) {
		auto lin = [](uint8_t v) { float f = v / 255.0f; return f <= 0.04045f ? f / 12.92f : (float)std::pow((f + 0.055f) / 1.055f, 2.4f); };
		return 0.2126f * lin(c.R) + 0.7152f * lin(c.G) + 0.0722f * lin(c.B);
	}

	// text color with the higher contrast on the given background (WCAG contrast ratio)
	inline Rgb TextOn(Rgb bg) {
		const Rgb dark{ 12, 14, 18 }, light{ 255, 255, 255 };
		float l = Luminance(bg);
		float withDark = (l + 0.05f) / (Luminance(dark) + 0.05f);
		float withLight = (Luminance(light) + 0.05f) / (l + 0.05f);
		return withDark > withLight ? dark : light;
	}
}
