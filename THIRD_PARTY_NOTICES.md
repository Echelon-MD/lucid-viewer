# Credits and third-party software

**Lucid Viewer** by Cem Girgin is free software under the GNU General Public License v2 or later
([LICENSE.txt](LICENSE.txt), [COPYING.txt](COPYING.txt)). It is based on
**[JPEGView](https://github.com/sylikc/jpegview)** by David Kleiner and Kevin M (sylikc); the Turkish translation of
JPEGView is by Kaya Zeren.

Lucid Viewer uses the following libraries, code and data, each under its own license. The license texts are
installed in the `licenses` folder of the program (`licenses\libraries` for the libraries built with vcpkg).

## Libraries (built from source with vcpkg, dynamically linked)

| Component | Used for | License |
|---|---|---|
| [libjpeg-turbo](https://github.com/libjpeg-turbo/libjpeg-turbo) | JPEG | IJG, BSD-3-Clause, zlib |
| [libpng](https://github.com/pnggroup/libpng) with the APNG patch | PNG, APNG | PNG Reference Library License v2 |
| [zlib-ng](https://github.com/zlib-ng/zlib-ng) (zlib compatible build) | PNG, RAW | zlib |
| [libwebp](https://chromium.googlesource.com/webm/libwebp) (with libsharpyuv) | WebP | BSD-3-Clause |
| [libjxl](https://github.com/libjxl/libjxl) | JPEG XL | BSD-3-Clause |
| [Highway](https://github.com/google/highway) | JPEG XL (SIMD) | Apache-2.0 or BSD-3-Clause |
| [Brotli](https://github.com/google/brotli) | JPEG XL | MIT |
| [libheif](https://github.com/strukturag/libheif) | HEIF, HEIC | LGPL-3.0 |
| [libde265](https://github.com/strukturag/libde265) | HEIC (HEVC decoding) | LGPL-3.0 |
| [libavif](https://github.com/AOMediaCodec/libavif) | AVIF | BSD-2-Clause |
| [dav1d](https://code.videolan.org/videolan/dav1d) | AVIF (AV1 decoding) | BSD-2-Clause |
| [libyuv](https://chromium.googlesource.com/libyuv/libyuv) | AVIF (color conversion) | BSD-3-Clause |
| [LibRaw](https://github.com/LibRaw/LibRaw) | Camera RAW | LGPL-2.1 or CDDL-1.0 |
| [Little CMS](https://github.com/mm2/Little-CMS) | Color management | MIT |

The LGPL libraries (`heif.dll`, `libde265.dll`, `raw_r.dll`) are separate DLLs in the program folder; they can be
replaced by other builds of the same libraries. Their complete source is the one vcpkg downloads for the version in
`tools/offline/prepare.ps1` (vcpkg commit pinned there), with the build settings in `packaging/`.

## Code in the source of Lucid Viewer

| Component | Where | License |
|---|---|---|
| [quirc](https://github.com/dlbeer/quirc) by Daniel Beer (QR decoder, with two fixes) | `src/LucidViewer/Studio/quirc` | ISC |
| [QOI](https://github.com/phoboslab/qoi) by Dominic Szablewski | `src/LucidViewer/qoi` | MIT |
| dcraw by Dave Coffin (modified) | `src/LucidViewer/dcraw_mod.cpp` | dcraw license, distributed under the GPL v2 or later |
| APNG loader ("load4apng") by Max Stepin (modified) | `src/LucidViewer/PNGWrapper.cpp` | zlib |
| [WTL](https://sourceforge.net/projects/wtl/) (user interface headers, not part of the source, fetched at build time) | `deps/WTL-sf` | MS-PL |

## Data

| Component | Used for | License |
|---|---|---|
| [U²-Net](https://github.com/xuebinqin/U-2-Net) model by Xuebin Qin et al. (`u2net.onnx`, file from [rembg](https://github.com/danielgatis/rembg)) | Background removal | Apache-2.0 (model), MIT (rembg) |

## Microsoft components

The Microsoft Visual C++ runtime DLLs next to the program are redistributed under the terms of Visual Studio
("Distributable Code"); they are signed by Microsoft and checked when the program is built. Windows components used
through system interfaces (Windows Imaging Component, Windows.Media.Ocr, Windows ML, GDI+) are part of Windows and are
not redistributed.

### Note on WTL

WTL is licensed under the Microsoft Public License, which the Free Software Foundation considers incompatible with the
GPL. JPEGView has always been built with WTL, and Lucid Viewer keeps this as it is. For personal use this
does not matter; whoever distributes builds may want to know it.
