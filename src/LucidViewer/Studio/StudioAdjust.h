#pragma once

// Photo adjustments in the style of Photoshop / Lightroom, applied in one pipeline.
// All values 0 mean "no change". Spatial effects (clarity, sharpening, noise reduction, dehaze, shadows/highlights)
// use radii relative to the image size, so a small preview looks like the full size result.

#include "StudioCore.h"

namespace Studio {

	struct CurvePoint { float X, Y; }; // 0..1

	enum EHslBand { HSL_RED, HSL_ORANGE, HSL_YELLOW, HSL_GREEN, HSL_AQUA, HSL_BLUE, HSL_PURPLE, HSL_MAGENTA, HSL_COUNT };
	enum EEffect { EFFECT_NONE, EFFECT_BW, EFFECT_SEPIA, EFFECT_INVERT };

	struct AdjustParams {
		// Light
		float Exposure = 0;      // EV, -4 .. 4
		float Brightness = 0;    // -100 .. 100
		float Contrast = 0;      // -100 .. 100
		float Highlights = 0;    // -100 .. 100 (negative recovers bright areas)
		float Shadows = 0;       // -100 .. 100 (positive opens dark areas)
		float Whites = 0;        // -100 .. 100
		float Blacks = 0;        // -100 .. 100
		float Gamma = 0;         // -100 .. 100 (midtones)
		// Levels (Photoshop): input black/white point, midtone gamma, output range
		float LevelInBlack = 0, LevelInWhite = 255, LevelGamma = 1.0f, LevelOutBlack = 0, LevelOutWhite = 255;
		// Curves: master and per channel (R, G, B), empty or {(0,0),(1,1)} = identity
		std::vector<CurvePoint> Curve, CurveR, CurveG, CurveB;
		// Color
		float Temperature = 0;   // -100 (blue) .. 100 (yellow)
		float Tint = 0;          // -100 (green) .. 100 (magenta)
		float Vibrance = 0;      // -100 .. 100
		float Saturation = 0;    // -100 .. 100
		float Hue = 0;           // -180 .. 180 degrees
		float HslHue[HSL_COUNT] = { 0 }; // -100 .. 100 (shift toward the neighbouring colors)
		float HslSat[HSL_COUNT] = { 0 }; // -100 .. 100
		float HslLum[HSL_COUNT] = { 0 }; // -100 .. 100
		// Color balance: cyan-red, magenta-green, yellow-blue for shadows, midtones, highlights
		float BalShadows[3] = { 0, 0, 0 }, BalMidtones[3] = { 0, 0, 0 }, BalHighlights[3] = { 0, 0, 0 };
		// Detail
		float Clarity = 0;       // -100 .. 100 (local contrast)
		float Dehaze = 0;        // -100 .. 100
		float Sharpness = 0;     // 0 .. 100
		float SharpRadius = 1.0f;// 0.5 .. 5 px (of the full size image)
		float NoiseReduction = 0;// 0 .. 100
		float Blur = 0;          // 0 .. 100 (Gaussian blur)
		// Effects
		float Vignette = 0;      // -100 (dark) .. 100 (light)
		float Grain = 0;         // 0 .. 100
		int Effect = EFFECT_NONE;
		int Posterize = 0;       // 0 off, else 2 .. 64 levels
		int Threshold = 0;       // 0 off, else 1 .. 255
		float Opacity = 100;     // 0 .. 100, blend of the result over the original

		bool IsIdentity() const;
	};

	// Applies the adjustments. fullWidth: width of the full size image the radii refer to (0: the width of src).
	// mask (optional, same size as src): only the masked pixels change.
	Image ApplyAdjust(const Image& src, const AdjustParams& p, int fullWidth = 0, const Mask* mask = nullptr);

	// Automatic tone and color: sets levels, a little vibrance and contrast from the histogram
	void AutoAdjust(const Image& img, AdjustParams& p);

	// Evaluates a curve (monotone cubic through the points) for x in 0..1
	float EvalCurve(const std::vector<CurvePoint>& pts, float x);

	// Histogram of the luminance and the three channels (256 bins each, index 0 luma, 1 R, 2 G, 3 B)
	void Histogram(const Image& img, std::vector<unsigned> hist[4]);
}
