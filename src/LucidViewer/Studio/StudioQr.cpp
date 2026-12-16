// Lucid Viewer Studio: QR codes and links (no Windows dependency)
#include "StudioQr.h"
#include "quirc/quirc.h"
#include <cwctype>
#include <cstring>

namespace Studio {

	static std::wstring DecodePayload(const uint8_t* p, int n) {
		// UTF-8 when valid, else Latin-1
		std::wstring out;
		bool ok = true;
		for (int i = 0; i < n && ok;) {
			uint8_t c = p[i];
			int len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
			if (len == 0 || i + len > n) { ok = false; break; }
			uint32_t cp = len == 1 ? c : len == 2 ? (c & 0x1F) : len == 3 ? (c & 0x0F) : (c & 0x07);
			for (int k = 1; k < len; k++) {
				if ((p[i + k] & 0xC0) != 0x80) { ok = false; break; }
				cp = (cp << 6) | (p[i + k] & 0x3F);
			}
			if (!ok) break;
			if (cp >= 0x10000) {
				cp -= 0x10000;
				out += (wchar_t)(0xD800 + (cp >> 10));
				out += (wchar_t)(0xDC00 + (cp & 0x3FF));
			} else {
				out += (wchar_t)cp;
			}
			i += len;
		}
		if (ok) return out;
		out.clear();
		for (int i = 0; i < n; i++) out += (wchar_t)p[i];
		return out;
	}

	static void ScanGray(const std::vector<uint8_t>& gray, int w, int h, double scale, std::vector<QrCode>& found) {
		struct quirc* q = quirc_new();
		if (!q) return;
		if (quirc_resize(q, w, h) < 0) { quirc_destroy(q); return; }
		int qw = 0, qh = 0;
		uint8_t* buf = quirc_begin(q, &qw, &qh);
		memcpy(buf, gray.data(), (size_t)w * h);
		quirc_end(q);
		int count = quirc_count(q);
		for (int i = 0; i < count; i++) {
			struct quirc_code code;
			struct quirc_data data;
			quirc_extract(q, i, &code);
			quirc_decode_error_t err = quirc_decode(&code, &data);
			if (err == QUIRC_ERROR_DATA_ECC) {
				// a mirrored code
				quirc_flip(&code);
				err = quirc_decode(&code, &data);
			}
			if (err) continue;
			std::wstring text = DecodePayload(data.payload, data.payload_len);
			bool dup = false;
			for (const QrCode& f : found) if (f.Text == text) dup = true;
			if (dup) continue;
			int x0 = code.corners[0].x, x1 = x0, y0 = code.corners[0].y, y1 = y0;
			for (int k = 1; k < 4; k++) {
				x0 = std::min(x0, code.corners[k].x); x1 = std::max(x1, code.corners[k].x);
				y0 = std::min(y0, code.corners[k].y); y1 = std::max(y1, code.corners[k].y);
			}
			QrCode r;
			r.Text = text;
			r.Rect = RectI((int)(x0 / scale), (int)(y0 / scale), (int)((x1 - x0) / scale) + 1, (int)((y1 - y0) / scale) + 1);
			found.push_back(r);
		}
		quirc_destroy(q);
	}

	std::vector<QrCode> ScanQr(const Image& img) {
		std::vector<QrCode> found;
		if (img.Empty()) return found;
		const double scales[] = { 1.0, 0.5, 2.0, 0.33 };
		for (double s : scales) {
			int w = (int)(img.W * s), h = (int)(img.H * s);
			if (w < 21 || h < 21 || (long long)w * h > 40000000LL) continue;
			// enlarging is for tiny codes in small images; a large screenshot would take long (33 MP at 4K)
			if (s > 1.0 && (long long)img.W * img.H > 4000000LL) continue;
			Image im = s == 1.0 ? img : Scale(img, w, h);
			std::vector<uint8_t> gray((size_t)w * h);
			for (size_t i = 0; i < gray.size(); i++) {
				uint32_t c = im.Px[i];
				float a = ChA(c) / 255.0f;
				gray[i] = (uint8_t)std::min(255.0f, Luma(c) * a + 255 * (1 - a));
			}
			ScanGray(gray, w, h, s, found);
			// light code on dark background
			for (uint8_t& g : gray) g = 255 - g;
			ScanGray(gray, w, h, s, found);
			if (!found.empty() && s == 1.0) break;
		}
		return found;
	}

	static bool IsUrlChar(wchar_t c) {
		return std::iswalnum(c) || wcschr(L"-._~:/?#[]@!$&'()*+,;=%", c) != nullptr;
	}

	bool IsWebAddress(const std::wstring& s) {
		std::wstring l;
		for (wchar_t c : s) l += (wchar_t)std::towlower(c);
		return l.rfind(L"http://", 0) == 0 || l.rfind(L"https://", 0) == 0 || l.rfind(L"www.", 0) == 0;
	}

	std::vector<std::wstring> FindLinks(const std::wstring& textIn) {
		static const wchar_t* tlds[] = { L"com", L"net", L"org", L"tr", L"io", L"dev", L"edu", L"gov", L"co", L"me", L"app", L"info",
			L"ai", L"de", L"uk", L"eu", L"ru", L"fr", L"nl", L"it", L"es", L"ly", L"gl", L"gg", L"tv", L"xyz", L"site", L"online", nullptr };
		std::vector<std::wstring> out;
		auto add = [&](std::wstring s) {
			while (!s.empty() && wcschr(L".,;:!?)]}'\"", s.back())) s.pop_back();
			if (s.size() < 4) return;
			for (const std::wstring& o : out) if (o == s) return;
			out.push_back(s);
		};
		std::wstring text = textIn;
		size_t n = text.size();
		for (size_t i = 0; i < n;) {
			if (std::iswspace(text[i])) { i++; continue; }
			size_t j = i;
			while (j < n && !std::iswspace(text[j])) j++;
			std::wstring tok = text.substr(i, j - i);
			i = j;
			// strip leading punctuation like "(" or quotes
			while (!tok.empty() && wcschr(L"(['\"<", tok[0])) tok.erase(0, 1);
			std::wstring low;
			for (wchar_t c : tok) low += (wchar_t)std::towlower(c);
			if (low.rfind(L"http://", 0) == 0 || low.rfind(L"https://", 0) == 0 || low.rfind(L"www.", 0) == 0) { add(tok); continue; }
			size_t at = tok.find(L'@');
			if (at != std::wstring::npos && at > 0 && tok.find(L'.', at) != std::wstring::npos) {
				bool ok = true;
				for (wchar_t c : tok) if (!(std::iswalnum(c) || wcschr(L"._%+-@", c))) ok = false;
				if (ok) { add(tok); continue; }
			}
			// bare domain: name.tld or name.tld/path
			size_t slash = low.find(L'/');
			std::wstring host = low.substr(0, slash);
			while (!host.empty() && wcschr(L".,;:!?)", host.back())) host.pop_back();
			size_t dot = host.rfind(L'.');
			if (dot == std::wstring::npos || dot == 0 || dot + 1 >= host.size()) continue;
			std::wstring tld = host.substr(dot + 1);
			bool known = false;
			for (int k = 0; tlds[k]; k++) if (tld == tlds[k]) known = true;
			bool hostOk = true;
			for (wchar_t c : host) if (!(std::iswalnum(c) || c == L'.' || c == L'-')) hostOk = false;
			bool allUrl = true;
			for (wchar_t c : tok) if (!IsUrlChar(c)) allUrl = false;
			if (known && hostOk && allUrl) add(tok);
		}
		return out;
	}
}
