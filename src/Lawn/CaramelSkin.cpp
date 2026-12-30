#include "CaramelSkin.h"
#include "../LawnApp.h"
#include "../PvzpLib/PvzpCommon.h"
#include "../PvzpLib/PvzpLog.h"
#include "../PvzpLib/Reanimator.h"
#include "graphics/Graphics.h"
#include "graphics/MemoryImage.h"
#include <cstring>
#include <map>
#include <memory>
#include <string>

namespace
{
constexpr int ATLAS_WIDTH = 256;
constexpr int ATLAS_HEIGHT = 84;
const uint32_t gCaramelAtlas[ATLAS_WIDTH * ATLAS_HEIGHT] = {
#include "CaramelAtlas.inc"
};

// Original image (end of its resource name) -> rectangle inside the atlas
struct CaramelPiece
{
	const char* mSuffix;
	int mX, mY, mWidth, mHeight;
};

const CaramelPiece gCaramelPieces[] = {
	{ "_HEAD",                1,  0, 59, 58 },
	{ "_MOUTH",              63,  4, 28, 40 },
	{ "_BLINK1",              2, 60, 26, 21 },
	{ "_BLINK2",             31, 60, 23, 21 },
	{ "_SPROUT",             57, 59, 46, 22 },
	{ "_STALK_BOTTOM",      105, 60, 13, 17 },
	{ "_STALK_TOP",         126, 64, 12, 13 },
	{ "_BACKLEAF",           95,  3, 57, 34 },
	{ "_FRONTLEAF",         200,  3, 46, 26 },
	{ "_BACKLEAF_LEFTTIP",  153,  3, 30, 27 },
	{ "_BACKLEAF_RIGHTTIP", 184,  4, 15, 26 },
	{ "_FRONTLEAF_LEFTTIP", 153,  3, 30, 27 },
	{ "_FRONTLEAF_RIGHTTIP", 184, 4, 15, 26 },
};

std::unique_ptr<MemoryImage> MakeImage(int theWidth, int theHeight)
{
	auto aImage = std::make_unique<MemoryImage>();
	const int aCount = theWidth * theHeight;
	aImage->mBits = std::make_unique<uint32_t[]>(aCount + 1);
	aImage->mWidth = theWidth;
	aImage->mHeight = theHeight;
	aImage->mHasTrans = true;
	aImage->mHasAlpha = true;
	memset(aImage->mBits.get(), 0, aCount * 4);
	aImage->mBits[aCount] = Sexy::MEMORYCHECK_ID;
	return aImage;
}

// The caramel piece, scaled to the size of the image it replaces so the reanim pivots stay put
Image* GetCaramelImage(Image* theOriginal, const CaramelPiece& thePiece)
{
	// Never freed on purpose: reanim definitions may point here until the process ends
	static auto* aCache = new std::map<Image*, std::unique_ptr<MemoryImage>>();
	auto anItr = aCache->find(theOriginal);
	if (anItr != aCache->end())
		return anItr->second.get();

	auto aAtlas = MakeImage(ATLAS_WIDTH, ATLAS_HEIGHT);
	memcpy(aAtlas->mBits.get(), gCaramelAtlas, sizeof(gCaramelAtlas));

	auto aImage = MakeImage(theOriginal->mWidth, theOriginal->mHeight);
	Graphics aGraphics(aImage.get());
	aGraphics.SetLinearBlend(true);
	aGraphics.DrawImage(aAtlas.get(), Rect(0, 0, aImage->mWidth, aImage->mHeight),
		Rect(thePiece.mX, thePiece.mY, thePiece.mWidth, thePiece.mHeight));
	return (*aCache)[theOriginal] = std::move(aImage), (*aCache)[theOriginal].get();
}

const CaramelPiece* FindPiece(const std::string& theName)
{
	const std::string aPrefix = "IMAGE_REANIM_PEASHOOTER";
	const std::string aUpper = Sexy::StringToUpper(theName);
	if (aUpper.compare(0, aPrefix.size(), aPrefix) != 0)
		return nullptr;

	for (const CaramelPiece& aPiece : gCaramelPieces)
		if (aUpper.substr(aPrefix.size()) == aPiece.mSuffix)
			return &aPiece;
	return nullptr;
}
}

void ApplyCaramelSkin(ReanimatorDefinition* theDefinition)
{
	std::map<Image*, Image*> aReplacements;
	for (int aTrack = 0; aTrack < theDefinition->mTracks.count; aTrack++)
	{
		ReanimatorTransformArray& aFrames = theDefinition->mTracks.tracks[aTrack].mTransforms;
		for (int aFrame = 0; aFrame < aFrames.count; aFrame++)
		{
			Image*& aImage = aFrames.mTransforms[aFrame].mImage;
			if (aImage == nullptr)
				continue;

			auto anItr = aReplacements.find(aImage);
			if (anItr == aReplacements.end())
			{
				std::string aName;
				const CaramelPiece* aPiece = PvzpFindImagePath(aImage, &aName) ? FindPiece(aName) : nullptr;
				PvzpLogLn("[caramelo] {} {}x{} {}", aName, aImage->mWidth, aImage->mHeight, aPiece ? "reemplazada" : "SIN PIEZA");
				anItr = aReplacements.emplace(aImage, aPiece ? GetCaramelImage(aImage, *aPiece) : aImage).first;
			}
			aImage = anItr->second;
		}
	}
}
