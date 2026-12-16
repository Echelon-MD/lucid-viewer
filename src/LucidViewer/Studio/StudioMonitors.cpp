// Lucid Viewer Studio: saving every monitor of a screen capture as its own file
#include "StudioWin.h"
#include "Studio.h"
#include <thread>
#include <mutex>
#include <memory>
#include <atomic>

namespace Studio {

	// Saves run in the background so the next screenshot never waits for PNG encoding. Finished threads are
	// collected on the next save; the ones still running are waited for when the program exits normally.
	struct SaveThread {
		std::thread Thread;
		std::shared_ptr<std::atomic<bool>> Done;
	};
	struct SaveThreads {
		std::mutex Lock;
		std::vector<SaveThread> List;
		void JoinAll() {
			std::vector<SaveThread> all;
			{
				std::lock_guard<std::mutex> guard(Lock);
				all.swap(List);
			}
			for (SaveThread& t : all) if (t.Thread.joinable()) t.Thread.join();
		}
		~SaveThreads() { JoinAll(); }
	};
	static SaveThreads s_saves;

	void SaveMonitorsAsync(const uint32_t* bgra, int width, int height, const std::vector<RECT>& monitors, const std::wstring& folder) {
		if (!bgra || width <= 0 || height <= 0 || monitors.size() < 2) return;
		// copies of the monitor areas, the capture buffer is freed by the caller
		struct Job { Image Img; int Index; };
		std::shared_ptr<std::vector<Job>> jobs(new std::vector<Job>());
		int index = 0;
		// numbered from left to right, top to bottom like the Windows display settings show them most of the time
		std::vector<RECT> sorted = monitors;
		std::sort(sorted.begin(), sorted.end(), [](const RECT& a, const RECT& b) { return a.left != b.left ? a.left < b.left : a.top < b.top; });
		for (const RECT& r : sorted) {
			RectI ri(r.left, r.top, r.right - r.left, r.bottom - r.top);
			RectI c = ri.Intersect(RectI(0, 0, width, height));
			index++;
			if (c.Empty()) continue;
			Job j;
			j.Index = index;
			j.Img = Image(c.W, c.H, 0);
			// one pass: copy and make opaque
			for (int y = 0; y < c.H; y++) {
				const uint32_t* src = bgra + (size_t)(c.Y + y) * width + c.X;
				uint32_t* dst = &j.Img.Px[(size_t)y * c.W];
				for (int x = 0; x < c.W; x++) dst[x] = src[x] | 0xFF000000;
			}
			jobs->push_back(std::move(j));
		}
		std::wstring dir = folder;
		SYSTEMTIME st;
		GetLocalTime(&st);
		std::shared_ptr<std::atomic<bool>> done(new std::atomic<bool>(false));
		std::lock_guard<std::mutex> guard(s_saves.Lock);
		// collect the threads that have finished (join returns at once for them)
		for (size_t i = 0; i < s_saves.List.size();) {
			if (s_saves.List[i].Done->load()) {
				if (s_saves.List[i].Thread.joinable()) s_saves.List[i].Thread.join();
				s_saves.List.erase(s_saves.List.begin() + i);
			} else {
				i++;
			}
		}
		SaveThread t;
		t.Done = done;
		t.Thread = std::thread([jobs, dir, st, done]() {
			// low CPU, disk and memory priority: a running game or the screenshot overlay is not slowed down
			::SetThreadPriority(::GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
			CreateDirectoryW(dir.c_str(), NULL);
			for (const Job& j : *jobs) {
				wchar_t name[MAX_PATH];
				swprintf(name, MAX_PATH, L"%ls\\Ekran %d  %04d-%02d-%02d %02d.%02d.%02d.png", dir.c_str(), j.Index, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
				// PNG: lossless, every monitor in its own full resolution
				SaveImageFile(name, j.Img);
			}
			jobs->clear(); // the pixel copies are freed right away, not when the thread is collected
			::SetThreadPriority(::GetCurrentThread(), THREAD_MODE_BACKGROUND_END);
			done->store(true);
		});
		s_saves.List.push_back(std::move(t));
	}

	void WaitMonitorSaves() {
		s_saves.JoinAll();
	}
}
