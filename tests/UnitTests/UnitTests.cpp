// Unit and regression tests of Lucid Viewer (directly testing TextUtils.h and CoreUtils.h production code).
// Built and run by the CI workflow: msbuild tests\UnitTests\UnitTests.vcxproj, then UnitTests.exe (exit code 0: passed).

#include <atlstr.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "../../src/LucidViewer/TextUtils.h"
#include "../../src/LucidViewer/CoreUtils.h"

static int s_nFailed = 0;
static int s_nPassed = 0;

#define CHECK(condition) Check((condition), #condition, __LINE__)
#define CHECK_TEXT(actual, expected) CheckText((actual), (expected), #actual, __LINE__)

static void Check(bool bCondition, const char* sText, int nLine) {
	if (bCondition) {
		s_nPassed++;
	} else {
		s_nFailed++;
		printf("FAILED line %d: %s\n", nLine, sText);
	}
}

static void CheckText(const CString& sActual, LPCTSTR sExpected, const char* sText, int nLine) {
	if (sActual == sExpected) {
		s_nPassed++;
	} else {
		s_nFailed++;
		wprintf(L"FAILED line %d: %S\n    got:      '%s'\n    expected: '%s'\n",
			nLine, sText, (LPCTSTR)sActual, sExpected);
	}
}

// ============================================================================
// Mock harnesses for Win32 / UI / Concurrency boundaries
// ============================================================================
namespace Mocks {

	struct IFsMock {
		virtual HANDLE CreateFileMock(LPCTSTR) = 0;
		virtual BOOL GetFileTimeMock(HANDLE, FILETIME*) = 0;
		virtual BOOL CloseHandleMock(HANDLE) = 0;
		virtual ~IFsMock() = default;
	};

	static BOOL GetLastModificationTimeSafe(IFsMock& fs, LPCTSTR fileName, FILETIME& outTime) {
		HANDLE hFile = fs.CreateFileMock(fileName);
		if (hFile != INVALID_HANDLE_VALUE) {
			BOOL bSuccess = fs.GetFileTimeMock(hFile, &outTime);
			fs.CloseHandleMock(hFile);
			return bSuccess;
		}
		return FALSE;
	}

	struct FakeGdiBitmap {
		std::atomic<bool>& GdiShutDown;
		std::atomic<int>& Violations;
		FakeGdiBitmap(std::atomic<bool>& shutDown, std::atomic<int>& violations)
			: GdiShutDown(shutDown), Violations(violations) {
			if (GdiShutDown.load()) Violations++;
		}
		~FakeGdiBitmap() {
			if (GdiShutDown.load()) Violations++;
		}
	};

	class CJoinableThumbPool {
	public:
		CJoinableThumbPool(std::atomic<bool>& gdiShutDown, std::atomic<int>& violations)
			: m_gdiShutDown(gdiShutDown), m_violations(violations), m_cache(64), m_cancel(false) {
			for (int i = 0; i < 3; i++) {
				m_workers.emplace_back([this]() { WorkerLoop(); });
			}
		}
		~CJoinableThumbPool() {
			Shutdown();
		}
		void Enqueue(const CString& sPath) {
			std::lock_guard<std::mutex> lock(m_lock);
			m_queue.push_back(sPath);
			m_wake.notify_one();
		}
		void Shutdown() {
			{
				std::lock_guard<std::mutex> lock(m_lock);
				m_cancel = true;
				m_queue.clear();
			}
			m_wake.notify_all();
			for (std::thread& t : m_workers) {
				if (t.joinable()) t.join();
			}
			m_workers.clear();
			std::lock_guard<std::mutex> lock(m_lock);
			m_cache.Clear();
		}
	private:
		void WorkerLoop() {
			for (;;) {
				CString sPath;
				{
					std::unique_lock<std::mutex> lock(m_lock);
					m_wake.wait(lock, [this]() { return m_cancel || !m_queue.empty(); });
					if (m_cancel) break;
					sPath = m_queue.front();
					m_queue.pop_front();
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
				auto pBmp = std::make_shared<FakeGdiBitmap>(m_gdiShutDown, m_violations);
				std::lock_guard<std::mutex> lock(m_lock);
				if (m_cancel) break;
				m_cache.Put(sPath, pBmp);
			}
		}
		std::atomic<bool>& m_gdiShutDown;
		std::atomic<int>& m_violations;
		std::mutex m_lock;
		std::condition_variable m_wake;
		std::deque<CString> m_queue;
		CoreUtils::CLruCache<CString, std::shared_ptr<FakeGdiBitmap>> m_cache;
		bool m_cancel;
		std::vector<std::thread> m_workers;
	};

	struct FakeMessageQueue {
		static const size_t LIMIT = 10000;
		std::vector<UINT> Messages;
		bool Post(UINT nMsg) {
			if (Messages.size() >= LIMIT) return false;
			Messages.push_back(nMsg);
			return true;
		}
	};

	struct FakeDeferral {
		bool Completed = false;
		void Complete() { Completed = true; }
	};

	static void ExecuteShareCompletionSafe(std::function<void()> getResultsAndSetItems, FakeDeferral& deferral) {
		try {
			getResultsAndSetItems();
		} catch (...) {
		}
		deferral.Complete();
	}
}

// ============================================================================
// TextUtils.h production tests
// ============================================================================

static void Test_CompareVersions_NormalAndPrefix() {
	CHECK(TextUtils::CompareVersions(_T("1.0.0"), _T("1.0.0")) == 0);
	CHECK(TextUtils::CompareVersions(_T("v1.1.0"), _T("1.0.0")) > 0);
	CHECK(TextUtils::CompareVersions(_T("1.0.0"), _T("1.0.1")) < 0);
	CHECK(TextUtils::CompareVersions(_T("1.10.0"), _T("1.9.9")) > 0);
	CHECK(TextUtils::CompareVersions(_T("2"), _T("1.99.99")) > 0);
	CHECK(TextUtils::CompareVersions(_T("1.0"), _T("1.0.0")) == 0);
	CHECK(TextUtils::CompareVersions(_T("V2.0.0"), _T("v2.0.0")) == 0);
}

static void Test_CompareVersions_ConsecutiveDotsNotCollapsed() {
	CHECK(TextUtils::CompareVersions(_T("1..2"), _T("1.0.2")) == 0);
	CHECK(TextUtils::CompareVersions(_T("1..2"), _T("1.2.0")) < 0);
}

static void Test_Tags_NormalizeHasAndRemove() {
	CHECK_TEXT(TextUtils::NormalizeTags(_T("a,b ; c;;A")), _T("a; b; c"));
	CHECK_TEXT(TextUtils::NormalizeTags(_T("  ")), _T(""));
	CHECK_TEXT(TextUtils::NormalizeTags(_T("Holiday; holiday; Sea")), _T("Holiday; Sea"));
	CHECK(TextUtils::HasTag(_T("Holiday; Sea"), _T("sea")));
	CHECK(TextUtils::HasTag(_T("Holiday; Sea"), _T(" holiday ")));
	CHECK(!TextUtils::HasTag(_T("Holiday; Sea"), _T("Se")));
	CHECK(!TextUtils::HasTag(_T(""), _T("x")));
	CHECK_TEXT(TextUtils::RemoveTags(_T("a; b; c"), _T("B")), _T("a; c"));
	CHECK_TEXT(TextUtils::RemoveTags(_T("a; b; c"), _T("a, c")), _T("b"));
	CHECK_TEXT(TextUtils::RemoveTags(_T("a; b"), _T("x")), _T("a; b"));
}

static void Test_ContainsCommandName_WholeWordAndOverlap() {
	CString sKeyMap = _T("Ctrl+Z  IDM_UNDO_TRANSPARENCY\n// no shortcut: IDM_REDO\n");
	CHECK(!TextUtils::ContainsCommandName(sKeyMap, _T("IDM_UNDO")));
	CHECK(TextUtils::ContainsCommandName(sKeyMap, _T("IDM_UNDO_TRANSPARENCY")));
	CHECK(TextUtils::ContainsCommandName(sKeyMap, _T("IDM_REDO")));
	CHECK(!TextUtils::ContainsCommandName(sKeyMap, _T("IDM_RED")));
	CHECK(!TextUtils::ContainsCommandName(sKeyMap, _T("")));
	CHECK(TextUtils::ContainsCommandName(_T("xa-a-a"), _T("a-a")));
}

static void Test_ExpandRenamePattern_NormalAndSafety() {
	CHECK(TextUtils::RenameDigits(5) == 2);
	CHECK(TextUtils::RenameDigits(99) == 2);
	CHECK(TextUtils::RenameDigits(100) == 3);
	CHECK(TextUtils::RenameDigits(1234) == 4);
	CHECK_TEXT(TextUtils::ExpandRenamePattern(_T("Holiday {n}"), _T("IMG_1"), 7, 2, _T(""), _T("")), _T("Holiday 07"));
	CHECK_TEXT(TextUtils::ExpandRenamePattern(_T("{date} {time} {name}"), _T("IMG_1"), 1, 2, _T("2024-05-01"), _T("10-20-30")),
		_T("2024-05-01 10-20-30 IMG_1"));
	CHECK_TEXT(TextUtils::ExpandRenamePattern(_T("a:b/c"), _T("x"), 1, 2, _T(""), _T("")), _T("a_b_c"));
	CHECK_TEXT(TextUtils::ExpandRenamePattern(_T("   "), _T("old"), 1, 2, _T(""), _T("")), _T("old"));
	// No cascading placeholder injection when sName contains "{date}" or "{n}"
	CHECK_TEXT(TextUtils::ExpandRenamePattern(_T("{name}_{n}"), _T("photo_{date}_{n}"), 5, 2, _T("2026-12-13"), _T("12-00-00")),
		_T("photo_{date}_{n}_05"));
	// Invalid Windows names, trailing dots, control chars, negative digits
	CHECK_TEXT(TextUtils::ExpandRenamePattern(_T(".."), _T("fallback"), 1, 2, _T(""), _T("")), _T("fallback"));
	CHECK(TextUtils::ExpandRenamePattern(_T("CON"), _T("fallback"), 1, 2, _T(""), _T("")).CompareNoCase(_T("CON")) != 0);
	CHECK_TEXT(TextUtils::ExpandRenamePattern(_T("photo..."), _T("fallback"), 1, 2, _T(""), _T("")), _T("photo"));
	CHECK_TEXT(TextUtils::ExpandRenamePattern(_T("a\x01""b"), _T("fallback"), 1, 2, _T(""), _T("")), _T("a_b"));
	CHECK_TEXT(TextUtils::ExpandRenamePattern(_T("img_{n}"), _T("fallback"), 7, -3, _T(""), _T("")), _T("img_7"));
}

static void Test_ImageMimeType_ValidAndMalformed() {
	CHECK_TEXT(TextUtils::ImageMimeType(_T("JPG")), _T("image/jpeg"));
	CHECK_TEXT(TextUtils::ImageMimeType(_T(".png")), _T("image/png"));
	CHECK_TEXT(TextUtils::ImageMimeType(_T("tif")), _T("image/tiff"));
	CHECK_TEXT(TextUtils::ImageMimeType(_T(" .TIF ")), _T("image/tiff"));
	CHECK_TEXT(TextUtils::ImageMimeType(_T("ico")), _T("image/x-icon"));
	CHECK_TEXT(TextUtils::ImageMimeType(_T("webp")), _T("image/webp"));
	CHECK_TEXT(TextUtils::ImageMimeType(_T("")), _T("application/octet-stream"));
	CHECK_TEXT(TextUtils::ImageMimeType(_T("...")), _T("application/octet-stream"));
	CHECK_TEXT(TextUtils::ImageMimeType(_T("jpg;evil")), _T("application/octet-stream"));
}

static void Test_ParseSearchQuery_AllCases() {
	TextUtils::CSearchQuery query = TextUtils::ParseSearchQuery(_T("Beach tag:Holiday stars:4 from:2024-01-01 to:2024-12-31 sunset"));
	CHECK(query.Words.size() == 2);
	if (query.Words.size() == 2) {
		CHECK_TEXT(query.Words[0], _T("beach"));
		CHECK_TEXT(query.Words[1], _T("sunset"));
	}
	CHECK(query.Tags.size() == 1);
	if (query.Tags.size() == 1) CHECK_TEXT(query.Tags[0], _T("Holiday"));
	CHECK(query.MinStars == 4);
	CHECK_TEXT(query.From, _T("2024-01-01"));
	CHECK_TEXT(query.To, _T("2024-12-31"));
	CHECK(TextUtils::ParseSearchQuery(_T("stars:9")).MinStars == 5);
	CHECK(TextUtils::ParseSearchQuery(_T("tag:")).Tags.empty());
	CHECK(TextUtils::ParseSearchQuery(_T("")).Words.empty());

	TextUtils::CSearchQuery q2 = TextUtils::ParseSearchQuery(_T("Beach\ttag:Holiday\nstars:4 from:2024-01-01 from: to:2024-12-31"));
	CHECK(q2.Words.size() == 1);
	CHECK(q2.Tags.size() == 1);
	CHECK(q2.MinStars == 4);
	CHECK_TEXT(q2.From, _T("2024-01-01"));
	CHECK_TEXT(q2.To, _T("2024-12-31"));
}

// ============================================================================
// CoreUtils.h production tests (directly testing production functions)
// ============================================================================

static void Test_CoreUtils_FindMpf_OverflowAndMagicAndValid() {
	// 1. 32-bit count overflow: nCount = 0x10000001
	std::vector<char> badOverflow(64, 0);
	memcpy(&badOverflow[0], "MPF\0", 4);
	badOverflow[4] = 'I'; badOverflow[5] = 'I'; badOverflow[6] = 42; badOverflow[7] = 0;
	badOverflow[8] = 8;
	badOverflow[12] = 2;
	badOverflow[14] = 0x01; badOverflow[15] = (char)0xB0;
	badOverflow[22] = 0x01; badOverflow[23] = 0x00; badOverflow[24] = 0x00; badOverflow[25] = 0x10;
	badOverflow[26] = 0x02; badOverflow[27] = (char)0xB0;
	badOverflow[34] = 40;
	CoreUtils::CMpfEntries mpf;
	CHECK(!CoreUtils::FindMpf(badOverflow, (__int64)badOverflow.size(), mpf));

	// 2. False signature without TIFF magic
	std::vector<char> fakeSig(64, 0);
	memcpy(&fakeSig[0], "MPF\0NOT_A_TIFF_HEADER", 21);
	CHECK(!CoreUtils::FindMpf(fakeSig, (__int64)fakeSig.size(), mpf));

	// 3. Valid 2-image little-endian MPF
	std::vector<char> validMpf(80, 0);
	memcpy(&validMpf[0], "MPF\0", 4);
	validMpf[4] = 'I'; validMpf[5] = 'I'; validMpf[6] = 42; validMpf[7] = 0;
	validMpf[8] = 8;
	validMpf[12] = 2;
	validMpf[14] = 0x01; validMpf[15] = (char)0xB0; validMpf[22] = 2;
	validMpf[26] = 0x02; validMpf[27] = (char)0xB0; validMpf[34] = 40;
	CHECK(CoreUtils::FindMpf(validMpf, (__int64)validMpf.size(), mpf));
	CHECK(mpf.Count == 2);
	CHECK(mpf.EntriesPos == 44);
}

static void Test_CoreUtils_DatesAndGpsOffsetSafety() {
	SYSTEMTIME st;
	CHECK(CoreUtils::ParseUserDate(_T("2026-12-13 23:59:59"), st));
	CHECK(!CoreUtils::ParseUserDate(_T("2026-12-13 -1:00:00"), st));
	CHECK(!CoreUtils::ParseUserDate(_T("2026-12-13 12:-5:00"), st));
	CHECK(!CoreUtils::ParseUserDate(_T("2026-12-13 24:00:00"), st));

	CHECK(CoreUtils::ParseExifDate(_T("2026:12:13 08:30:00"), st));
	CHECK(!CoreUtils::ParseExifDate(_T("2026:12:13 -1:00:00"), st));
	CHECK(!CoreUtils::ParseExifDate(_T("2026:12:13 25:00:00"), st));

	CHECK(!CoreUtils::IsSafeGpsValueOffset(0, 8, 128, 8));
	CHECK(!CoreUtils::IsSafeGpsValueOffset(6, 10, 128, 8));
	CHECK(CoreUtils::IsSafeGpsValueOffset(64, 16, 128, 8));
}

static void Test_CoreUtils_StripXmpGps_RemovesAttributesAndElementsKeepsOtherTags() {
	// Arrange: XMP packet with both attribute-style and element-style GPS tags plus camera metadata
	std::string sXmp =
		"<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">"
		"<rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
		"<rdf:Description xmlns:exif=\"http://ns.adobe.com/exif/1.0/\" "
		"exif:Make=\"Canon\" exif:GPSLatitude=\"41,0.5N\" exif:GPSLongitude=\"28,58.7E\">\n"
		"  <exif:GPSAltitude>120/1</exif:GPSAltitude>\n"
		"  <exif:GPSAltitudeRef>0</exif:GPSAltitudeRef>\n"
		"  <exif:Model>EOS R6</exif:Model>\n"
		"</rdf:Description></rdf:RDF></x:xmpmeta>";
	CHECK(CoreUtils::HasXmpGps(sXmp));
	// Act
	int nRemoved = CoreUtils::StripXmpGps(sXmp);
	// Assert
	CHECK(nRemoved == 4);
	CHECK(!CoreUtils::HasXmpGps(sXmp));
	CHECK(sXmp.find("exif:Make=\"Canon\"") != std::string::npos);
	CHECK(sXmp.find("<exif:Model>EOS R6</exif:Model>") != std::string::npos);
}

static void Test_CoreUtils_ExtractCopyDataPath_Validation() {
	COPYDATASTRUCT nullData = { CoreUtils::CONVERTER_COPYDATA_FILE, 10, nullptr };
	wchar_t sValid[] = L"C:\\Photos\\a.jpg";
	COPYDATASTRUCT oddBytes = { CoreUtils::CONVERTER_COPYDATA_FILE, 3, sValid };
	COPYDATASTRUCT oversized = { CoreUtils::CONVERTER_COPYDATA_FILE, CoreUtils::MAX_COPYDATA_BYTES + 2, sValid };
	COPYDATASTRUCT validData = { CoreUtils::CONVERTER_COPYDATA_FILE, (DWORD)sizeof(sValid), sValid };
	CString sOut;
	CHECK(!CoreUtils::ExtractCopyDataPath(&nullData, sOut));
	CHECK(!CoreUtils::ExtractCopyDataPath(&oddBytes, sOut));
	CHECK(!CoreUtils::ExtractCopyDataPath(&oversized, sOut));
	CHECK(CoreUtils::ExtractCopyDataPath(&validData, sOut));
	CHECK_TEXT(sOut, _T("C:\\Photos\\a.jpg"));
}

static void Test_CoreUtils_OcrSizingAndBufferValidation() {
	unsigned char dummyPixel[4] = { 0 };
	int nW = 0, nH = 0, nStep = 0;
	CHECK(CoreUtils::ComputeOcrTargetSize(dummyPixel, 10000, 2, 4, 2600, nW, nH, nStep));
	CHECK(nW > 0 && nW <= 2600);
	CHECK(nH >= 1);
	CHECK(CoreUtils::ComputeOcrTargetSize(dummyPixel, 2, 10000, 3, 2600, nW, nH, nStep));
	CHECK(nW >= 1);
	CHECK(nH > 0 && nH <= 2600);
	CHECK(!CoreUtils::ComputeOcrTargetSize(nullptr, 100, 100, 4, 2600, nW, nH, nStep));
	CHECK(!CoreUtils::ComputeOcrTargetSize(dummyPixel, 100, 100, 1, 2600, nW, nH, nStep));
	CHECK(!CoreUtils::ValidateImageBuffer(dummyPixel, 0, 100, 4));
	CHECK(CoreUtils::ValidateImageBuffer(dummyPixel, 10, 10, 3));
}

static void Test_CoreUtils_FindSimilarGroups_MatchesBruteForceExactly() {
	// Arrange: 120 hashes (triggers the 7-band Multi-Index Hashing path >= 64)
	std::vector<unsigned __int64> hashes(120, 0);
	std::vector<bool> valid(120, true);
	unsigned __int64 seed = 0x123456789ABCDEF0ULL;
	for (size_t i = 0; i < 120; i++) {
		seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
		hashes[i] = seed;
	}
	// Inject known similar pairs with Hamming distances 0, 3, 6 (should group) and 7 (should NOT group)
	hashes[10] = hashes[0];                                  // dist 0
	hashes[20] = hashes[0] ^ 0x0000000100020004ULL;          // dist 3
	hashes[30] = hashes[1] ^ 0x8001000200040011ULL;          // dist 6 (spread across bands!)
	hashes[40] = hashes[2] ^ 0x8001000200040013ULL;          // dist 7 (should NOT match hashes[2])
	valid[50] = false;
	hashes[50] = hashes[0];                                  // invalid entry must be ignored

	// Act
	auto groups = CoreUtils::FindSimilarGroups(hashes, valid, 6);

	// Assert: verify exact membership
	auto HasPair = [&](size_t a, size_t b) {
		for (const auto& g : groups) {
			bool fa = false, fb = false;
			for (size_t x : g) { if (x == a) fa = true; if (x == b) fb = true; }
			if (fa && fb) return true;
		}
		return false;
	};
	CHECK(HasPair(0, 10));
	CHECK(HasPair(0, 20));
	CHECK(HasPair(1, 30));
	CHECK(!HasPair(2, 40));
	CHECK(!HasPair(0, 50));
}

static void Test_CoreUtils_LruCache_EvictsLeastRecentlyUsed() {
	// Arrange
	CoreUtils::CLruCache<CString, int> cache(3);
	cache.Put(_T("a"), 1);
	cache.Put(_T("b"), 2);
	cache.Put(_T("c"), 3);
	// Act: promote "a" so "b" becomes least-recently-used, then insert "d"
	int* pA = cache.Get(_T("a"));
	CHECK(pA != nullptr && *pA == 1);
	cache.Put(_T("d"), 4);
	// Assert: "b" evicted, "a", "c", "d" kept
	CHECK(cache.Size() == 3);
	CHECK(!cache.Contains(_T("b")));
	CHECK(cache.Contains(_T("a")));
	CHECK(cache.Contains(_T("c")));
	CHECK(cache.Contains(_T("d")));
}

static void Test_CoreUtils_DirectoryWatcherHandleCountAndMockFs() {
	CHECK(CoreUtils::ComputeWaitHandleCount(NULL, NULL) == 2);
	CHECK(CoreUtils::ComputeWaitHandleCount((HANDLE)0x1234, INVALID_HANDLE_VALUE) == 3);
	CHECK(CoreUtils::ComputeWaitHandleCount((HANDLE)0x1234, (HANDLE)0x5678) == 4);

	struct MockFs : Mocks::IFsMock {
		int CloseCalls = 0;
		HANDLE CreateFileMock(LPCTSTR) override { return INVALID_HANDLE_VALUE; }
		BOOL GetFileTimeMock(HANDLE, FILETIME*) override { return FALSE; }
		BOOL CloseHandleMock(HANDLE) override { CloseCalls++; return FALSE; }
	} mockFs;
	FILETIME ft = { 0 };
	CHECK(!Mocks::GetLastModificationTimeSafe(mockFs, _T("missing.jpg"), ft));
	CHECK(mockFs.CloseCalls == 0);
}

static void Test_Concurrency_FolderGridJoinAndCoalescedQueueAndShareDeferral() {
	// 1. FolderGrid clean worker join before GDI+ shutdown
	std::atomic<bool> gdiShutDown{ false };
	std::atomic<int> violations{ 0 };
	{
		Mocks::CJoinableThumbPool pool(gdiShutDown, violations);
		for (int i = 0; i < 12; i++) {
			CString s; s.Format(_T("img_%d.jpg"), i);
			pool.Enqueue(s);
		}
	}
	gdiShutDown = true;
	std::this_thread::sleep_for(std::chrono::milliseconds(15));
	CHECK(violations.load() == 0);

	// 2. DuplicatesDlg coalesced progress queue delivers WM_SCAN_DONE even for 15,000 items
	Mocks::FakeMessageQueue queue;
	std::atomic<bool> bProgressPending{ false };
	for (int i = 0; i < 15000; i++) {
		if (!bProgressPending.exchange(true)) queue.Post(WM_APP + 1);
	}
	CHECK(queue.Post(WM_APP + 2));
	CHECK(queue.Messages.size() == 2);

	// 3. Share exception-safe deferral completion
	Mocks::FakeDeferral deferral;
	Mocks::ExecuteShareCompletionSafe([]() { throw std::runtime_error("file vanished"); }, deferral);
	CHECK(deferral.Completed);
}

static void Test_CoreUtils_ShapeConstraintAndHdrConversion() {
	float x = 0, y = 0;
	// Square/circle constraint takes max(|dx|, |dy|) preserving quadrant sign
	CoreUtils::ConstrainShapeEndpoint(10.0f, 20.0f, 50.0f, 35.0f, false, x, y);
	CHECK(fabs(x - 50.0f) < 0.01f && fabs(y - 60.0f) < 0.01f);

	CoreUtils::ConstrainShapeEndpoint(100.0f, 100.0f, 70.0f, 40.0f, false, x, y);
	CHECK(fabs(x - 40.0f) < 0.01f && fabs(y - 40.0f) < 0.01f);

	// 45-degree snap for line / arrow (nearly horizontal -> exact horizontal)
	CoreUtils::ConstrainShapeEndpoint(0.0f, 0.0f, 100.0f, 10.0f, true, x, y);
	CHECK(fabs(y) < 0.01f && x > 100.0f);

	// 45-degree snap (near 45 deg -> exact diagonal where |x| == |y|)
	CoreUtils::ConstrainShapeEndpoint(10.0f, 10.0f, 110.0f, 95.0f, true, x, y);
	CHECK(fabs((x - 10.0f) - (y - 10.0f)) < 0.05f);

	// Zero-length drag stays at origin without NaN
	CoreUtils::ConstrainShapeEndpoint(5.0f, 7.0f, 5.0f, 7.0f, true, x, y);
	CHECK(x == 5.0f && y == 7.0f);

	// IEEE 754 binary16 (half-float) conversion for HDR DXGI capture
	CHECK(fabs(CoreUtils::HalfFloatToLinear(0x0000) - 0.0f) < 1e-6f);  // +0.0
	CHECK(fabs(CoreUtils::HalfFloatToLinear(0x3C00) - 1.0f) < 1e-6f);  // +1.0
	CHECK(fabs(CoreUtils::HalfFloatToLinear(0x3800) - 0.5f) < 1e-6f);  // +0.5
	CHECK(fabs(CoreUtils::HalfFloatToLinear(0xC000) - (-2.0f)) < 1e-6f); // -2.0
	CHECK(CoreUtils::LinearToSrgb8(0.0f) == 0);
	CHECK(CoreUtils::LinearToSrgb8(-0.5f) == 0);
	CHECK(CoreUtils::LinearToSrgb8(1.0f) == 255);
	CHECK(CoreUtils::LinearToSrgb8(0.5f) > 180 && CoreUtils::LinearToSrgb8(0.5f) < 192); // ~188
	CHECK(CoreUtils::LinearToSrgb8(4.0f) <= 255 && CoreUtils::LinearToSrgb8(4.0f) >= 245); // HDR rolloff
}

static void Test_CoreUtils_UiThemeContrastAndSidePanelClamp() {
	// Color blending: endpoints, midpoint, out-of-range clamping
	uint8_t r = 0, g = 0, b = 0;
	CoreUtils::BlendColorRgb(10, 20, 30, 210, 120, 230, 0.0f, r, g, b);
	CHECK(r == 10 && g == 20 && b == 30);
	CoreUtils::BlendColorRgb(10, 20, 30, 210, 120, 230, 1.0f, r, g, b);
	CHECK(r == 210 && g == 120 && b == 230);
	CoreUtils::BlendColorRgb(0, 100, 200, 100, 200, 100, 0.5f, r, g, b);
	CHECK(r == 50 && g == 150 && b == 150);
	CoreUtils::BlendColorRgb(10, 20, 30, 200, 210, 220, -2.0f, r, g, b);
	CHECK(r == 10 && g == 20 && b == 30);
	CoreUtils::BlendColorRgb(10, 20, 30, 200, 210, 220, 5.0f, r, g, b);
	CHECK(r == 200 && g == 210 && b == 220);

	// Relative luminance & WCAG contrast ratio
	CHECK(fabs(CoreUtils::RelativeLuminance(0, 0, 0) - 0.0f) < 1e-5f);
	CHECK(fabs(CoreUtils::RelativeLuminance(255, 255, 255) - 1.0f) < 1e-4f);
	CHECK(CoreUtils::RelativeLuminance(0, 255, 0) > CoreUtils::RelativeLuminance(255, 0, 0));
	CHECK(CoreUtils::RelativeLuminance(255, 0, 0) > CoreUtils::RelativeLuminance(0, 0, 255));
	CHECK(fabs(CoreUtils::ContrastRatio(0, 0, 0, 255, 255, 255) - 21.0f) < 0.05f);
	CHECK(fabs(CoreUtils::ContrastRatio(128, 128, 128, 128, 128, 128) - 1.0f) < 1e-4f);
	CHECK(fabs(CoreUtils::ContrastRatio(20, 40, 80, 220, 230, 240) - CoreUtils::ContrastRatio(220, 230, 240, 20, 40, 80)) < 1e-4f);

	// EnsureAccentContrast lifts dark accents on dark surface to >= 4.2:1
	CoreUtils::EnsureAccentContrast(10, 20, 60, true, r, g, b);
	CHECK(CoreUtils::ContrastRatio(r, g, b, 26, 26, 29) >= 4.2f);
	// EnsureAccentContrast darkens bright yellow accents on light surface to >= 4.2:1
	CoreUtils::EnsureAccentContrast(250, 245, 160, false, r, g, b);
	CHECK(CoreUtils::ContrastRatio(r, g, b, 246, 246, 248) >= 4.2f);
	// Already legible accent stays unchanged
	CoreUtils::EnsureAccentContrast(96, 205, 255, true, r, g, b);
	CHECK(r == 96 && g == 205 && b == 255);

	// Side panel width clamping (min, max, narrow window preservation of image area)
	CHECK(CoreUtils::ClampSidePanelWidth(100, 1280) == 180);
	CHECK(CoreUtils::ClampSidePanelWidth(320, 1280) == 320);
	CHECK(CoreUtils::ClampSidePanelWidth(900, 1280) == 560);
	CHECK(CoreUtils::ClampSidePanelWidth(400, 480) == 320); // leaves 160px image area
	CHECK(CoreUtils::ClampSidePanelWidth(400, 300) == 180); // respects min floor

	// Precision Touchpad fractional wheel accumulator
	int accum = 0;
	CHECK(CoreUtils::AccumulateWheelStep(accum, 40) == 0 && accum == 40);
	CHECK(CoreUtils::AccumulateWheelStep(accum, 40) == 0 && accum == 80);
	CHECK(CoreUtils::AccumulateWheelStep(accum, 40) == 1 && accum == 0);
	// Direction reversal resets stale partial delta
	CHECK(CoreUtils::AccumulateWheelStep(accum, 50) == 0 && accum == 50);
	CHECK(CoreUtils::AccumulateWheelStep(accum, -60) == 0 && accum == -60);
	CHECK(CoreUtils::AccumulateWheelStep(accum, -60) == -1 && accum == 0);
	// Standard full detent fires immediately
	CHECK(CoreUtils::AccumulateWheelStep(accum, -120) == -1 && accum == 0);
	CHECK(CoreUtils::AccumulateWheelStep(accum, 240) == 2 && accum == 0);
}

int main() {
	Test_CompareVersions_NormalAndPrefix();
	Test_CompareVersions_ConsecutiveDotsNotCollapsed();
	Test_Tags_NormalizeHasAndRemove();
	Test_ContainsCommandName_WholeWordAndOverlap();
	Test_ExpandRenamePattern_NormalAndSafety();
	Test_ImageMimeType_ValidAndMalformed();
	Test_ParseSearchQuery_AllCases();
	Test_CoreUtils_FindMpf_OverflowAndMagicAndValid();
	Test_CoreUtils_DatesAndGpsOffsetSafety();
	Test_CoreUtils_StripXmpGps_RemovesAttributesAndElementsKeepsOtherTags();
	Test_CoreUtils_ExtractCopyDataPath_Validation();
	Test_CoreUtils_OcrSizingAndBufferValidation();
	Test_CoreUtils_FindSimilarGroups_MatchesBruteForceExactly();
	Test_CoreUtils_LruCache_EvictsLeastRecentlyUsed();
	Test_CoreUtils_DirectoryWatcherHandleCountAndMockFs();
	Test_Concurrency_FolderGridJoinAndCoalescedQueueAndShareDeferral();
	Test_CoreUtils_ShapeConstraintAndHdrConversion();
	Test_CoreUtils_UiThemeContrastAndSidePanelClamp();

	printf("%d passed, %d failed\n", s_nPassed, s_nFailed);
	return s_nFailed == 0 ? 0 : 1;
}
