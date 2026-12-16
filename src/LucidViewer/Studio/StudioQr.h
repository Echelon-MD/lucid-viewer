#pragma once

// QR codes (quirc, ISC license) and links (web addresses and e-mail addresses in recognized text)

#include "StudioCore.h"

namespace Studio {

	struct QrCode {
		std::wstring Text;
		RectI Rect;        // position in the image
	};

	// All QR codes in the image (also small, inverted and slightly blurred ones: several scales are tried)
	std::vector<QrCode> ScanQr(const Image& img);

	// Web addresses (http, https, www., known domain endings) and e-mail addresses in the text, without duplicates
	std::vector<std::wstring> FindLinks(const std::wstring& text);

	// True if the text looks like a web address (for "open" or "copy as link")
	bool IsWebAddress(const std::wstring& s);
}
