#pragma once

// Pure, UI-independent core utilities shared between Lucid Viewer production modules
// and the unit test suite (tests/UnitTests). Header only.

#ifndef COREUTILS_NO_ATL
#include <atlstr.h>
#endif
#include <algorithm>
#include <bitset>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <list>
#include <map>
#include <string>
#include <vector>

namespace CoreUtils {

	// -------------------------------------------------------------------------
	// 1. Multi-Picture Format (JPEG APP2 "MPF") safe parser
	// -------------------------------------------------------------------------
	struct CMpfEntries {
		size_t Base = 0;       // position of the MP header (TIFF header) in the file
		size_t EntriesPos = 0; // position of the first 16-byte entry
		int Count = 0;
		bool LittleEndian = false;
	};

	inline unsigned int ReadUInt(const char* p, bool bLittle, int nBytes) {
		const unsigned char* d = (const unsigned char*)p;
		unsigned int n = 0;
		for (int i = 0; i < nBytes; i++) {
			n |= (unsigned int)d[bLittle ? i : nBytes - 1 - i] << (8 * i);
		}
		return n;
	}

	inline void WriteUInt(char* p, unsigned int n, bool bLittle) {
		for (int i = 0; i < 4; i++) {
			p[bLittle ? i : 3 - i] = (char)((n >> (8 * i)) & 0xFF);
		}
	}

	inline bool FindMpf(const std::vector<char>& data, __int64 nEnd, CMpfEntries& mpf) {
		size_t nLimit = (size_t)(std::min)((__int64)data.size(), nEnd > 0 ? nEnd : (__int64)data.size());
		static const char signature[4] = { 'M', 'P', 'F', 0 };
		for (size_t i = 0; i + 16 <= nLimit && i < 256 * 1024; i++) {
			if (memcmp(&data[i], signature, 4) != 0) continue;
			size_t nBase = i + 4;
			if (nBase + 8 > nLimit) return false;
			bool bLittle = data[nBase] == 'I' && data[nBase + 1] == 'I' &&
				(unsigned char)data[nBase + 2] == 42 && data[nBase + 3] == 0;
			bool bBig = data[nBase] == 'M' && data[nBase + 1] == 'M' &&
				data[nBase + 2] == 0 && (unsigned char)data[nBase + 3] == 42;
			if (!bLittle && !bBig) continue;

			size_t nIfd = ReadUInt(&data[nBase + 4], bLittle, 4);
			if (nIfd > nLimit - nBase || nLimit - nBase - nIfd < 2) return false;
			size_t nTags = ReadUInt(&data[nBase + nIfd], bLittle, 2);
			if (nTags > 1000) return false;
			size_t nCount = 0;
			size_t nEntries = 0;
			for (size_t t = 0; t < nTags; t++) {
				size_t e = nBase + nIfd + 2 + 12 * t;
				if (e > nLimit || nLimit - e < 12) return false;
				unsigned int nTag = ReadUInt(&data[e], bLittle, 2);
				unsigned int nValue = ReadUInt(&data[e + 8], bLittle, 4);
				if (nTag == 0xB001) nCount = nValue;
				if (nTag == 0xB002) nEntries = nValue;
			}
			if (nCount < 2 || nCount > 1024 || nEntries == 0) return false;
			size_t nEntriesBytes = 16 * nCount;
			if (nEntries > nLimit - nBase || nEntriesBytes > nLimit - nBase - nEntries) return false;
			mpf.Base = nBase;
			mpf.EntriesPos = nBase + nEntries;
			mpf.Count = (int)nCount;
			mpf.LittleEndian = bLittle;
			return true;
		}
		return false;
	}

	// -------------------------------------------------------------------------
	// 2. Metadata date parsing and EXIF/XMP GPS safety helpers
	// -------------------------------------------------------------------------
#ifndef COREUTILS_NO_ATL
	inline bool ParseExifDate(const CString& sText, SYSTEMTIME& time) {
		memset(&time, 0, sizeof(time));
		int nYear = 0, nMonth = 0, nDay = 0, nHour = 0, nMinute = 0, nSecond = 0;
		if (_stscanf_s(sText, _T("%d:%d:%d %d:%d:%d"), &nYear, &nMonth, &nDay, &nHour, &nMinute, &nSecond) < 3) return false;
		if (nYear < 1601 || nYear > 9999 || nMonth < 1 || nMonth > 12 || nDay < 1 || nDay > 31 ||
			nHour < 0 || nHour > 23 || nMinute < 0 || nMinute > 59 || nSecond < 0 || nSecond > 59) return false;
		time.wYear = (WORD)nYear; time.wMonth = (WORD)nMonth; time.wDay = (WORD)nDay;
		time.wHour = (WORD)nHour; time.wMinute = (WORD)nMinute; time.wSecond = (WORD)nSecond;
		return true;
	}

	inline bool ParseUserDate(const CString& sText, SYSTEMTIME& local) {
		int n1 = 0, n2 = 0, n3 = 0, nHour = 0, nMinute = 0, nSecond = 0;
		TCHAR sep1[2] = { 0 }, sep2[2] = { 0 };
		int nFields = _stscanf_s(sText, _T("%d%1[-:./]%d%1[-:./]%d %d:%d:%d"),
			&n1, sep1, 2, &n2, sep2, 2, &n3, &nHour, &nMinute, &nSecond);
		if (nFields < 5) return false;
		int nYear = (n1 > 31) ? n1 : n3;
		int nMonth = n2;
		int nDay = (n1 > 31) ? n3 : n1;
		if (nYear < 1601 || nYear > 9999 || nMonth < 1 || nMonth > 12 || nDay < 1 || nDay > 31 ||
			nHour < 0 || nHour > 23 || nMinute < 0 || nMinute > 59 || nSecond < 0 || nSecond > 59) {
			return false;
		}
		memset(&local, 0, sizeof(local));
		local.wYear = (WORD)nYear; local.wMonth = (WORD)nMonth; local.wDay = (WORD)nDay;
		local.wHour = (WORD)nHour; local.wMinute = (WORD)nMinute; local.wSecond = (WORD)nSecond;
		return true;
	}
#endif

	inline bool IsSafeGpsValueOffset(size_t nPos, size_t nTotal, size_t nBufferSize, size_t nIfd0) {
		if (nPos < 8 || nPos > nBufferSize || nTotal > nBufferSize - nPos) return false;
		if (nPos <= nIfd0 && nPos + nTotal > nIfd0) return false;
		return true;
	}

	// Removes exif:GPS* XML attributes and elements from an XMP packet (PNG iTXt / WebP XMP).
	// Returns the number of removed GPS tags.
	inline int StripXmpGps(std::string& sXmp) {
		int nRemoved = 0;
		static const char* s_prefixes[] = { "exif:GPS", "exifEX:GPS" };
		for (const char* sPrefix : s_prefixes) {
			size_t nPrefixLen = strlen(sPrefix);
			size_t nPos = 0;
			while ((nPos = sXmp.find(sPrefix, nPos)) != std::string::npos) {
				// Case 1: XML element <exif:GPS...>...</exif:GPS...> or self-closing <exif:GPS.../>
				if (nPos > 0 && sXmp[nPos - 1] == '<') {
					size_t nNameEnd = nPos + nPrefixLen;
					while (nNameEnd < sXmp.size() && (isalnum((unsigned char)sXmp[nNameEnd]) || sXmp[nNameEnd] == '_' || sXmp[nNameEnd] == '-')) {
						nNameEnd++;
					}
					std::string sTagName = sXmp.substr(nPos, nNameEnd - nPos);
					size_t nOpenEnd = sXmp.find('>', nNameEnd);
					if (nOpenEnd == std::string::npos) { nPos = nNameEnd; continue; }
					size_t nRemoveStart = nPos - 1;
					size_t nRemoveEnd = nOpenEnd + 1;
					if (nOpenEnd > nPos && sXmp[nOpenEnd - 1] != '/') {
						std::string sCloseTag = "</" + sTagName + ">";
						size_t nClose = sXmp.find(sCloseTag, nOpenEnd + 1);
						if (nClose != std::string::npos) {
							nRemoveEnd = nClose + sCloseTag.size();
						}
					}
					// Also eat trailing newline/whitespace left behind
					while (nRemoveEnd < sXmp.size() && (sXmp[nRemoveEnd] == '\r' || sXmp[nRemoveEnd] == '\n')) nRemoveEnd++;
					sXmp.erase(nRemoveStart, nRemoveEnd - nRemoveStart);
					nPos = nRemoveStart;
					nRemoved++;
					continue;
				}
				// Case 2: XML attribute  exif:GPSLatitude="41,0.5N"
				if (nPos > 0 && (sXmp[nPos - 1] == ' ' || sXmp[nPos - 1] == '\t' || sXmp[nPos - 1] == '\r' || sXmp[nPos - 1] == '\n')) {
					size_t nEq = nPos + nPrefixLen;
					while (nEq < sXmp.size() && (isalnum((unsigned char)sXmp[nEq]) || sXmp[nEq] == '_' || sXmp[nEq] == '-')) nEq++;
					while (nEq < sXmp.size() && (sXmp[nEq] == ' ' || sXmp[nEq] == '\t')) nEq++;
					if (nEq < sXmp.size() && sXmp[nEq] == '=') {
						size_t nQuoteStart = nEq + 1;
						while (nQuoteStart < sXmp.size() && (sXmp[nQuoteStart] == ' ' || sXmp[nQuoteStart] == '\t')) nQuoteStart++;
						if (nQuoteStart < sXmp.size() && (sXmp[nQuoteStart] == '"' || sXmp[nQuoteStart] == '\'')) {
							char cQuote = sXmp[nQuoteStart];
							size_t nQuoteEnd = sXmp.find(cQuote, nQuoteStart + 1);
							if (nQuoteEnd != std::string::npos) {
								size_t nRemoveStart = nPos;
								while (nRemoveStart > 0 && (sXmp[nRemoveStart - 1] == ' ' || sXmp[nRemoveStart - 1] == '\t')) nRemoveStart--;
								sXmp.erase(nRemoveStart, nQuoteEnd + 1 - nRemoveStart);
								nPos = nRemoveStart;
								nRemoved++;
								continue;
							}
						}
					}
				}
				nPos += nPrefixLen;
			}
		}
		return nRemoved;
	}

	inline bool HasXmpGps(const std::string& sXmp) {
		return sXmp.find("exif:GPS") != std::string::npos || sXmp.find("exifEX:GPS") != std::string::npos;
	}

	// -------------------------------------------------------------------------
	// 3. Converter WM_COPYDATA payload validation
	// -------------------------------------------------------------------------
	static const ULONG_PTR CONVERTER_COPYDATA_FILE = 0x4A56434E;
	static const DWORD MAX_COPYDATA_BYTES = 65536;

#ifndef COREUTILS_NO_ATL
	inline bool ExtractCopyDataPath(const COPYDATASTRUCT* pData, CString& sOutPath) {
		if (pData == nullptr || pData->dwData != CONVERTER_COPYDATA_FILE) return false;
		if (pData->lpData == nullptr || pData->cbData < sizeof(TCHAR) || pData->cbData > MAX_COPYDATA_BYTES) return false;
		if ((pData->cbData % sizeof(TCHAR)) != 0) return false;
		size_t nChars = pData->cbData / sizeof(TCHAR);
		const TCHAR* pChars = (const TCHAR*)pData->lpData;
		size_t nLen = _tcsnlen(pChars, nChars);
		if (nLen == 0) return false;
		sOutPath = CString(pChars, (int)nLen);
		return true;
	}
#endif

	// -------------------------------------------------------------------------
	// 4. OCR & BackgroundRemoval image buffer validation and sizing
	// -------------------------------------------------------------------------
	inline bool ValidateImageBuffer(const void* pPixels, int nWidth, int nHeight, int nChannels) {
		return pPixels != nullptr && nWidth > 0 && nHeight > 0 && (nChannels == 3 || nChannels == 4);
	}

	inline bool ComputeOcrTargetSize(const void* pPixels, int nWidth, int nHeight, int nChannels,
		int nMaxDimension, int& nTargetWidth, int& nTargetHeight, int& nStep) {
		if (!ValidateImageBuffer(pPixels, nWidth, nHeight, nChannels) || nMaxDimension <= 0) {
			return false;
		}
		nStep = 1;
		while (nWidth / nStep > nMaxDimension || nHeight / nStep > nMaxDimension) {
			nStep++;
		}
		nTargetWidth = (std::max)(1, nWidth / nStep);
		nTargetHeight = (std::max)(1, nHeight / nStep);
		return true;
	}

	// -------------------------------------------------------------------------
	// 5. DirectoryWatcher active handle count
	// -------------------------------------------------------------------------
	inline int ComputeWaitHandleCount(HANDLE hDirChange, HANDLE hWriteChange) {
		int nCount = 2;
		if (hDirChange != NULL && hDirChange != INVALID_HANDLE_VALUE) {
			nCount = 3;
			if (hWriteChange != NULL && hWriteChange != INVALID_HANDLE_VALUE) {
				nCount = 4;
			}
		}
		return nCount;
	}

	// -------------------------------------------------------------------------
	// 6. DuplicatesDlg exact Multi-Index Hashing (Pigeonhole Principle)
	//    For 64-bit hashes with Hamming distance <= 6, splitting into 7 disjoint
	//    bands guarantees at least 1 identical band -> zero false negatives,
	//    average O(N) instead of O(N^2).
	// -------------------------------------------------------------------------
	inline int HammingDistance64(unsigned __int64 a, unsigned __int64 b) {
		return (int)std::bitset<64>(a ^ b).count();
	}

	inline std::vector<std::vector<size_t>> FindSimilarGroups(
		const std::vector<unsigned __int64>& hashes,
		const std::vector<bool>& valid,
		int nMaxDistance) {
		size_t n = (std::min)(hashes.size(), valid.size());
		std::vector<size_t> parent(n);
		for (size_t i = 0; i < n; i++) parent[i] = i;
		auto Find = [&parent](size_t i) {
			while (parent[i] != i) {
				parent[i] = parent[parent[i]];
				i = parent[i];
			}
			return i;
		};
		auto Unite = [&](size_t a, size_t b) {
			size_t ra = Find(a), rb = Find(b);
			if (ra != rb) parent[rb] = ra;
		};

		if (nMaxDistance >= 0 && nMaxDistance <= 6 && n >= 64) {
			// 7 disjoint bands covering all 64 bits: 6 bands of 9 bits + 1 band of 10 bits
			static const int shifts[7] = { 0, 9, 18, 27, 36, 45, 54 };
			static const unsigned __int64 masks[7] = { 0x1FF, 0x1FF, 0x1FF, 0x1FF, 0x1FF, 0x1FF, 0x3FF };
			std::vector<std::vector<size_t>> buckets[7];
			for (int b = 0; b < 7; b++) buckets[b].resize((size_t)(masks[b] + 1));

			for (size_t i = 0; i < n; i++) {
				if (!valid[i]) continue;
				unsigned __int64 h = hashes[i];
				for (int b = 0; b < 7; b++) {
					size_t key = (size_t)((h >> shifts[b]) & masks[b]);
					for (size_t j : buckets[b][key]) {
						if (Find(i) != Find(j) && HammingDistance64(h, hashes[j]) <= nMaxDistance) {
							Unite(j, i);
						}
					}
					buckets[b][key].push_back(i);
				}
			}
		} else {
			for (size_t i = 0; i < n; i++) {
				if (!valid[i]) continue;
				for (size_t j = i + 1; j < n; j++) {
					if (valid[j] && HammingDistance64(hashes[i], hashes[j]) <= nMaxDistance) {
						Unite(i, j);
					}
				}
			}
		}

		std::vector<std::vector<size_t>> bucketsByRoot(n);
		for (size_t i = 0; i < n; i++) {
			if (valid[i]) bucketsByRoot[Find(i)].push_back(i);
		}
		std::vector<std::vector<size_t>> groups;
		for (auto& members : bucketsByRoot) {
			if (members.size() >= 2) groups.push_back(std::move(members));
		}
		return groups;
	}

	// -------------------------------------------------------------------------
	// 7. Generic O(1) LRU Cache (used by FolderGrid thumbnail cache)
	// -------------------------------------------------------------------------
	template <typename TKey, typename TValue>
	class CLruCache {
	public:
		explicit CLruCache(size_t nCapacity) : m_nCapacity((std::max)((size_t)1, nCapacity)) {}

		size_t Size() const { return m_map.size(); }
		size_t Capacity() const { return m_nCapacity; }
		bool Contains(const TKey& key) const { return m_map.find(key) != m_map.end(); }

		// Finds key and promotes it to most-recently-used. Returns nullptr if absent.
		TValue* Get(const TKey& key) {
			auto it = m_map.find(key);
			if (it == m_map.end()) return nullptr;
			m_order.splice(m_order.begin(), m_order, it->second);
			return &it->second->second;
		}

		// Inserts or updates key as most-recently-used; evicts least-recently-used if full.
		void Put(const TKey& key, const TValue& value) {
			auto it = m_map.find(key);
			if (it != m_map.end()) {
				it->second->second = value;
				m_order.splice(m_order.begin(), m_order, it->second);
				return;
			}
			if (m_map.size() >= m_nCapacity) {
				auto& back = m_order.back();
				m_map.erase(back.first);
				m_order.pop_back();
			}
			m_order.emplace_front(key, value);
			m_map[key] = m_order.begin();
		}

		void Clear() {
			m_map.clear();
			m_order.clear();
		}

	private:
		using EntryList = std::list<std::pair<TKey, TValue>>;
		size_t m_nCapacity;
		EntryList m_order;
		std::map<TKey, typename EntryList::iterator> m_map;
	};

	// -------------------------------------------------------------------------
	// 8. Annotation shape Shift-constraint geometry (square/circle or 45-deg snap)
	// -------------------------------------------------------------------------
	inline void ConstrainShapeEndpoint(float startX, float startY, float endX, float endY,
		bool bSnap45Deg, float& outX, float& outY) {
		float dx = endX - startX;
		float dy = endY - startY;
		if (bSnap45Deg) {
			float dist = std::hypot(dx, dy);
			if (dist < 1e-4f) {
				outX = startX;
				outY = startY;
				return;
			}
			const float kStep = 0.7853981633974483f; // pi / 4
			float angle = std::atan2(dy, dx);
			float snapped = std::round(angle / kStep) * kStep;
			outX = startX + dist * std::cos(snapped);
			outY = startY + dist * std::sin(snapped);
		} else {
			float side = (std::max)(std::fabs(dx), std::fabs(dy));
			outX = startX + (dx >= 0.0f ? side : -side);
			outY = startY + (dy >= 0.0f ? side : -side);
		}
	}

	// -------------------------------------------------------------------------
	// 9. IEEE 754 binary16 (half-float) & scRGB -> sRGB 8-bit conversion (HDR capture)
	// -------------------------------------------------------------------------
	inline float HalfFloatToLinear(uint16_t h) {
		uint32_t sign = (h >> 15) & 1u;
		uint32_t exp = (h >> 10) & 0x1Fu;
		uint32_t mant = h & 0x3FFu;
		float val = 0.0f;
		if (exp == 0) {
			val = std::ldexp((float)mant, -24);
		} else if (exp == 31) {
			val = (mant == 0) ? 65504.0f : 0.0f;
		} else {
			val = std::ldexp((float)(mant | 0x400u), (int)exp - 25);
		}
		return sign ? -val : val;
	}

	inline uint8_t LinearToSrgb8(float v) {
		if (v <= 0.0f || !std::isfinite(v)) return 0;
		// Soft Reinhard rolloff above SDR white (1.0) so HDR highlights do not hard-clip
		if (v > 1.0f) v = v / (1.0f + 0.25f * (v - 1.0f));
		if (v > 1.0f) v = 1.0f;
		float srgb = (v <= 0.0031308f) ? (12.92f * v) : (1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f);
		int n = (int)(srgb * 255.0f + 0.5f);
		if (n < 0) n = 0;
		if (n > 255) n = 255;
		return (uint8_t)n;
	}

	// -------------------------------------------------------------------------
	// 10. UI theme color math & layout clamping (shared with DarkUI & WindowChrome)
	// -------------------------------------------------------------------------
	inline void BlendColorRgb(uint8_t r1, uint8_t g1, uint8_t b1,
		uint8_t r2, uint8_t g2, uint8_t b2, float t,
		uint8_t& outR, uint8_t& outG, uint8_t& outB) {
		if (t < 0.0f) t = 0.0f;
		if (t > 1.0f) t = 1.0f;
		outR = (uint8_t)(r1 + (r2 - r1) * t + 0.5f);
		outG = (uint8_t)(g1 + (g2 - g1) * t + 0.5f);
		outB = (uint8_t)(b1 + (b2 - b1) * t + 0.5f);
	}

	inline float RelativeLuminance(uint8_t r, uint8_t g, uint8_t b) {
		auto ToLin = [](uint8_t c) -> float {
			float s = c / 255.0f;
			return (s <= 0.03928f) ? (s / 12.92f) : std::pow((s + 0.055f) / 1.055f, 2.4f);
		};
		return 0.2126f * ToLin(r) + 0.7152f * ToLin(g) + 0.0722f * ToLin(b);
	}

	inline float ContrastRatio(uint8_t r1, uint8_t g1, uint8_t b1, uint8_t r2, uint8_t g2, uint8_t b2) {
		float l1 = RelativeLuminance(r1, g1, b1);
		float l2 = RelativeLuminance(r2, g2, b2);
		float hi = (std::max)(l1, l2);
		float lo = (std::min)(l1, l2);
		return (hi + 0.05f) / (lo + 0.05f);
	}

	// Adjusts an arbitrary Windows system accent color so it maintains readable contrast on dark or light surfaces
	inline void EnsureAccentContrast(uint8_t r, uint8_t g, uint8_t b, bool bDarkBg,
		uint8_t& outR, uint8_t& outG, uint8_t& outB) {
		outR = r; outG = g; outB = b;
		uint8_t bgR = bDarkBg ? 26 : 246;
		uint8_t bgG = bDarkBg ? 26 : 246;
		uint8_t bgB = bDarkBg ? 29 : 248;
		uint8_t tgtR = bDarkBg ? 255 : 0;
		uint8_t tgtG = bDarkBg ? 255 : 0;
		uint8_t tgtB = bDarkBg ? 255 : 0;
		for (int i = 0; i < 16; i++) {
			if (ContrastRatio(outR, outG, outB, bgR, bgG, bgB) >= 4.2f) break;
			BlendColorRgb(outR, outG, outB, tgtR, tgtG, tgtB, 0.14f, outR, outG, outB);
		}
	}

	inline int ClampSidePanelWidth(int nRequested, int nWindowWidth,
		int nMinWidth = 180, int nMaxWidth = 560, int nMinImageArea = 160) {
		int nUpper = (std::min)(nMaxWidth, (std::max)(nMinWidth, nWindowWidth - nMinImageArea));
		if (nRequested < nMinWidth) return nMinWidth;
		if (nRequested > nUpper) return nUpper;
		return nRequested;
	}

	// Accumulates fractional Precision Touchpad wheel deltas until reaching one full detent.
	// Resets accumulator cleanly when scroll direction reverses. Returns step count (-N, 0, or +N).
	inline int AccumulateWheelStep(int& nAccum, int nDelta, int nThreshold = 120) {
		if (nDelta == 0 || nThreshold <= 0) return 0;
		if ((nAccum > 0 && nDelta < 0) || (nAccum < 0 && nDelta > 0)) {
			nAccum = 0;
		}
		nAccum += nDelta;
		int nSteps = nAccum / nThreshold;
		if (nSteps != 0) {
			nAccum -= nSteps * nThreshold;
		}
		return nSteps;
	}
}
