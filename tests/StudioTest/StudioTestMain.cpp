// Test program for the Studio windows under Wine (not part of the product)
#include "StudioWin.h"
#include "Studio.h"
#include <fstream>
#include <sstream>
#include "../../src/LucidViewer/ThemePresets.h"

// theme of the viewer, as DarkUI builds it: STUDIO_THEME=dark|light, STUDIO_ACCENT=blue|teal|..., STUDIO_TONE=neutral|tinted|black
static void TestTheme(Studio::ThemeColors& c) {
  using namespace ThemePresets;
  auto env = [](const wchar_t* n, const wchar_t* d) { const wchar_t* v = _wgetenv(n); return std::wstring(v && *v ? v : d); };
  bool dark = env(L"STUDIO_THEME", L"dark") != L"light";
  int a = FindAccent(env(L"STUDIO_ACCENT", L"blue").c_str()); if (a < 0) a = 0;
  ETone tone = FindTone(env(L"STUDIO_TONE", L"neutral").c_str());
  Rgb window = dark ? Rgb{26,26,29} : Rgb{245,246,248}, surface = dark ? Rgb{20,20,23} : Rgb{252,252,254}, control = dark ? Rgb{38,38,43} : Rgb{255,255,255},
      hot = dark ? Rgb{50,50,57} : Rgb{236,238,243}, text = dark ? Rgb{240,240,244} : Rgb{22,24,28}, sub = dark ? Rgb{152,154,165} : Rgb{98,102,114},
      border = dark ? Rgb{48,48,56} : Rgb{218,221,228};
  if (tone == TONE_BLACK && dark) { window = {8,8,9}; surface = {0,0,0}; control = {24,24,27}; hot = {36,36,40}; border = {32,32,36}; }
  Rgb acc = dark ? ACCENTS[a].Dark : ACCENTS[a].Light;
  if (tone == TONE_TINTED) {
    window = Mix(window, acc, dark ? 0.06f : 0.05f); surface = Mix(surface, acc, dark ? 0.05f : 0.03f); control = Mix(control, acc, dark ? 0.08f : 0.03f);
    hot = Mix(hot, acc, dark ? 0.10f : 0.08f); border = Mix(border, acc, dark ? 0.14f : 0.12f);
  }
  auto u = [](Rgb x) { return ((uint32_t)x.R << 16) | ((uint32_t)x.G << 8) | x.B; };
  c.Window = u(window); c.Surface = u(surface); c.Control = u(control); c.ControlHot = u(hot); c.Text = u(text); c.SubText = u(sub);
  c.Border = u(border); c.Accent = u(acc); c.Dark = dark;
}
int wmain(int argc, wchar_t** argv) {
  Studio::Host host;
  // fake OCR for tests: words from fake_ocr.txt (one line of text)
  host.Ocr = [](const uint32_t*, int, int, std::vector<Studio::OcrWord>& words, std::wstring& err) {
    FILE* f = _wfopen(L"fake_ocr.txt", L"rb"); if (!f) { err = L"OCR yok (test)"; return false; }
    char buf[4096]; size_t n = fread(buf, 1, sizeof(buf) - 1, f); fclose(f); buf[n] = 0;
    wchar_t w[4096]; int m = MultiByteToWideChar(CP_UTF8, 0, buf, (int)n, w, 4095); w[m] = 0;
    std::wstringstream ss(w); std::wstring tok; while (ss >> tok) { Studio::OcrWord ow; ow.Text = tok; ow.Line = 0; words.push_back(ow); }
    return true; };
  host.Theme = TestTheme;
  host.SaveFolder = L"C:\\out";
  CreateDirectoryW(L"C:\\out", NULL);
  Studio::SetHost(host);
  std::wstring mode = argc > 1 ? argv[1] : L"edit";
  if (mode == L"collage") { std::vector<std::wstring> files; for (int i = 2; i < argc; i++) files.push_back(argv[i]); Studio::RunCollage(NULL, files); }
  else if (argc > 2) Studio::RunEditorFile(NULL, argv[2]);
  else Studio::RunEditorEmpty(NULL);
  return 0;
}
