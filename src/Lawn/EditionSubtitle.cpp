#include "EditionSubtitle.h"
#include "../PvzpLib/PvzpCommon.h"
#include "graphics/Graphics.h"
#include "graphics/MemoryImage.h"
#include <cstring>
#include <memory>

namespace
{
#include "EditionSubtitleSize.inc"

const uint32_t gSubtitlePixels[SUBTITLE_WIDTH * SUBTITLE_HEIGHT] = {
#include "EditionSubtitle.inc"
};

MemoryImage* SubtitleImage()
{
	static MemoryImage* aImage = nullptr;  // lives as long as the process
	if (aImage == nullptr)
	{
		const int aCount = SUBTITLE_WIDTH * SUBTITLE_HEIGHT;
		aImage = new MemoryImage();
		aImage->mBits = std::make_unique<uint32_t[]>(aCount + 1);
		aImage->mWidth = SUBTITLE_WIDTH;
		aImage->mHeight = SUBTITLE_HEIGHT;
		aImage->mHasTrans = true;
		aImage->mHasAlpha = true;
		memcpy(aImage->mBits.get(), gSubtitlePixels, sizeof(gSubtitlePixels));
		aImage->mBits[aCount] = Sexy::MEMORYCHECK_ID;
	}
	return aImage;
}
}

void DrawEditionSubtitle(Graphics* g, float theCenterX, float theTopY, float theScale)
{
	// the art is SUBTITLE_SCALE times bigger than its on-screen size, so it stays sharp on big displays
	const int aWidth = static_cast<int>(SUBTITLE_WIDTH * theScale / SUBTITLE_SCALE);
	const int aHeight = static_cast<int>(SUBTITLE_HEIGHT * theScale / SUBTITLE_SCALE);
	Graphics aGraphics(*g);
	aGraphics.SetLinearBlend(true);
	aGraphics.DrawImage(SubtitleImage(), Rect(static_cast<int>(theCenterX) - aWidth / 2, static_cast<int>(theTopY), aWidth, aHeight),
		Rect(0, 0, SUBTITLE_WIDTH, SUBTITLE_HEIGHT));
}
