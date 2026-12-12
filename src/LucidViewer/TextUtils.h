#pragma once

// Text helpers without Windows UI dependencies (only ATL CString), used by the program and by the unit tests
// (tests/UnitTests). Header only.

#include <atlstr.h>
#include <algorithm>
#include <limits.h>
#include <vector>

namespace TextUtils {

	// Compares two versions 'major.minor.patch[.build]' (a leading 'v' is ignored), returns <0, 0 or >0
	inline int CompareVersions(LPCTSTR sVersion1, LPCTSTR sVersion2) {
		CString s1(sVersion1 ? sVersion1 : _T("")), s2(sVersion2 ? sVersion2 : _T(""));
		s1.Trim();
		s2.Trim();
		if (!s1.IsEmpty() && (s1[0] == _T('v') || s1[0] == _T('V'))) s1 = s1.Mid(1);
		if (!s2.IsEmpty() && (s2[0] == _T('v') || s2[0] == _T('V'))) s2 = s2.Mid(1);

		auto NextPart = [](const CString& s, int& nPos) -> unsigned long long {
			if (nPos < 0 || nPos >= s.GetLength()) return 0;
			int nDot = s.Find(_T('.'), nPos);
			CString sPart = (nDot >= 0) ? s.Mid(nPos, nDot - nPos) : s.Mid(nPos);
			nPos = (nDot >= 0) ? nDot + 1 : s.GetLength();
			unsigned long long nVal = 0;
			for (int i = 0; i < sPart.GetLength(); i++) {
				TCHAR c = sPart[i];
				if (c < _T('0') || c > _T('9')) break;
				unsigned long long nDigit = (unsigned long long)(c - _T('0'));
				if (nVal <= (ULLONG_MAX - nDigit) / 10) {
					nVal = nVal * 10 + nDigit;
				}
			}
			return nVal;
		};

		int nPos1 = 0, nPos2 = 0;
		for (int nPart = 0; nPart < 4; nPart++) {
			unsigned long long n1 = NextPart(s1, nPos1);
			unsigned long long n2 = NextPart(s2, nPos2);
			if (n1 != n2) return (n1 < n2) ? -1 : 1;
		}
		return 0;
	}

	// The tags of a list "a; b,c" in their order, trimmed, without empty ones and doubles (case is ignored)
	inline std::vector<CString> SplitTags(const CString& sText) {
		CString sInput(sText);
		sInput.Replace(_T(','), _T(';'));
		std::vector<CString> tags;
		int nStart = 0;
		CString sTag = sInput.Tokenize(_T(";"), nStart);
		while (nStart >= 0) {
			sTag.Trim();
			bool bDouble = false;
			for (const CString& sExisting : tags) bDouble = bDouble || sExisting.CompareNoCase(sTag) == 0;
			if (!sTag.IsEmpty() && !bDouble) tags.push_back(sTag);
			sTag = sInput.Tokenize(_T(";"), nStart);
		}
		return tags;
	}

	inline CString JoinTags(const std::vector<CString>& tags) {
		CString sResult;
		for (const CString& sTag : tags) {
			if (!sResult.IsEmpty()) sResult += _T("; ");
			sResult += sTag;
		}
		return sResult;
	}

	// "a,b ; c;;a" -> "a; b; c"
	inline CString NormalizeTags(const CString& sText) {
		return JoinTags(SplitTags(sText));
	}

	// True if the list of tags has the tag (case is ignored)
	inline bool HasTag(const CString& sTags, LPCTSTR sTag) {
		CString sSearched(sTag ? sTag : _T(""));
		sSearched.Trim();
		if (sSearched.IsEmpty()) return false;
		for (const CString& s : SplitTags(sTags)) {
			if (s.CompareNoCase(sSearched) == 0) return true;
		}
		return false;
	}

	// The tags of sTags without the ones of sRemove
	inline CString RemoveTags(const CString& sTags, const CString& sRemove) {
		std::vector<CString> removed = SplitTags(sRemove), kept;
		for (const CString& sTag : SplitTags(sTags)) {
			bool bRemove = false;
			for (const CString& s : removed) bRemove = bRemove || s.CompareNoCase(sTag) == 0;
			if (!bRemove) kept.push_back(sTag);
		}
		return JoinTags(kept);
	}

	// True if the text has the command name as a whole word: IDM_UNDO is not found in IDM_UNDO_TRANSPARENCY
	inline bool ContainsCommandName(const CString& sText, const CString& sCommand) {
		if (sCommand.IsEmpty()) return false;
		auto IsNamePart = [](TCHAR c) {
			return (c >= _T('0') && c <= _T('9')) ||
				(c >= _T('A') && c <= _T('Z')) ||
				(c >= _T('a') && c <= _T('z')) ||
				c == _T('_');
		};
		int nPos = 0;
		while ((nPos = sText.Find(sCommand, nPos)) >= 0) {
			int nEnd = nPos + sCommand.GetLength();
			TCHAR cBefore = (nPos > 0) ? sText[nPos - 1] : _T(' ');
			TCHAR cAfter = (nEnd < sText.GetLength()) ? sText[nEnd] : _T(' ');
			if (!IsNamePart(cBefore) && !IsNamePart(cAfter)) return true;
			nPos = nPos + 1;
		}
		return false;
	}

	inline bool IsReservedWindowsName(const CString& sName) {
		CString sBase = sName;
		int nDot = sBase.Find(_T('.'));
		if (nDot >= 0) sBase = sBase.Left(nDot);
		static LPCTSTR s_reserved[] = {
			_T("CON"), _T("PRN"), _T("AUX"), _T("NUL"),
			_T("COM1"), _T("COM2"), _T("COM3"), _T("COM4"), _T("COM5"), _T("COM6"), _T("COM7"), _T("COM8"), _T("COM9"),
			_T("LPT1"), _T("LPT2"), _T("LPT3"), _T("LPT4"), _T("LPT5"), _T("LPT6"), _T("LPT7"), _T("LPT8"), _T("LPT9")
		};
		for (LPCTSTR sRes : s_reserved) {
			if (sBase.CompareNoCase(sRes) == 0) return true;
		}
		return false;
	}

	inline CString SanitizeFileNameStem(const CString& sInput) {
		CString sOut;
		for (int i = 0; i < sInput.GetLength(); i++) {
			TCHAR c = sInput[i];
			if ((unsigned int)c < 32 || _tcschr(_T("\\/:*?\"<>|"), c) != nullptr) {
				sOut += _T('_');
			} else {
				sOut += c;
			}
		}
		sOut.Trim();
		sOut.TrimRight(_T(". "));
		if (sOut == _T(".") || sOut == _T("..")) sOut.Empty();
		if (!sOut.IsEmpty() && IsReservedWindowsName(sOut)) {
			sOut = CString(_T("_")) + sOut;
		}
		return sOut;
	}

	// New file name (without folder and ending) of the batch rename: {name} old name, {n} number with nDigits digits,
	// {date} and {time} as given. Single-pass expansion prevents placeholders inside sName from being re-expanded.
	// Characters not allowed in file names become '_', an empty or invalid result falls back to the sanitized old name.
	inline CString ExpandRenamePattern(const CString& sPattern, const CString& sName, int nNumber, int nDigits, const CString& sDate, const CString& sTime) {
		int nSafeDigits = (std::max)(0, (std::min)(16, nDigits));
		CString sNumber;
		sNumber.Format(_T("%0*d"), nSafeDigits, nNumber);

		CString sExpanded;
		int nLen = sPattern.GetLength();
		for (int i = 0; i < nLen; ) {
			if (sPattern[i] == _T('{')) {
				if (sPattern.Mid(i, 6) == _T("{name}")) { sExpanded += sName; i += 6; continue; }
				if (sPattern.Mid(i, 3) == _T("{n}")) { sExpanded += sNumber; i += 3; continue; }
				if (sPattern.Mid(i, 6) == _T("{date}")) { sExpanded += sDate; i += 6; continue; }
				if (sPattern.Mid(i, 6) == _T("{time}")) { sExpanded += sTime; i += 6; continue; }
			}
			sExpanded += sPattern[i++];
		}
		CString sClean = SanitizeFileNameStem(sExpanded);
		if (!sClean.IsEmpty()) return sClean;
		CString sFallback = SanitizeFileNameStem(sName);
		return sFallback.IsEmpty() ? CString(_T("image")) : sFallback;
	}

	// Number of digits of the numbers of a batch rename of nCount files, at least 2
	inline int RenameDigits(size_t nCount) {
		int nDigits = 2;
		for (size_t n = nCount; n >= 100; n /= 10) nDigits++;
		return nDigits;
	}

	// MIME type of a data URI by the file ending ('jpg' -> 'image/jpeg')
	inline CString ImageMimeType(const CString& sEnding) {
		CString s(sEnding);
		s.Trim();
		s.TrimLeft(_T('.'));
		s.MakeLower();
		if (s.IsEmpty()) return _T("application/octet-stream");
		for (int i = 0; i < s.GetLength(); i++) {
			TCHAR c = s[i];
			bool bValid = (c >= _T('a') && c <= _T('z')) || (c >= _T('0') && c <= _T('9'));
			if (!bValid) return _T("application/octet-stream");
		}
		if (s == _T("jpg") || s == _T("jpe") || s == _T("jfif")) s = _T("jpeg");
		else if (s == _T("tif")) s = _T("tiff");
		else if (s == _T("ico")) s = _T("x-icon");
		else if (s == _T("svg")) s = _T("svg+xml");
		return CString(_T("image/")) + s;
	}

	// Parsed text of the photo search: words of the name, tag:x, stars:n, from:yyyy-mm-dd, to:yyyy-mm-dd
	struct CSearchQuery {
		std::vector<CString> Words; // lower case
		std::vector<CString> Tags;
		int MinStars = 0;
		CString From, To; // yyyy-mm-dd, empty if not given
	};

	inline CSearchQuery ParseSearchQuery(const CString& sQuery) {
		CSearchQuery query;
		int nStart = 0;
		CString sToken = sQuery.Tokenize(_T(" \t\r\n"), nStart);
		while (nStart >= 0) {
			CString sLower = sToken;
			sLower.MakeLower();
			if (sLower.Left(4) == _T("tag:")) {
				if (sToken.GetLength() > 4) query.Tags.push_back(sToken.Mid(4));
			} else if (sLower.Left(6) == _T("stars:")) {
				if (sToken.GetLength() > 6) {
					query.MinStars = (std::max)(0, (std::min)(5, _ttoi(sToken.Mid(6))));
				}
			} else if (sLower.Left(5) == _T("from:")) {
				if (sToken.GetLength() > 5) query.From = sToken.Mid(5);
			} else if (sLower.Left(3) == _T("to:")) {
				if (sToken.GetLength() > 3) query.To = sToken.Mid(3);
			} else if (!sToken.IsEmpty()) {
				query.Words.push_back(sLower);
			}
			sToken = sQuery.Tokenize(_T(" \t\r\n"), nStart);
		}
		return query;
	}
}
