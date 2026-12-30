#include "TumbleboySkin.h"
#include "../PvzpLib/PvzpCommon.h"
#include "../PvzpLib/PvzpLog.h"
#include "../PvzpLib/Reanimator.h"
#include "graphics/Graphics.h"
#include "graphics/MemoryImage.h"
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace
{
constexpr int ATLAS_WIDTH = 256;
constexpr int ATLAS_HEIGHT = 158;
const uint32_t gTumbleboyAtlas[ATLAS_WIDTH * ATLAS_HEIGHT] = {
#include "TumbleboyAtlas.inc"
};

struct Piece
{
	int mX, mY, mWidth, mHeight;
};

constexpr Piece PIECE_HEAD		= { 0,   0,   116, 67 };
constexpr Piece PIECE_JAW		= { 118, 0,   35,  13 };
constexpr Piece PIECE_BODY		= { 155, 0,   62,  82 };
constexpr Piece PIECE_UPPERARM	= { 219, 0,   19,  30 };
constexpr Piece PIECE_LOWERARM	= { 0,   84,  19,  29 };
constexpr Piece PIECE_HAND		= { 21,  84,  29,  28 };
constexpr Piece PIECE_UPPERLEG	= { 52,  84,  24,  34 };
constexpr Piece PIECE_LOWERLEG	= { 78,  84,  40,  44 };
constexpr Piece PIECE_SHOE		= { 120, 84,  59,  23 };
constexpr Piece PIECE_BOARD		= { 0,   130, 86,  23 };
constexpr Piece PIECE_CAN		= { 88,  130, 24,  28 };

// Inside PIECE_HEAD the face is narrower than the piece (the cap sticks out)
constexpr float HEAD_FACE_X = 24.0f;
constexpr float HEAD_FACE_WIDTH = 57.0f;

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

// A piece of the atlas as its own image, copied pixel by pixel
std::unique_ptr<MemoryImage> CutPiece(const Piece& thePiece)
{
	auto aImage = MakeImage(thePiece.mWidth, thePiece.mHeight);
	for (int y = 0; y < thePiece.mHeight; y++)
		memcpy(aImage->mBits.get() + y * thePiece.mWidth,
			gTumbleboyAtlas + (thePiece.mY + y) * ATLAS_WIDTH + thePiece.mX, thePiece.mWidth * 4);
	return aImage;
}

// Never freed on purpose: reanim definitions may point at these until the process ends
MemoryImage* Keep(std::unique_ptr<MemoryImage> theImage)
{
	static auto* aImages = new std::vector<std::unique_ptr<MemoryImage>>();
	aImages->push_back(std::move(theImage));
	return aImages->back().get();
}

MemoryImage* Scaled(const Piece* thePiece, int theWidth, int theHeight)
{
	auto aImage = MakeImage(theWidth, theHeight);
	if (thePiece)
	{
		auto aSource = CutPiece(*thePiece);
		Graphics aGraphics(aImage.get());
		aGraphics.SetLinearBlend(true);
		aGraphics.DrawImage(aSource.get(), Rect(0, 0, theWidth, theHeight), Rect(0, 0, thePiece->mWidth, thePiece->mHeight));
	}
	return Keep(std::move(aImage));
}

struct Replacement
{
	Image* mImage;
	float mOffsetX;
	float mOffsetY;
};

bool Has(const std::string& theName, const char* thePart)
{
	return theName.find(thePart) != std::string::npos;
}

// Matches the zombie's part images by name; anything unknown keeps the original art
Replacement MakeReplacement(Image* theOriginal, const std::string& theName)
{
	const std::string aPrefix = "IMAGE_REANIM_ZOMBIE_";
	const std::string aUpper = Sexy::StringToUpper(theName);
	const Replacement aKeep = { theOriginal, 0.0f, 0.0f };
	if (aUpper.compare(0, aPrefix.size(), aPrefix) != 0)
		return aKeep;

	const std::string aPart = aUpper.substr(aPrefix.size());
	const int aWidth = theOriginal->mWidth;
	const int aHeight = theOriginal->mHeight;
	const Piece* aPiece = nullptr;

	if (aPart == "HEAD")
	{
		const float aScale = aWidth / HEAD_FACE_WIDTH;
		const int aNewWidth = static_cast<int>(PIECE_HEAD.mWidth * aScale);
		const int aNewHeight = static_cast<int>(PIECE_HEAD.mHeight * aScale);
		return { Scaled(&PIECE_HEAD, aNewWidth, aNewHeight), -HEAD_FACE_X * aScale, static_cast<float>(aHeight - aNewHeight) };
	}
	if (aPart == "HAIR" || aPart == "TIE")
		return { Scaled(nullptr, aWidth, aHeight), 0.0f, 0.0f };  // the cap and shirt already cover these

	if (aPart == "JAW")
		aPiece = &PIECE_JAW;
	else if (aPart == "BODY")
		aPiece = &PIECE_BODY;
	else if (Has(aPart, "ARM"))
	{
		if (Has(aPart, "HAND"))
			aPiece = &PIECE_HAND;
		else if (Has(aPart, "UPPER"))
			aPiece = &PIECE_UPPERARM;
		else if (Has(aPart, "LOWER"))
			aPiece = &PIECE_LOWERARM;
	}
	else if (Has(aPart, "FOOT") || Has(aPart, "SHOE"))
		aPiece = &PIECE_SHOE;
	else if (Has(aPart, "LEG"))
		aPiece = Has(aPart, "UPPER") ? &PIECE_UPPERLEG : &PIECE_LOWERLEG;

	return aPiece ? Replacement{ Scaled(aPiece, aWidth, aHeight), 0.0f, 0.0f } : aKeep;
}

Image* PieceImage(const Piece& thePiece)
{
	return Keep(CutPiece(thePiece));
}
}

void ApplyTumbleboySkin(ReanimatorDefinition* theDefinition)
{
	std::map<Image*, Replacement> aReplacements;
	for (int aTrack = 0; aTrack < theDefinition->mTracks.count; aTrack++)
	{
		ReanimatorTransformArray& aFrames = theDefinition->mTracks.tracks[aTrack].mTransforms;
		for (int aFrame = 0; aFrame < aFrames.count; aFrame++)
		{
			ReanimatorTransform& aTransform = aFrames.mTransforms[aFrame];
			if (aTransform.mImage == nullptr)
				continue;

			auto anItr = aReplacements.find(aTransform.mImage);
			if (anItr == aReplacements.end())
			{
				std::string aName;
				Replacement aReplacement = { aTransform.mImage, 0.0f, 0.0f };
				if (PvzpFindImagePath(aTransform.mImage, &aName))
					aReplacement = MakeReplacement(aTransform.mImage, aName);
				PvzpLogLn("[tumbleboy] {} {}x{} {}", aName, aTransform.mImage->mWidth, aTransform.mImage->mHeight,
					aReplacement.mImage != aTransform.mImage ? "reemplazada" : "original");
				anItr = aReplacements.emplace(aTransform.mImage, aReplacement).first;
			}

			const Replacement& aReplacement = anItr->second;
			aTransform.mImage = aReplacement.mImage;
			if (aReplacement.mOffsetX != 0.0f || aReplacement.mOffsetY != 0.0f)
			{
				// move the origin along the frame's own rotated and scaled axes (same matrix as MatrixFromTransform)
				const float aSkewX = -aTransform.mSkewX * 3.14159265f / 180.0f;
				const float aSkewY = -aTransform.mSkewY * 3.14159265f / 180.0f;
				aTransform.mTransX += std::cos(aSkewX) * aTransform.mScaleX * aReplacement.mOffsetX + std::sin(aSkewY) * aTransform.mScaleY * aReplacement.mOffsetY;
				aTransform.mTransY += -std::sin(aSkewX) * aTransform.mScaleX * aReplacement.mOffsetX + std::cos(aSkewY) * aTransform.mScaleY * aReplacement.mOffsetY;
			}
		}
	}
}

Image* TumbleboyHeadImage()
{
	static Image* aImage = PieceImage(PIECE_HEAD);
	return aImage;
}

Image* TumbleboyBoardImage()
{
	static Image* aImage = PieceImage(PIECE_BOARD);
	return aImage;
}

Image* TumbleboyCanImage()
{
	static Image* aImage = PieceImage(PIECE_CAN);
	return aImage;
}
