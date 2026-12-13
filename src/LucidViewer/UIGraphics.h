#pragma once

// Lightweight anti-aliased GDI+ rendering primitives and persistent offscreen surface helper
// shared across WindowChrome, DarkUI, ScreenCapture, and modern overlays.

#include <gdiplus.h>
#include <vector>
#include <algorithm>
#include "CoreUtils.h"

namespace UIGraphics {

	inline Gdiplus::Color ToColor(COLORREF c, BYTE alpha = 255) {
		return Gdiplus::Color(alpha, GetRValue(c), GetGValue(c), GetBValue(c));
	}

	inline COLORREF BlendColor(COLORREF a, COLORREF b, float t) {
		uint8_t r = 0, g = 0, bl = 0;
		CoreUtils::BlendColorRgb(GetRValue(a), GetGValue(a), GetBValue(a),
			GetRValue(b), GetGValue(b), GetBValue(b), t, r, g, bl);
		return RGB(r, g, bl);
	}

	inline void AddRoundRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
		if (w <= 0.0f || h <= 0.0f) return;
		float maxR = (std::min)(w, h) * 0.5f;
		if (r > maxR) r = maxR;
		if (r <= 0.5f) {
			path.AddRectangle(Gdiplus::RectF(x, y, w, h));
			return;
		}
		float d = r * 2.0f;
		path.AddArc(x, y, d, d, 180.0f, 90.0f);
		path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
		path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
		path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
		path.CloseFigure();
	}

	inline void FillRoundRect(Gdiplus::Graphics& g, const CRect& rc, COLORREF fill, float radius,
		COLORREF border = CLR_INVALID, float borderW = 1.0f, BYTE fillAlpha = 255, BYTE borderAlpha = 255) {
		if (rc.Width() <= 0 || rc.Height() <= 0) return;
		Gdiplus::GraphicsPath path;
		float inset = (border != CLR_INVALID) ? 0.5f : 0.0f;
		AddRoundRect(path, rc.left + inset, rc.top + inset,
			(float)rc.Width() - 2.0f * inset, (float)rc.Height() - 2.0f * inset, radius);
		if (fill != CLR_INVALID && fillAlpha > 0) {
			Gdiplus::SolidBrush brush(ToColor(fill, fillAlpha));
			g.FillPath(&brush, &path);
		}
		if (border != CLR_INVALID && borderAlpha > 0) {
			Gdiplus::Pen pen(ToColor(border, borderAlpha), borderW);
			g.DrawPath(&pen, &path);
		}
	}

	inline void DrawToggleSwitch(Gdiplus::Graphics& g, const CRect& rc, bool bChecked, bool bHover, bool bEnabled,
		float scale, COLORREF accent, COLORREF accentKnob, COLORREF offFill, COLORREF offBorder, COLORREF offKnob) {
		float w = (float)rc.Width();
		float h = (float)rc.Height();
		if (w < 8.0f || h < 6.0f) return;
		Gdiplus::GraphicsPath path;
		AddRoundRect(path, rc.left + 0.5f, rc.top + 0.5f, w - 1.0f, h - 1.0f, (h - 1.0f) * 0.5f);
		if (bChecked) {
			COLORREF fill = bEnabled ? (bHover ? BlendColor(accent, RGB(255, 255, 255), 0.12f) : accent) : offBorder;
			Gdiplus::SolidBrush brush(ToColor(fill));
			g.FillPath(&brush, &path);
		} else {
			COLORREF fill = bHover && bEnabled ? BlendColor(offFill, offKnob, 0.12f) : offFill;
			Gdiplus::SolidBrush brush(ToColor(fill));
			g.FillPath(&brush, &path);
			Gdiplus::Pen pen(ToColor(bHover && bEnabled ? offKnob : offBorder), (std::max)(1.0f, 1.1f * scale));
			g.DrawPath(&pen, &path);
		}
		float knobD = h - (bHover && bEnabled ? 4.5f : 6.0f) * scale;
		if (knobD < 4.0f) knobD = 4.0f;
		float cy = rc.top + h * 0.5f;
		float cx = bChecked ? (rc.right - h * 0.5f) : (rc.left + h * 0.5f);
		Gdiplus::SolidBrush knobBrush(ToColor(bChecked ? accentKnob : offKnob));
		g.FillEllipse(&knobBrush, cx - knobD * 0.5f, cy - knobD * 0.5f, knobD, knobD);
	}

	inline void DrawPillSlider(Gdiplus::Graphics& g, int trackLeft, int trackRight, int trackY, int defaultX, int knobX,
		float scale, COLORREF trackColor, COLORREF accentColor, COLORREF tickColor, COLORREF knobOuter, COLORREF knobInner,
		bool bEnabled, bool bHover, bool bDragging) {
		float trackH = (std::max)(3.0f, 3.5f * scale);
		float trackW = (float)(std::max)(1, trackRight - trackLeft);
		Gdiplus::GraphicsPath trackPath;
		AddRoundRect(trackPath, (float)trackLeft, trackY - trackH * 0.5f, trackW, trackH, trackH * 0.5f);
		Gdiplus::SolidBrush trackBrush(ToColor(trackColor));
		g.FillPath(&trackBrush, &trackPath);

		// Subtle default tick mark
		Gdiplus::Pen tickPen(ToColor(tickColor, 180), (std::max)(1.0f, scale));
		g.DrawLine(&tickPen, (float)defaultX, trackY - 4.5f * scale, (float)defaultX, trackY + 4.5f * scale);

		// Active filled segment from default mark to knob
		if (bEnabled && knobX != defaultX) {
			float x1 = (float)(std::min)(defaultX, knobX);
			float x2 = (float)(std::max)(defaultX, knobX);
			Gdiplus::GraphicsPath fillPath;
			AddRoundRect(fillPath, x1, trackY - trackH * 0.5f, (std::max)(trackH, x2 - x1), trackH, trackH * 0.5f);
			Gdiplus::SolidBrush fillBrush(ToColor(accentColor));
			g.FillPath(&fillBrush, &fillPath);
		}

		// Fluent dual-ring thumb (outer surface circle + inner accent core that expands on hover/drag)
		float outerR = (bDragging ? 7.0f : (bHover ? 6.5f : 6.0f)) * scale;
		if (bEnabled && (bHover || bDragging)) {
			float haloR = outerR + 3.0f * scale;
			Gdiplus::SolidBrush haloBrush(ToColor(accentColor, bDragging ? 52 : 34));
			g.FillEllipse(&haloBrush, knobX - haloR, trackY - haloR, haloR * 2.0f, haloR * 2.0f);
		}
		Gdiplus::SolidBrush outerBrush(ToColor(bEnabled ? knobOuter : trackColor));
		g.FillEllipse(&outerBrush, knobX - outerR, trackY - outerR, outerR * 2.0f, outerR * 2.0f);
		Gdiplus::Pen ringPen(ToColor(bEnabled ? (bHover || bDragging ? accentColor : tickColor) : trackColor, 170), (std::max)(1.0f, scale));
		g.DrawEllipse(&ringPen, knobX - outerR, trackY - outerR, outerR * 2.0f, outerR * 2.0f);

		float innerR = (bDragging ? 3.8f : (bHover ? 4.2f : 3.2f)) * scale;
		Gdiplus::SolidBrush innerBrush(ToColor(bEnabled ? knobInner : tickColor));
		g.FillEllipse(&innerBrush, knobX - innerR, trackY - innerR, innerR * 2.0f, innerR * 2.0f);
	}

	inline void DrawSmoothHistogram(Gdiplus::Graphics& g, const CRect& rect,
		const int* chGrey, const int* chR, const int* chG, const int* chB,
		bool bDark, COLORREF bgColor, COLORREF borderColor, float scale) {
		FillRoundRect(g, rect, bgColor, 6.0f * scale, borderColor, 1.0f);
		if (chGrey == NULL || chR == NULL || chG == NULL || chB == NULL || rect.Width() < 8 || rect.Height() < 8) return;

		int nMax = 1;
		const int* channels[4] = { chGrey, chR, chG, chB };
		for (int c = 0; c < 4; c++) {
			for (int i = 1; i < 255; i++) {
				if (channels[c][i] > nMax) nMax = channels[c][i];
			}
		}

		// Clip inside rounded card
		Gdiplus::GraphicsPath clipPath;
		AddRoundRect(clipPath, rect.left + 1.0f, rect.top + 1.0f, (float)rect.Width() - 2.0f, (float)rect.Height() - 2.0f, 5.0f * scale);
		Gdiplus::GraphicsState st = g.Save();
		g.SetClip(&clipPath);

		// Subtle 1/4 vertical exposure grid lines
		Gdiplus::Pen gridPen(ToColor(borderColor, bDark ? 85 : 110), 1.0f);
		for (int q = 1; q <= 3; q++) {
			float gx = rect.left + rect.Width() * (q * 0.25f);
			g.DrawLine(&gridPen, gx, (float)rect.top, gx, (float)rect.bottom);
		}

		float left = (float)(rect.left + 2);
		float bottom = (float)(rect.bottom - 1);
		float plotW = (float)(rect.Width() - 4);
		float plotH = (float)(rect.Height() - 6);
		const int SAMPLES = 128;

		auto BuildPoints = [&](const int* ch, std::vector<Gdiplus::PointF>& pts, bool bCloseArea) {
			pts.clear();
			pts.reserve(SAMPLES + (bCloseArea ? 2 : 0));
			if (bCloseArea) pts.push_back(Gdiplus::PointF(left, bottom));
			for (int i = 0; i < SAMPLES; i++) {
				int bin = i * 255 / (SAMPLES - 1);
				// Mild 3-bin smoothing for clean anti-aliased curves
				int b0 = (std::max)(0, bin - 1);
				int b2 = (std::min)(255, bin + 1);
				double val = (ch[b0] + 2.0 * ch[bin] + ch[b2]) * 0.25;
				float y = bottom - (float)(std::min)((double)plotH, (val * plotH) / nMax);
				float x = left + plotW * ((float)i / (SAMPLES - 1));
				pts.push_back(Gdiplus::PointF(x, y));
			}
			if (bCloseArea) pts.push_back(Gdiplus::PointF(left + plotW, bottom));
		};

		// Soft luminance filled area
		std::vector<Gdiplus::PointF> pts;
		BuildPoints(chGrey, pts, true);
		Gdiplus::SolidBrush lumaBrush(bDark ? Gdiplus::Color(55, 200, 205, 215) : Gdiplus::Color(60, 90, 95, 108));
		g.FillPolygon(&lumaBrush, &pts[0], (INT)pts.size());

		// Translucent RGB filled curves + crisp lines
		const Gdiplus::Color fills[3] = {
			Gdiplus::Color(bDark ? 42 : 34, 240, 82, 82),
			Gdiplus::Color(bDark ? 42 : 34, 72, 205, 110),
			Gdiplus::Color(bDark ? 46 : 38, 86, 156, 255)
		};
		const Gdiplus::Color strokes[3] = {
			Gdiplus::Color(220, 240, 86, 86),
			Gdiplus::Color(220, 74, 208, 112),
			Gdiplus::Color(230, 90, 158, 255)
		};
		for (int c = 0; c < 3; c++) {
			BuildPoints(channels[c + 1], pts, true);
			Gdiplus::SolidBrush cb(fills[c]);
			g.FillPolygon(&cb, &pts[0], (INT)pts.size());
			Gdiplus::Pen cp(strokes[c], (std::max)(1.1f, 1.25f * scale));
			g.DrawLines(&cp, &pts[1], (INT)(pts.size() - 2));
		}

		g.Restore(st);
	}

	// Reusable offscreen GDI surface that avoids per-paint CreateCompatibleBitmap churn
	class CCachedSurface {
	public:
		CCachedSurface() : m_hDC(NULL), m_hBitmap(NULL), m_hOldBitmap(NULL), m_nWidth(0), m_nHeight(0) {}
		~CCachedSurface() { Release(); }

		CCachedSurface(const CCachedSurface&) = delete;
		CCachedSurface& operator=(const CCachedSurface&) = delete;

		HDC Prepare(HDC hRefDC, int nWidth, int nHeight) {
			if (nWidth <= 0 || nHeight <= 0) return NULL;
			if (m_hDC != NULL && m_nWidth == nWidth && m_nHeight == nHeight) {
				return m_hDC;
			}
			Release();
			m_hDC = ::CreateCompatibleDC(hRefDC);
			if (m_hDC == NULL) return NULL;
			m_hBitmap = ::CreateCompatibleBitmap(hRefDC, nWidth, nHeight);
			if (m_hBitmap == NULL) {
				::DeleteDC(m_hDC);
				m_hDC = NULL;
				return NULL;
			}
			m_hOldBitmap = (HBITMAP)::SelectObject(m_hDC, m_hBitmap);
			m_nWidth = nWidth;
			m_nHeight = nHeight;
			return m_hDC;
		}

		void Release() {
			if (m_hDC != NULL) {
				if (m_hOldBitmap != NULL) ::SelectObject(m_hDC, m_hOldBitmap);
				::DeleteDC(m_hDC);
				m_hDC = NULL;
				m_hOldBitmap = NULL;
			}
			if (m_hBitmap != NULL) {
				::DeleteObject(m_hBitmap);
				m_hBitmap = NULL;
			}
			m_nWidth = m_nHeight = 0;
		}

	private:
		HDC m_hDC;
		HBITMAP m_hBitmap;
		HBITMAP m_hOldBitmap;
		int m_nWidth, m_nHeight;
	};
}
