#pragma once
// Geometric transforms of the editor: crop to a polygon with any number of corners, perspective crop (4 corners
// to a rectangle), and the transform panel (vertical / horizontal perspective, rotation, shear, bend, scale).
// No Windows dependency (tested by tests/StudioFuzz).

#include "StudioCore.h"
#include <utility>
#include <vector>

namespace Studio {

	typedef std::pair<float, float> PointF2;

	struct WarpParams {
		float Vertical = 0;    // -100 .. 100: vertical perspective (keystone), positive makes the top wider
		float Horizontal = 0;  // -100 .. 100: horizontal perspective, positive makes the right side taller
		float Angle = 0;       // -45 .. 45 degrees, clockwise
		float ShearX = 0;      // -100 .. 100: horizontal shear (slant)
		float ShearY = 0;      // -100 .. 100: vertical shear
		float BendX = 0;       // -100 .. 100: horizontal bend, the rows bow up (positive) or down
		float BendY = 0;       // -100 .. 100: vertical bend, the columns bow right (positive) or left
		float Scale = 100;     // 50 .. 200 percent
		bool IsIdentity() const {
			return Vertical == 0 && Horizontal == 0 && Angle == 0 && ShearX == 0 && ShearY == 0 && BendX == 0 && BendY == 0 && Scale == 100;
		}
	};

	// Same size as the source; areas outside the transformed image are transparent.
	Image ApplyWarp(const Image& src, const WarpParams& p);

	// Corners of a polygon with n corners (3..64) for a w x h image: 4 is the full image rectangle (slightly inset),
	// other counts are a regular polygon in the image ellipse, starting at the top.
	std::vector<PointF2> DefaultPolygon(int w, int h, int n);

	// Crops to the bounding box of the polygon; outside the polygon: transparent (fill == 0) or the fill color
	// (0xAARRGGBB, alpha 255). Anti-aliased edge. Points outside the image are clamped.
	Image PolygonCrop(const Image& src, const std::vector<PointF2>& points, uint32_t fill);

	// Maps the quadrilateral tl, tr, br, bl of the source to an upright rectangle (straightens a photographed page,
	// a sign or a screen). outW / outH 0: from the lengths of the edges.
	Image PerspectiveCrop(const Image& src, const PointF2 quad[4], int outW = 0, int outH = 0);
}
