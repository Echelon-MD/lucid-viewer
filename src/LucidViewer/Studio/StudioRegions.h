#pragma once

// Finds the parts of an image that one may want to copy on their own: photos inside a screenshot, tables,
// diagrams and text blocks. Classical image analysis, no model download, runs in well under a second.

#include "StudioCore.h"

namespace Studio {

	enum ERegionKind { REGION_TEXT, REGION_TABLE, REGION_DIAGRAM, REGION_PHOTO };

	struct Region {
		RectI Rect;          // in image pixels
		ERegionKind Kind;
		float Score;         // confidence 0..1
	};

	// All regions, larger ones first. Nested regions are kept (a photo inside a larger block).
	std::vector<Region> FindRegions(const Image& img);

	// The smallest region that contains the point, or -1
	int RegionAt(const std::vector<Region>& regions, int x, int y);

	// Turkish label of the kind ("Foto\u011fraf", "Tablo", "\u015eema", "Yaz\u0131")
	const wchar_t* RegionKindName(ERegionKind kind);
}
