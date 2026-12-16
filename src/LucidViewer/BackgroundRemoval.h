#pragma once

#include <string>
#include <vector>

// Removes the background of a photo with the U2-Net model by Xuebin Qin et al. (Apache-2.0; the file comes from the rembg project, MIT) and Windows ML (in Windows, uses the GPU with DirectML).
// Offline build: the model comes with the setup ({app}\models) or is copied by hand into %LOCALAPPDATA%\LucidViewer\models.
namespace BackgroundRemoval {
	bool IsModelAvailable();
	// Tells where the model file has to be copied and opens that folder on request. Nothing is downloaded.
	void ShowModelMissing(HWND hParent);
	// Computes the foreground mask (255: foreground, 0: background) for BGR(A) pixels (3 or 4 channels, rows padded to 4 bytes for 3 channels)
	bool ComputeMask(const void* pPixels, int nWidth, int nHeight, int nChannels, std::vector<unsigned char>& mask, std::wstring& sError);
}
