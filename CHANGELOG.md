# Changelog

## 1.3.0 (2026-12-13)

### New
- **Modernized Fluent UI & controls (with full Classic UI toggle)**:
  - Unified Dark and Light Fluent palettes with live Windows theme following (`ChromeTheme=auto|dark|light`), optional
    Windows system accent color (`UseSystemAccentColor=true`), Windows 11 DWM border tinting and rounded dialog corners,
    and automatic Windows High Contrast (`SPI_GETHIGHCONTRAST`) support.
  - **Compact single-row toolbar (`CompactToolbar=true` by default)**: combines the menu into a left `☰` menu button and
    anchors the Command Palette search pill (`Ctrl+Shift+P`), side panel toggle, and fullscreen button on the right. Switch
    back to the 2-row classic menu bar or full classic appearance (`ClassicUI=true`) anytime in *View* or *Settings*.
  - **Upgraded side panel**: draggable splitter to resize width (double-click resets to 290 px), interactive Fluent
    scrollbar, pill tabs (*Information* | *Edit* | *Draw*), EXIF camera info pills, smooth anti-aliased RGB histogram,
    one-click tone presets (*Vivid*, *B&W*, *Warm*, *Cool*), Fluent toggle switches, and dual-ring pill sliders with
    <kbd>Shift</kbd>+wheel fine nudging and click-to-reset modified value badges.
  - **Status bar & filmstrip**: interactive zoom level pill (`35 % ▾` with quick zoom menu), quick view toggles (filmstrip,
    folder grid, side panel), and anti-aliased rounded filmstrip cards.
  - **Modernized fullscreen HUD & crop tool**: frosted translucent dark pill overlays for navigation, image processing,
    EXIF, tooltips, filename badge, and zoom navigator; upgraded crop tool with dimmed outside mask, 3×3 rule-of-thirds
    grid, accent L-bracket corners, circular midpoint handles, and live `W × H px` badge.
  - **Unified theming across all dialogs**: *About*, *Batch copy*, *Crop size*, *Similar photos* (with reclaimable MB
    summary), *Export* (with Fluent quality slider), *File associations*, *Help*, *Manage Open With*, *Resize*, and
    annotation dialogs (*Add text*, *Signature*) now follow the active Dark/Light theme.
  - **Folder Grid, Start Screen & Screenshot polish**: Folder Grid gains a pinned top bar (`S`/`M`/`L` tile sizes, Select
    all, Close), format badges (`RAW`, `HEIC`, `PNG`, `WEBP`, `AVIF`, `JXL`, `GIF`), and a floating multi-selection action
    bar (*Compare*, *PDF*, *Rename*, *Delete*, *Clear*); Start Screen adds quick-access folder pills (*Pictures*,
    *Screenshots*, *Downloads*); Screenshot tool remembers color/width across sessions (HKCU), supports <kbd>Shift</kbd>
    1:1 square region selection, and shows Fluent accent toast cards.
  - **Per-Monitor V2 DPI & touch/touchpad input**: crisp live scaling across multi-DPI monitors (`WM_DPICHANGED`),
    fractional Precision Touchpad wheel accumulation, and two-finger pan/pinch-zoom gestures (`GID_PAN`, `GID_ZOOM`).

### Performance & Fixes
- **Start Screen & thumbnail memory optimization**: replaced unbounded thumbnail map and detached threads with a bounded
  O(1) LRU cache (`120` cards), visible-first lazy loading, clean joinable workers, and `ShellThumbnails` high-quality
  downscaling for oversized Windows Shell bitmaps — cutting Start Screen RAM from ~274 MB WS / 249 MB Private down to
  **~38 MB WS / 11 MB Private** (−86% WS, −95% Private) and startup CPU by 73% on large pinned collections.
- **Smoother UI rendering & record startup speed**:
  - Pipelined startup decoding (`CJPEGProvider::PrefetchStartupFile` overlaps decoding with panel creation and folder
    scanning), detached unused IME context on the main image canvas (`ImmAssociateContext`), deferred non-client chrome
    painting until after `OnInitDialog` completes, and flushed the first photo frame synchronously (`UpdateWindow`) —
    bringing startup down to **84 ms** (2 MP JPEG), **137 ms** (24 MP JPEG at **102 MB** RAM), and **416 ms** (24 MP PNG).
  - **Zero-copy static PNG fast path (`PNGWrapper.cpp`)**: decodes non-animated PNGs directly from the caller buffer into
    a single output pixel buffer, eliminating 3 intermediate frame buffers (~288 MB of allocations/page faults on 24 MP PNGs)
    and redundant full-image `memcpy` passes.
  - Added persistent offscreen bitmap buffers (`CCachedSurface`) and cached GDI+ fonts in `WindowChrome`, `StartScreen`,
    and `FolderGrid`; selective chrome surface repaints (`PaintParts`), cached toolbar layout measurement, coalesced
    frame-only filmstrip redraws (no redundant client image repaints), lazy `CStartScreen` creation when opening photos
    directly, and skipped redundant chrome repaints during scrolling and image panning.
- **GDI+/GDI scoping fix**: separated all `Gdiplus::Graphics` lifetimes from raw GDI `StretchBlt`/`DrawText` calls across
  `WindowChrome`, `MainDlg`, `Tooltip`, `GUIControls`, `CropCtl`, `ScreenCapture`, and `DarkUI`, and moved filmstrip
  scroll arrows outside the thumbnail clip rect.

## 1.2.0 (2026-12-13)

### New
- **Command palette** (<kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>P</kbd>, Help menu): searchable window listing Lucid Viewer
  commands with their current keyboard shortcuts; searches both English and translated names.
- **Combine images into a single PDF**: select multiple images in the folder thumbnails (<kbd>G</kbd>) → *Combine into PDF...*,
  or from the command line with `/mergepdf:<output.pdf> <files...>`.
- **Animated image playback controls**: status bar controls for animated GIF, APNG and WebP files with play/pause,
  previous/next frame stepping, playback speed (`0.5x`, `1x`, `2x`), frame counter and *Save frame* as PNG.
- **Screenshot tool upgrades**:
  - **Fullscreen game & HDR capture**: uses DXGI Desktop Duplication per monitor (dynamically loaded, with automatic GDI
    fallback and HDR scRGB/10-bit tone mapping), a low-level keyboard hook for reliable <kbd>PrintScreen</kbd> capture in
    DirectX/Vulkan fullscreen games, and reliable topmost foreground activation.
  - **More shapes & Shift-constrain**: added **Ellipse / Circle**, **Straight line**, and **Filled rectangle** tools with
    <kbd>Shift</kbd>-constrained perfect circles, squares, and 45° lines in both the screenshot tool (in a compact 2-column
    vector-icon bar) and the viewer's Draw panel.
  - **Pin to screen** (<kbd>Ctrl</kbd>+<kbd>P</kbd> or toolbar button): keeps a captured region floating on top of other
    windows; drag to move, scroll to zoom, <kbd>Ctrl</kbd>+<kbd>C</kbd> to copy, <kbd>Esc</kbd> or double click to close.
  - **Delayed capture (3 s / 5 s)**: Tools menu, tray menu, or `/capture /delay:3` with a live countdown overlay to capture
    menus and tooltips.
  - **Gaussian blur** and **step numbering (`1`, `2`, `3`)** tools in both the Draw panel and the screenshot tool.
- **Much faster large photo transitions (20 MB+ files)**:
  - Parallel multi-threaded read-ahead decoding (`2`–`4` worker threads depending on CPU cores) and a memory-budgeted
    bidirectional cache (`6` buffers, keeping both forward and backward neighbors warm on direction changes).
  - Up to `8` CPU cores used automatically for SIMD HQ resampling (previously capped at `4`), larger resize filter cache,
    `FILE_FLAG_SEQUENTIAL_SCAN` I/O, lock-free TurboJPEG allocation without `GlobalAlloc`, and fast-path opaque alpha loops
    for PNG/WebP/JXL/AVIF/HEIF.
  - Eliminated UI-thread stalls during browsing: reuses the background-computed histogram when color sliders are neutral,
    caches status bar file sizes, skips redundant window resizes when consecutive photos share dimensions, and uses
    fast-first-frame progressive display when skipping rapidly past prefetch.
- **Refined UI design & usability**:
  - Updated dark and light palettes with cleaner button contrast, subtle borders, active-tool accent outlines, slider hover
    states, filmstrip hover feedback, status bar middot separators, a toolbar button for the Command Palette, and reorganized
    Draw panel sections.
  - Fixed status bar hit-testing, hover highlights, and tooltips for animated image playback buttons.
- **Faster similar photo finder & smart cleanup**: similarity grouping now uses exact 7-band Multi-Index Hashing on the
  background thread with reusable GDI resources, adds a **Recycle smaller copies** action (keeping the largest photo in
  each group after confirmation) and updates group counts immediately after deletions.
- **XMP GPS removal**: *Remove GPS location* now also strips `exif:GPS*` attributes and elements from XMP chunks in PNG
  (`iTXt`) and WebP (`XMP `) files.

### Fixed
- **JPEG MPF parser overflow**: fixed a 32-bit integer overflow in `FindMpf` (`16 * nCount`) and added TIFF magic header
  verification; `CJpegTrailerGuard::Restore` now uses atomic `WriteFileData` replacement.
- **Folder thumbnails shutdown & cache**: worker threads are now joined before GDI+ shutdown instead of detached, and the
  thumbnail cache uses O(1) LRU eviction instead of clearing all 1,500 thumbnails at once. Shared shell thumbnail loading
  (`ShellThumbnails`) also fixes top-down DIB handling on the start screen.
- **Directory watcher stability**: fixed `CreateFile` `INVALID_HANDLE_VALUE` check, switched from `_beginthread` /
  `TerminateThread` to `_beginthreadex` with clean shutdown, and fixed `WaitForMultipleObjects` handle count tracking.
- **Batch converter IPC & resources**: validated `WM_COPYDATA` pointer/alignment/size, kept pumping messages during
  single-file conversions so subsequent Explorer invocations do not stall, checked `_beginthreadex`, and released the
  progress window font.
- **Text utilities hardening (`TextUtils.h`)**: single-pass `ExpandRenamePattern` prevents placeholder injection when a
  file name contains `{date}` or `{n}`, blocks invalid/reserved Windows file names (`..`, `CON`, trailing dots, control
  chars), fixes overlapping matches in `ContainsCommandName`, validates `ImageMimeType`, preserves previous filters on
  empty `from:`/`to:` in `ParseSearchQuery`, and handles consecutive dots in `CompareVersions`.
- **Duplicates, Share, OCR & Background removal**: added `CreateDIBSection` NULL check and coalesced progress messages
  to prevent 10,000-message queue overflow dropping `WM_SCAN_DONE`; fixed multi-window `DataTransferManager` registration,
  exception-safe deferral completion and balanced `OleUninitialize`; added buffer validation and `>= 1` target dimension
  clamping for extreme aspect ratios in OCR; added `CoInitializeEx` and atomic `MoveFileExW` for model download.
- **Date parser & GPS offset bounds**: rejected negative hour/minute/second values in `ParseDate`/`ParseExifDate` and
  protected TIFF header/IFD0 in `StripGps`.

### Testing & CI
- Extracted pure production helpers into `CoreUtils.h` and expanded `tests/UnitTests/UnitTests.cpp` to directly test
  production parsers, XMP GPS stripping, Multi-Index Hashing, LRU eviction, IPC validation and concurrency invariants.
- Added permanent corrupt-file & converter smoke tests (`tests/FuzzTests/run_corrupt_tests.ps1`) to GitHub Actions CI.

## 1.1.4 (2026-12-13)

There is no release 1.1.3, its ARM64 build failed.

### Fixed
- **Next image after rating**: with the default sorting by modification date, a photo rated with <kbd>1</kbd> to
  <kbd>5</kbd> became the newest file and moved to the end of the folder, so the next image was the first one. Photos
  keep their position now when their rating, tags or metadata are changed, until the list is sorted again.

## 1.1.2 (2026-11-11)

### Security
- **BMP and TGA files with huge sizes**: the size of the pixel buffer was calculated in 32 bit and could wrap around
  (e.g. 32768 x 32769 pixels), the pixels were then written beyond the buffer. Such files are now rejected. The same
  calculation is fixed for PSD files, and the scan line table of RLE compressed PSD files is checked against the file.
- **EXIF data**: offsets from the file (text, comments, numbers, GPS position, thumbnail) are checked against the size
  of the EXIF block before they are read.
- **Programs started by Lucid Viewer** (`cmd` of the delete command `UserCmd0` and other user commands, Notepad for the
  INI file and the keyboard shortcuts) are no longer searched in the current folder, which is often the folder of the
  opened image. A `cmd.exe` put into a folder of images does not run. DLLs are not loaded from the current folder either.
- **Restart without cmd.exe**: after a change of the language or of the screenshot settings the program starts itself
  again directly and waits for the old process (`/waitpid`). File names with `%` are no longer changed by cmd.
- **Background removal model**: the copy installed by setup and the copy of JPEGView are checked with their SHA-256 too,
  a damaged or replaced model is downloaded again instead of being used.
- **Single instance**: the file name another program sends is only accepted with an ending 0 and the length of a path.
- **PNG files with errors in the image data** (e.g. a file that ends too early): libpng jumped back into a function
  that had already returned. This was hidden until now; the error is now handled where the image data is read.
- **Errors are no longer hidden**: the program is compiled with standard C++ exception handling (`/EHs`) instead of
  `/EHa`, so a memory access error ends the program with a crash dump instead of running on with damaged memory.
  A missing image library (e.g. `heif.dll`) is checked before it is used, the program keeps running without it.
  About 2900 damaged images of all formats Lucid Viewer reads itself were converted without a crash.
- Release builds use Control Flow Guard, CET shadow stack compatibility and the SDL checks of the compiler.
- **`/silent`** for conversions from the command line: no message is shown, the exit code tells the result.
- **Crash dumps** are now written in release builds too (`%APPDATA%\LucidViewer\*.dmp`, stacks only, nothing is sent).
  The symbol files (PDB) are attached to each release as `LucidViewer-<version>-symbols-<arch>.zip`.
- **Build**: the workflows only read the repository; a separate job without the code of the repository creates the
  draft release and a `SHA256SUMS.txt`. Actions are pinned to commits, Inno Setup and wingetcreate to fixed versions,
  wingetcreate is checked with its SHA-256.

## 1.1.1 (2026-11-11)

### New
- **Select text in the photo**: *Copy text from image* (toolbar **T**, Tools menu) now marks the recognized words on the
  image. Drag over the words to copy them, double click copies a line, <kbd>Ctrl</kbd>+<kbd>A</kbd> selects all,
  <kbd>Ctrl</kbd>+<kbd>C</kbd> copies, <kbd>Esc</kbd> ends. Running the command again copies all text.
- **Save, Don't save, Cancel**: every question about unsaved changes uses these buttons instead of Yes and No (image,
  settings window, keyboard shortcuts, default parameters).
- **All texts of the settings window can be translated**: the names of the settings, their descriptions and the texts of
  the list values go through the string tables (`strings_xx.txt`) like the rest of the program, so one file per language
  is enough. Turkish, German, French and Spanish are complete. The search finds the English and the translated words.
- **Metadata tab with names of its own**: the common fields have translated names of Lucid Viewer instead of the names
  Windows gives, the technical fields (e.g. `System.Photo.FNumberDenominator`) are hidden. **Choose fields...** shows or
  hides any field of the photo (setting `MetadataFields`).

### Fixed
- A cropped, resized or mirrored image and drawings drawn into the image were lost without a question when going to
  another image or closing; now Lucid Viewer asks to save them. Also when another image is opened from the thumbnails of
  the folder, with *Go to image number* or with the marked image.
- <kbd>Esc</kbd> in full screen leaves full screen first, also when `EscapeClosesWindow=true`.
- Closing the settings or keyboard shortcut window with changes asks to save them instead of discarding them.
- Translated texts that did not fit: the dialogs (batch rename, resize, crop size, print, open with, file extensions,
  about) grow with longer texts, the buttons of the settings and keyboard shortcut windows are as wide as their text and
  long setting names wrap. The settings window can be resized and maximized.

## 1.1.0 (2026-11-05)

### New
- **Thumbnails of the folder** (<kbd>G</kbd>, toolbar button): a grid of all images of the folder, a search result or
  dropped files. Select several with <kbd>Ctrl</kbd>/<kbd>Shift</kbd> + click, <kbd>Shift</kbd> + arrow keys or
  <kbd>Ctrl</kbd>+<kbd>A</kbd>, then rate them (<kbd>0</kbd>–<kbd>5</kbd>), add or remove tags, copy them
  (<kbd>Ctrl</kbd>+<kbd>C</kbd>, to paste in Explorer), copy or move them to a folder, rename them (<kbd>F2</kbd>),
  convert them or move them to the recycle bin (<kbd>Del</kbd>). Enter or a double click opens the image.
- **Timeline** (<kbd>Shift</kbd>+<kbd>G</kbd>): the thumbnails sorted by the date taken, grouped by month.
- **Compare** two selected images side by side in a window of their own, zoom and move both at once.
- **Batch rename** with a pattern: `{name}`, `{n}` (number), `{date}` and `{time}` (taken), with a preview.
- **Search photos** (<kbd>Ctrl</kbd>+<kbd>F</kbd>) in a folder and its sub folders by words of the name, `tag:`, `stars:`,
  `from:` and `to:` (date taken); the results are shown as thumbnails and can be browsed like a folder.
- **Copy file** (<kbd>Ctrl</kbd>+<kbd>Alt</kbd>+<kbd>C</kbd>): the file itself goes to the clipboard and can be pasted in
  Explorer, a mail or a chat.
- **Copy to folder** (<kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>F</kbd>) and **Move to folder** (<kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>X</kbd>)
  in the File and context menu. The last folder is suggested (also after a restart), a move shows the next photo and
  can be undone.
- **File properties** (<kbd>Alt</kbd>+<kbd>Shift</kbd>+<kbd>Enter</kbd>): the properties window of Explorer.
- **Open with another app** (<kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>O</kbd>): the *Open with* window of Windows.
- After removing the background, <kbd>Ctrl</kbd>+<kbd>C</kbd> copies the whole image **with transparency** (PNG on the
  clipboard, for Word, PowerPoint, browsers and chats; on white for other programs).
- Pinned and recent photos on the start screen follow a file that is moved or renamed in Lucid Viewer.
- **Tags** (digiKam-like): <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>G</kbd> edits the tags of a photo, they are written into
  the file as Windows keywords (Explorer, digiKam, Lightroom read them), undo works. <kbd>Ctrl</kbd>+<kbd>Alt</kbd>+<kbd>G</kbd>
  shows only the photos of the folder with a tag, the status bar shows the active filter.
- **Sort by date taken** (EXIF, <kbd>Ctrl</kbd>+<kbd>Alt</kbd>+<kbd>T</kbd>, also `FileDisplayOrder=DateTaken`), oldest first.
- **Show on map** (<kbd>Ctrl</kbd>+<kbd>Alt</kbd>+<kbd>L</kbd>): the GPS location of the photo on OpenStreetMap.
- **Go to image number** (<kbd>Ctrl</kbd>+<kbd>G</kbd>), **Duplicate file** (<kbd>Ctrl</kbd>+<kbd>Alt</kbd>+<kbd>D</kbd>),
  **Copy file name** (<kbd>Ctrl</kbd>+<kbd>Alt</kbd>+<kbd>N</kbd>), **Copy as data URI (base64)** for HTML, CSS and Markdown.
- **Pick color** (<kbd>Ctrl</kbd>+<kbd>Alt</kbd>+<kbd>P</kbd>): the next click copies the color of the pixel as `#RRGGBB`.
- **Set as lock screen** in the wallpaper menu.
- Lossless 180° rotation on <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>R</kbd>.
- Pinch zoom with two fingers on touch screens.
- Several dropped files are a list of their own, the arrow keys go through them.
- `OpenLastImage` setting: started without an image, the photo viewed last is opened instead of the start screen.
- **Open in new window** (<kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>N</kbd>, command line `/newwindow`): a second window, also
  in single instance mode, to compare two photos side by side.
- **Help → Check for updates**: compares the version with the latest release on GitHub and opens the download page.
  Only on request, the program never checks by itself.

### Fixed
- Possible crash when closing the window: the start screen thumbnails and drawings were deleted after GDI+ was shut down.
- Open in the existing window (*SingleInstance*): the window was not found while it showed the start screen, a window
  of another program with "Lucid Viewer" in its title could be taken for it, and the window was not brought to the front
  or restored when minimized. Starting the program again without a file now only brings the window to the front.
- Explorer *Convert to* with many files: files handed over at the very end of a conversion were not converted.
- Deleting a file with a path longer than 260 characters could overwrite memory.
- *Set as default viewer* did nothing on Windows 10 and 11, it now opens the default apps page of the Windows settings
  (on Windows 11 the page of Lucid Viewer) and does not register the program a second time after an all-users setup.
- Closing the window with a slow network folder in the thumbnail strip could crash.
- The background removal model downloaded by the program is checked (SHA-256, as the setup does). A broken download
  was kept before and background removal failed until the file was deleted by hand.
- Dropping a file with a long path opened a cut path, a dropped item that does not exist was taken for a folder,
  and the drop was not released while a panel was open. Folders longer than 260 characters were not watched for changes.
- Two screenshots in the same second had the same file name, the second one overwrote the first.
- Changing permissions of a protected file association kept only the allowed entries of the original list.

### Old JPEGView parts and leftovers removed
- A key map taken over from JPEGView now gets the default keys of all Lucid Viewer commands (toolbar, side panel,
  edit, compare, draw, OCR, metadata...) that it does not name and whose key is free; before, only the newest
  commands got them. `IDM_UNDO` is no longer mistaken for `IDM_UNDO_TRANSPARENCY` when checking a user key map.
- Leftovers of the versions before the rename are removed: the autostart value *JPEGView Screenshot* (it started the tray
  tool again although it was switched off), the old tray tool that held the Print Screen key, and the Explorer verb
  *JPEGView.Convert* that showed a second *Convert to* menu. The setup removes them as well and also waits for the old
  tray tool.
- The uninstaller removes the registrations the program writes for the user (Open with, default apps).
- Temporary files of metadata changes are named `.lucidviewer-tmp`, the program and its code no longer use the JPEGView
  names (`AppDataPath`, `RegisterApp`, `APP_TITLE`...). The library build scripts write to `src\LucidViewer` again, the
  dead branch for the removed VS2017 project is gone.
- `KeyMap-README.html` lists all commands of Lucid Viewer again, the license line of the string tables points to this
  repository.

### Changed
- All texts of Lucid Viewer are translated to Turkish, German, French and Spanish; `strings.txt` lists all English texts
  for translators.
- WICLoader.dll and the installer carry the product name *Lucid Viewer* and the same version as the program (one
  version in `src/Version.h`), as code signing requires.

### Project
- Native **ARM64** version for Windows on ARM (setup and portable zip). The image libraries are built with vcpkg in CI;
  the SSE/AVX code is x86 only, ARM64 uses the C++ implementation of the image pipeline.
- Code signing with SignPath is paused, the signing steps were removed from the build workflow.
- winget package `CemGirgin.LucidViewer` (`packaging/winget`), new versions are sent to winget-pkgs when a release is
  published.
- Wiki with installation, feature pages, keyboard shortcuts, settings and command line reference (`docs/wiki`).
- SignPath configuration for signed releases (`.signpath`).

## 1.0.0 (2026-11-05)

First release of Lucid Viewer, based on JPEGView 1.3.46 (with the updated codecs by qbnu).

### New
- Modern window: toolbar, status bar, filmstrip and a side panel with Information, Edit and Draw tabs; dark and light theme.
- Start screen with recent, pinned and screenshot photos.
- Editing: exposure, contrast, temperature, tint, vignette and more sliders with an Auto button, before/after comparison, crop with aspect ratios, straighten, resize; undo and redo for every change.
- Drawing tools, text, pixelate and a reusable signature.
- Copy text from images (OCR) with word selection.
- AI background removal on the device (U²-Net, downloaded on request) and color removal with transparent PNG output.
- Screenshot tool with region and window selection, markup, magnifier and OCR (Print Screen).
- Convert to JPG, PNG, WebP, HEIC, PDF and more from Explorer's right-click menu, the command line or a whole folder.
- Star ratings with filter and sort, metadata view and editor, remove GPS location (also PNG and WebP).
- Similar photo finder, export with size estimate, Windows Share, drag photos out of the window.
- Searchable settings window and keyboard shortcut editor.
- Installer with optional AI model download, preferences and appearance pages; portable zip.

### Faster
- 24 MP JPEG on screen in ~140 ms instead of ~345 ms: the star rating is read in the background, large photos show a fast first frame, rarely used DLLs are loaded on demand.

### Changed
- Settings are stored in `%APPDATA%\LucidViewer`. The settings of JPEGView are copied on the first start.

The history of JPEGView is in [docs/history/JPEGView-CHANGELOG.txt](docs/history/JPEGView-CHANGELOG.txt).
