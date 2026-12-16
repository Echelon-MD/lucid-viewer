# Lucid Viewer — notes for Claude Code

This branch of Lucid Viewer adds an offline and hardened build, the Studio editor and free collage, crop and
transform tools, accent colors, tests and a build from source of all image libraries. DEGISIKLIKLER.md (Turkish)
lists every change and what was removed from the original project.

## State of the work (December 2026)

The code was written on Linux; the Studio code was also compiled with MinGW and clicked through under Wine. The
whole program builds with MSVC on GitHub Actions (x64 and ARM64) and passes the unit and corrupt-file tests there.
The screenshot tool, editor, collage and theme changes have not been tried by hand on Windows yet: go through the
test list below.

### Offline hardening (see docs/offline/OFFLINE.md)
- No network code: update check, model download, web map links removed; build.ps1 checks the imports.
- All image libraries are built from source with vcpkg (`tools/offline/prepare.ps1`); no prebuilt binaries.

### Features
1. **Location features removed** (EXIF location line, "show on map", Ctrl+Alt+L). "Remove location" (privacy) stays.
2. **Studio** (`src/LucidViewer/Studio/`, no ATL/WTL, no precompiled header, all non-ASCII as `\uXXXX`):
   - `StudioCore` image type, masks, blur, pixelate, inpainting, polygon/ellipse masks
   - `StudioAdjust` Photoshop-style adjustments (exposure ... curves, levels, HSL, color balance, clarity, dehaze,
     noise reduction, vignette, grain, effects) with relative radii for previews
   - `StudioRegions` finds photos, tables, diagrams and text blocks (classical image analysis)
   - `StudioQr` QR codes (vendored `quirc`, ISC) and links/e-mails in OCR text
   - `StudioText` text analysis, font matching against installed fonts (GDI+), erase + redraw in the same style
   - `StudioUi` immediate-mode dark side panel UI
   - `StudioEditor` editor window (selection rect/ellipse/freehand/smart, blur, pixelate, erase, cut, crop,
     drawing, add text, replace text, QR/links/OCR, adjustments panel, undo, save/copy)
   - `StudioCollage` free collage (free placement, scale, rotate, layers, border, radius, shadow, scatter, grid)
   - `StudioMonitors` saves every monitor of a capture as its own PNG
   - `Studio.h` public API; `StudioHost.cpp` connects the Windows OCR (`Ocr.h`) at program start
3. **Hooks into the program**
   - `MainDlg.cpp`: commands `IDM_STUDIO_EDIT` (Ctrl+Alt+E, "Edit in Studio...") and `IDM_STUDIO_COLLAGE`
     (Ctrl+Alt+K), menu Tools, context menu, command palette; `OpenInStudio()` converts the current image to BGRA
   - `StartScreen.cpp`: buttons "New collage" and "Editor"
   - `ScreenCapture.cpp`: overlay button "Edit" (Ctrl+E) -> editor; multi monitor save (setting
     `ScreenshotSaveMonitors`, default true, folder `<screenshot folder>\Ekranlar`); instant full screen save without
     overlay for games (`ScreenshotInstantHotkey`, default Ctrl+PrintScreen, `MODE_INSTANT`)
   - `LucidViewer.cpp`: `StudioHost::Install()` after `CoInitialize`
   - `LucidViewer.vcxproj(.filters)`: Studio files (NotUsing PCH, stdcpp17, `_CRT_SECURE_NO_WARNINGS`), quirc as C
   - `Config/symbols.km`, `Config/KeyMap.txt.default`, `Config/strings_tr.txt`, `Config/LucidViewer.ini(.tpl)`

## Build on Windows

Requirements: Visual Studio 2026 (the projects use toolset v145) with "Desktop development with C++" **and the ATL component**, git,
Inno Setup 6 for the setup (`winget install JRSoftware.InnoSetup`).

```powershell
# repository root, "Developer PowerShell for VS"
.\tools\offline\prepare.ps1          # WTL, ALL image libraries from source (vcpkg, 30-60 min the first time), VC runtime, model
.\tools\offline\build.ps1 -NoSetup   # build + check that no network library is imported
.\src\LucidViewer\bin\x64\Release\LucidViewer.exe
.\tools\offline\build.ps1            # also the setup: installer\Output\LucidViewer-<version>-Setup-x64.exe
```
There are no prebuilt libraries in the repository any more; prepare.ps1 is required. Only x64 is buildable
(Win32 configs reference the deleted prebuilt folders; ARM64 untouched).

### Notes on the MSVC build
- libpng is a CFG-built DLL now: never hand it the CRT `longjmp` (not a valid CFG target of the exe, ends the
  program on the first corrupt PNG). `PNGWrapper.cpp` redefines `png_jmpbuf` to use `PngLongjmp`.
- Security round (untested with MSVC): x64 now links vcpkg libs from `deps\x64` (`LUCID_VCPKG_LIBS`).
  Check lib names (`z.lib` should be right for zlib 1.3.2, else `zlib.lib`; `raw_r.lib`, `heif.lib`), that `heif_cxx.h` exists in vcpkg's libheif
  (else enable the port feature or copy the header), `#include <turbojpeg.h>` with libjpeg-turbo 3.2,
  and that `CETCompatible` + `/DEPENDENTLOADFLAG:0xA00` link. If a vcpkg port fails with the hardened triplet's
  `/CETCOMPAT`, drop that flag from the triplet for that port only, not for the exe.
- Speed/memory: x64 delay loads turbojpeg.dll, libpng16.dll, libwebp.dll, libwebpdemux.dll, jxl.dll, jxl_threads.dll, heif.dll, avif.dll, lcms2.dll, raw_r.dll (vcpkg names;
  `Helpers::IsDllAvailable` maps the old names jxl_dec.dll/libraw.dll). build.ps1 fails if one of them is loaded at
  start or missing. If vcpkg names a DLL differently, fix the vcxproj DelayLoadDLLs, the mapping and build.ps1 together.
  Never move them to the normal imports: the tray process would carry all codecs in memory.
- vcpkg: libheif is installed as `libheif[core,libde265]` (no x265 encoder); the LibRaw overlay port in
  `packaging/vcpkg-ports/libraw` drops JasPer (unused by LibRaw 0.22). prepare.ps1 fails if encoder/JPEG 2000 DLLs appear.
- Speed round: x64 Release has /GL + full LTCG (`WholeProgramOptimization` in the Release|x64 configuration group);
  `z.lib` is no longer linked by the exe (the program never calls zlib, libpng does). zlib is zlib-ng 2.3.3 in
  compatible mode (overlay `packaging/vcpkg-ports/zlib`): measured here with libpng 1.6.59, PNG decode 17-29 % faster,
  decoded pixels identical. If something links `z.lib`/`zlib.lib` wrongly, the overlay makes `zlib.lib` + `zlib1.dll`.
- Optional PGO: `build.ps1 -Pgo` (Python + Pillow). Instrumented build, trains with tools\bench on 2 MP/24 MP JPEG and
  24 MP PNG, optimized build. Measure with `tools\offline\bench.ps1` (add `-Compare <original exe>`), with and
  without PGO; keep PGO only if it is faster. Close every running Lucid Viewer before measuring.
- Monitor saves run on a low-priority background thread and no longer block the next screenshot; they are joined
  when the tray or /capture process ends.
- `ClipboardPrivacy.h` adds the `CanUploadToCloudClipboard` format after every SetClipboardData.
- `LucidViewer.cpp` calls SetDefaultDllDirectories and SetProcessMitigationPolicy(ProcessImageLoadPolicy)
  dynamically; if a delay-loaded DLL fails to load at runtime, check it is in System32 or the exe folder.
- Code in `MainDlg.cpp`, `ScreenCapture.cpp`, `StartScreen.cpp` was edited without compiling. Watch for typos.
- `/sdl` is on for the project: uninitialized variables or deprecated CRT functions become errors. The Studio files
  define `_CRT_SECURE_NO_WARNINGS`; quirc is compiled with SDL checks off.
- `Studio.h` is included after ATL/WTL; it only uses std headers and windows.h.
- Studio .cpp files must include `StudioWin.h` first (NOMINMAX before windows.h, GDI+ min/max workaround).
- If a Segoe MDL2 glyph on the start screen buttons looks wrong, change 0xE8B9 / 0xE70F in `StartScreen.cpp`.

## Theme round (untested with MSVC)
- `ThemePresets.h` (header only) is used by DarkUI.cpp, MainDlg.cpp and Studio/StudioUi.cpp; add it to the vcxproj
  as ClInclude if Visual Studio wants it listed. New command ids 16780-16792 (resource.h).
- Studio colors are no longer constants: `Studio::Theme::*` are inline variables set by `RefreshTheme()` from
  `Host::Theme` (StudioHost.cpp reads DarkUI::Colors()).
- prepare.ps1 collects license texts into deps\x64\licenses; the setup installs them.

## Fuzzing the Studio code (Linux or WSL with clang)
`tests/StudioFuzz/run.sh [seconds]`: libFuzzer + AddressSanitizer + UBSan over QR scanning and payload decoding, link
finding, smart regions, masks, blur/pixelate/inpaint, geometry and all adjustments. Seeds are real QR codes.
It found an out-of-bounds read in quirc (version table) and a NaN-to-int conversion; both fixed, see
`src/LucidViewer/Studio/quirc/CHANGES-LucidViewer.txt`. `regress_qr` keeps the first one fixed.

## Test list (do these with the user)
1. Start screen shows "Yeni kolaj" and "Düzenleyici"; both open their window.
2. Viewer: open a photo, Ctrl+Alt+E opens it in the editor.
3. Editor: rectangle / oval / freehand selection; Bulanıklaştır, Pikselleştir, Sil (fills from surroundings),
   Kes, Kopyala, Kırp, Saydam yap; Ctrl+Z.
4. Editor "Akıllı": regions are framed with labels; clicking selects; copy / save one; "Hepsini ayrı kaydet".
5. Editor "Bul": QR codes and links (OCR) are listed and copied on click; "Tüm yazıyı kopyala".
6. Editor "Yazıyı değiştir": drag over one line of text -> OCR text, closest fonts; edit and Ctrl+Enter.
   "Yazı ekle": click, type, font dialog, color, outline, shadow, box.
7. Editor "Ayarlar": every slider changes the preview live; Otomatik; Uygula; with a selection only that area.
8. Collage: add several photos, drag, corner handles, rotation handle, Serbest dağıt, Izgara, border/shadow,
   save PNG/JPG, copy.
9. Screenshot (PrintScreen): new "Düzenle" button and Ctrl+E open the editor with the selection.
10. Two monitors: after a screenshot `Pictures\Screenshots\Ekranlar` has one PNG per monitor in full resolution.
11. A game (e.g. GTA V, borderless or fullscreen): PrintScreen and Ctrl+PrintScreen (instant save, no overlay).
12. `build.ps1` network check passes; the setup installs and uninstalls cleanly.
13. View > Theme > Accent color / Background tone: every choice repaints the viewer, an open editor/collage and the
    title bars at once; the settings window shows AccentColor and BackgroundTone on its first page. Default (blue,
    neutral) must look exactly as before. Light theme: editor buttons and sliders visible.
14. About: the `file://licenses` link opens `{app}\licenses` (GPL, notices, libraries\*.txt, model license).
15. Editor status bar: zoom buttons work; hover hints show shortcut letters.

## Testing the Studio alone
`tests/StudioTest/StudioTestMain.cpp` opens the editor or the collage without the viewer (with a fake OCR that
reads `fake_ocr.txt`). Example with MSVC (x64 Native Tools prompt, repository root):
```
cl /std:c++17 /EHsc /O2 /DUNICODE /D_UNICODE /Isrc\LucidViewer\Studio tests\StudioTest\StudioTestMain.cpp src\LucidViewer\Studio\Studio*.cpp src\LucidViewer\Studio\quirc\*.c /Fe:studio-test.exe /link gdiplus.lib windowscodecs.lib ole32.lib shell32.lib comdlg32.lib comctl32.lib user32.lib gdi32.lib
studio-test.exe edit some.png
studio-test.exe collage a.jpg b.jpg c.jpg
```
(The C files of quirc compile as C in cl automatically because of the .c extension.)
