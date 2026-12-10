/*
 * Portions of this file are based on the PopCap Games Framework
 * Copyright (C) 2005-2009 PopCap Games, Inc.
 *
 * Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later AND LicenseRef-PopCap
 *
 * This file is part of PvZ-Portable.
 *
 * PvZ-Portable is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * PvZ-Portable is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with PvZ-Portable. If not, see <https://www.gnu.org/licenses/>.
 */

#include <memory>
#include <cassert>
#include <format>
#include <cstring>
#include <utility>
#include <cstdint>
#include <algorithm>
#include "ResourceManager.h"
#include "FileSystem.h"
#include "XMLParser.h"
#include "sound/SoundManager.h"
#include "graphics/GLImage.h"
#include "graphics/GLInterface.h"
#include "graphics/ImageFont.h"
#include "imagelib/ImageLib.h"
//#define SEXY_PERF_ENABLED
#include "PerfTimer.h"

using namespace Sexy;

void ResourceManager::ImageRes::DeleteResource()
{
	mImage.Release();
}

void ResourceManager::SoundRes::DeleteResource()
{
	if (mSoundId >= 0)
		gSexyAppBase->mSoundManager->ReleaseSound(mSoundId);

	mSoundId = -1;
}

void ResourceManager::FontRes::DeleteResource()
{
	mFont.reset();
	mImage.reset();
}

ResourceManager::FontRes::FontRes()
{
	mType = ResType_Font;
}

ResourceManager::ResourceManager(SexyAppBase *theApp)
{
	mApp = theApp;
	mHasFailed = false;

	mAllowMissingProgramResources = false;
	mAllowAlreadyDefinedResources = false;
	mCurResGroupList = nullptr;
}

ResourceManager::~ResourceManager()
{
	DeleteMap(mImageMap);
	DeleteMap(mSoundMap);
	DeleteMap(mFontMap);
}

bool ResourceManager::IsGroupLoaded(const std::string &theGroup)
{
	return mLoadedGroups.find(theGroup)!=mLoadedGroups.end();
}

void ResourceManager::DeleteMap(ResMap &theMap)
{
	for (ResMap::iterator anItr = theMap.begin(); anItr != theMap.end(); ++anItr)
		anItr->second->DeleteResource();
}

void ResourceManager::DeleteResources(ResMap &theMap, const std::string &theGroup)
{
	for (ResMap::iterator anItr = theMap.begin(); anItr != theMap.end(); ++anItr)
	{
		if (theGroup.empty() || anItr->second->mResGroup==theGroup)
			anItr->second->DeleteResource();
	}
}

void ResourceManager::DeleteResources(const std::string &theGroup)
{
	DeleteResources(mImageMap,theGroup);
	DeleteResources(mSoundMap,theGroup);
	DeleteResources(mFontMap,theGroup);
#ifdef PVZP_LOW_MEMORY
	if (theGroup.empty())
		mGroupRefCounts.clear();
	else
		mGroupRefCounts.erase(theGroup);
#endif
	mLoadedGroups.erase(theGroup);
}

void ResourceManager::DeleteSound(const std::string &theName)
{
	ReplaceSound(theName, -1);
}

bool ResourceManager::LoadResourceGroup(const std::string& theGroup)
{
	return LoadResources(theGroup);
}

bool ResourceManager::AcquireGroup(const std::string& theGroup)
{
#ifdef PVZP_LOW_MEMORY
	if (IsGroupLoaded(theGroup))
	{
		auto anItr = mGroupRefCounts.find(theGroup);
		if (anItr != mGroupRefCounts.end() && anItr->second > 0)
			++anItr->second;
		return true;
	}
#else
	if (IsGroupLoaded(theGroup))
		return true;
#endif
	if (!LoadResourceGroup(theGroup))
		return false;
#ifdef PVZP_LOW_MEMORY
	mGroupRefCounts[theGroup] = 1;
#endif
	return true;
}

void ResourceManager::ReleaseGroup(const std::string& theGroup)
{
#ifdef PVZP_LOW_MEMORY
	auto anItr = mGroupRefCounts.find(theGroup);
	if (anItr != mGroupRefCounts.end() && anItr->second > 0 && --anItr->second == 0)
		DeleteResources(theGroup);
#endif
}

bool ResourceGroupTracker::Acquire(const std::string& theGroup)
{
	for (const std::string& aHeld : mGroups)
		if (Sexy::StrEqualsIgnoreCase(aHeld, theGroup))
			return true;
	if (gSexyAppBase == nullptr || gSexyAppBase->mResourceManager == nullptr ||
		!gSexyAppBase->mResourceManager->AcquireGroup(theGroup))
		return false;
	mGroups.push_back(theGroup);
	return true;
}

void ResourceGroupTracker::Release()
{
	if (gSexyAppBase != nullptr && gSexyAppBase->mResourceManager != nullptr)
		for (const std::string& aGroup : mGroups)
			gSexyAppBase->mResourceManager->ReleaseGroup(aGroup);
	mGroups.clear();
}

void ResourceManager::DeleteExtraImageBuffers(const std::string &theGroup)
{
	for (ResMap::iterator anItr = mImageMap.begin(); anItr != mImageMap.end(); ++anItr)
	{
		if (theGroup.empty() || anItr->second->mResGroup==theGroup)
		{
			ImageRes *aRes = (ImageRes*)anItr->second.get();
			MemoryImage *anImage = (MemoryImage*)aRes->mImage;
			if (anImage != nullptr)
				anImage->DeleteExtraBuffers();
		}
	}
}

std::string ResourceManager::GetErrorText()
{
	return mError;
}

bool ResourceManager::HadError()
{
	return mHasFailed;
}

bool ResourceManager::Fail(const std::string& theErrorText)
{
	if (!mHasFailed)
	{
		mHasFailed = true;
		if (mXMLParser==nullptr)
		{
			mError = theErrorText;
			return false;
		}

		int aLineNum = mXMLParser->GetCurrentLineNum();

		mError = theErrorText;

		if (aLineNum > 0)
			mError += std::format(" on Line {}", aLineNum);

		if (mXMLParser->GetFileName().length() > 0)
			mError += " in File '" + mXMLParser->GetFileName() + "'";
	}

	return false;
}

bool ResourceManager::ParseCommonResource(XMLElement &theElement, std::unique_ptr<BaseRes> &theRes, ResMap &theMap)
{
	mHadAlreadyDefinedError = false;

	const std::string &aPath = theElement.mAttributes["path"];
	if (aPath.empty())
		return Fail("No path specified.");

	theRes->mXMLAttributes = theElement.mAttributes;
	theRes->mFromProgram = false;
	if (aPath[0]=='!')
	{
		theRes->mPath = aPath;
		if (aPath=="!program")
			theRes->mFromProgram = true;
	}
	else
		theRes->mPath = mDefaultPath + aPath;


	std::string anId;
	XMLParamMap::iterator anItr = theElement.mAttributes.find("id");
	if (anItr == theElement.mAttributes.end())
		anId = mDefaultIdPrefix + GetFileName(theRes->mPath,true);
	else
		anId = mDefaultIdPrefix + anItr->second;

	theRes->mResGroup = mCurResGroup;
	theRes->mId = anId;

	std::pair<ResMap::iterator,bool> aRet = theMap.try_emplace(anId, std::move(theRes));
	if (!aRet.second)
	{
		mHadAlreadyDefinedError = true;
		return Fail("Resource already defined.");
	}

	mCurResGroupList->push_back(aRet.first->second.get());
	return true;
}

bool ResourceManager::ParseSoundResource(XMLElement &theElement)
{
	std::unique_ptr<BaseRes> aNewRes = std::make_unique<SoundRes>();
	SoundRes *aRes = (SoundRes*)aNewRes.get();
	aRes->mSoundId = -1;
	aRes->mVolume = -1;
	aRes->mPanning = 0;

	if (!ParseCommonResource(theElement, aNewRes, mSoundMap))
	{
		if (mHadAlreadyDefinedError && mAllowAlreadyDefinedResources)
		{
			mError = "";
			mHasFailed = false;
			aRes = (SoundRes*)mSoundMap[aRes->mId].get();
			aRes->mPath = aNewRes->mPath;
			aRes->mXMLAttributes = aNewRes->mXMLAttributes;
		}
		else
			return false;
	}

	XMLParamMap::iterator anItr;

	anItr = theElement.mAttributes.find("volume");
	if (anItr != theElement.mAttributes.end())
		sscanf(anItr->second.c_str(),"%lf",&aRes->mVolume);

	anItr = theElement.mAttributes.find("pan");
	if (anItr != theElement.mAttributes.end())
		sscanf(anItr->second.c_str(),"%d",&aRes->mPanning);

	return true;
}

static void ReadIntVector(const std::string &theVal, std::vector<int> &theVector)
{
	theVector.clear();

	std::string::size_type aPos = 0;
	while (true)
	{
		theVector.push_back(atoi(theVal.c_str()+aPos));
		aPos = theVal.find_first_of(',',aPos);
		if (aPos==std::string::npos)
			break;

		aPos++;
	}
}

bool ResourceManager::ParseImageResource(XMLElement &theElement)
{
	std::unique_ptr<BaseRes> aNewRes = std::make_unique<ImageRes>();
	ImageRes *aRes = (ImageRes*)aNewRes.get();
	if (!ParseCommonResource(theElement, aNewRes, mImageMap))
	{
		if (mHadAlreadyDefinedError && mAllowAlreadyDefinedResources)
		{
			mError = "";
			mHasFailed = false;
			aRes = (ImageRes*)mImageMap[aRes->mId].get();
			aRes->mPath = aNewRes->mPath;
			aRes->mXMLAttributes = aNewRes->mXMLAttributes;
		}
		else
			return false;
	}

	aRes->mPalletize = theElement.mAttributes.find("nopal") == theElement.mAttributes.end();
	aRes->mA4R4G4B4 = theElement.mAttributes.find("a4r4g4b4") != theElement.mAttributes.end();
	aRes->mDDSurface = theElement.mAttributes.find("ddsurface") != theElement.mAttributes.end();
	aRes->mPurgeBits = (theElement.mAttributes.find("nobits") != theElement.mAttributes.end()) ||
		((mApp->Is3DAccelerated()) && (theElement.mAttributes.find("nobits3d") != theElement.mAttributes.end())) ||
		((!mApp->Is3DAccelerated()) && (theElement.mAttributes.find("nobits2d") != theElement.mAttributes.end()));
	aRes->mA8R8G8B8 = theElement.mAttributes.find("a8r8g8b8") != theElement.mAttributes.end();
	aRes->mMinimizeSubdivisions = theElement.mAttributes.find("minsubdivide") != theElement.mAttributes.end();
	aRes->mAutoFindAlpha = theElement.mAttributes.find("noalpha") == theElement.mAttributes.end();

	XMLParamMap::iterator anItr;
	anItr = theElement.mAttributes.find("alphaimage");
	if (anItr != theElement.mAttributes.end())
		aRes->mAlphaImage = mDefaultPath + anItr->second;

	aRes->mAlphaColor = 0xFFFFFF;
	anItr = theElement.mAttributes.find("alphacolor");
	if (anItr != theElement.mAttributes.end())
		sscanf(anItr->second.c_str(),"%x",&aRes->mAlphaColor);

	anItr = theElement.mAttributes.find("variant");
	if (anItr != theElement.mAttributes.end())
		aRes->mVariant = anItr->second;

	anItr = theElement.mAttributes.find("alphagrid");
	if (anItr != theElement.mAttributes.end())
		aRes->mAlphaGridImage = mDefaultPath + anItr->second;

	anItr = theElement.mAttributes.find("rows");
	if (anItr != theElement.mAttributes.end())
	{
		aRes->mRows = atoi(anItr->second.c_str());
		assert(aRes->mRows > 0);  // Resource contract: sprite sheet rows must be positive.
	}
	else
		aRes->mRows = 1;

	anItr = theElement.mAttributes.find("cols");
	if (anItr != theElement.mAttributes.end())
	{
		aRes->mCols = atoi(anItr->second.c_str());
		assert(aRes->mCols > 0);  // Resource contract: sprite sheet cols must be positive.
	}
	else
		aRes->mCols = 1;

	anItr = theElement.mAttributes.find("anim");
	AnimType anAnimType = AnimType_None;
	if (anItr != theElement.mAttributes.end())
	{
		const char *aType = anItr->second.c_str();

		if (Sexy::StrEqualsIgnoreCase(aType, "none")) anAnimType = AnimType_None;
		else if (Sexy::StrEqualsIgnoreCase(aType, "once")) anAnimType = AnimType_Once;
		else if (Sexy::StrEqualsIgnoreCase(aType, "loop")) anAnimType = AnimType_Loop;
		else if (Sexy::StrEqualsIgnoreCase(aType, "pingpong")) anAnimType = AnimType_PingPong;
		else
		{
			Fail("Invalid animation type.");
			return false;
		}
	}
	aRes->mAnimInfo.mAnimType = anAnimType;
	if (anAnimType != AnimType_None)
	{
		int aNumCels = std::max(aRes->mRows,aRes->mCols);
		int aBeginDelay = 0, anEndDelay = 0;

		anItr = theElement.mAttributes.find("framedelay");
		if (anItr != theElement.mAttributes.end())
			aRes->mAnimInfo.mFrameDelay = atoi(anItr->second.c_str());

		anItr = theElement.mAttributes.find("begindelay");
		if (anItr != theElement.mAttributes.end())
			aBeginDelay = atoi(anItr->second.c_str());

		anItr = theElement.mAttributes.find("enddelay");
		if (anItr != theElement.mAttributes.end())
			anEndDelay = atoi(anItr->second.c_str());

		anItr = theElement.mAttributes.find("perframedelay");
		if (anItr != theElement.mAttributes.end())
			ReadIntVector(anItr->second,aRes->mAnimInfo.mPerFrameDelay);

		anItr = theElement.mAttributes.find("framemap");
		if (anItr != theElement.mAttributes.end())
			ReadIntVector(anItr->second,aRes->mAnimInfo.mFrameMap);

		aRes->mAnimInfo.Compute(aNumCels,aBeginDelay,anEndDelay);
	}


	return true;
}

bool ResourceManager::ParseFontResource(XMLElement &theElement)
{
	std::unique_ptr<BaseRes> aNewRes = std::make_unique<FontRes>();
	FontRes *aRes = (FontRes*)aNewRes.get();

	if (!ParseCommonResource(theElement, aNewRes, mFontMap))
	{
		if (mHadAlreadyDefinedError && mAllowAlreadyDefinedResources)
		{
			mError = "";
			mHasFailed = false;
			aRes = (FontRes*)mFontMap[aRes->mId].get();
			aRes->mPath = aNewRes->mPath;
			aRes->mXMLAttributes = aNewRes->mXMLAttributes;
		}
		else
			return false;
	}


	XMLParamMap::iterator anItr;
	anItr = theElement.mAttributes.find("image");
	if (anItr != theElement.mAttributes.end())
		aRes->mImagePath = anItr->second;

	anItr = theElement.mAttributes.find("tags");
	if (anItr != theElement.mAttributes.end())
		aRes->mTags = anItr->second;

	if (strncmp(aRes->mPath.c_str(),"!sys:",5)==0)
	{
		aRes->mSysFont = true;
		aRes->mPath = aRes->mPath.substr(5);

		anItr = theElement.mAttributes.find("size");
		if (anItr==theElement.mAttributes.end())
			return Fail("SysFont needs point size");

		aRes->mSize = atoi(anItr->second.c_str());
		if (aRes->mSize<=0)
			return Fail("SysFont needs point size");

		aRes->mBold = theElement.mAttributes.find("bold")!=theElement.mAttributes.end();
		aRes->mItalic = theElement.mAttributes.find("italic")!=theElement.mAttributes.end();
		aRes->mShadow = theElement.mAttributes.find("shadow")!=theElement.mAttributes.end();
		aRes->mUnderline = theElement.mAttributes.find("underline")!=theElement.mAttributes.end();
	}
	else
		aRes->mSysFont = false;

	return true;
}

bool ResourceManager::ParseSetDefaults(XMLElement &theElement)
{
	XMLParamMap::iterator anItr;
	anItr = theElement.mAttributes.find("path");
	if (anItr != theElement.mAttributes.end())
		mDefaultPath = RemoveTrailingSlash(anItr->second) + '/';

	anItr = theElement.mAttributes.find("idprefix");
	if (anItr != theElement.mAttributes.end())
		mDefaultIdPrefix = RemoveTrailingSlash(anItr->second);

	return true;
}

bool ResourceManager::ParseResources()
{
	for (;;)
	{
		XMLElement aXMLElement;
		if (!mXMLParser->NextElement(&aXMLElement))
			return false;

		if (aXMLElement.mType == XMLElement::TYPE_START)
		{
			if (aXMLElement.mValue == "Image")
			{
				if (!ParseImageResource(aXMLElement))
					return false;

				if (!mXMLParser->NextElement(&aXMLElement))
					return false;

				if (aXMLElement.mType != XMLElement::TYPE_END)
					return Fail("Unexpected element found.");
			}
			else if (aXMLElement.mValue == "Sound")
			{
				if (!ParseSoundResource(aXMLElement))
					return false;

				if (!mXMLParser->NextElement(&aXMLElement))
					return false;

				if (aXMLElement.mType != XMLElement::TYPE_END)
					return Fail("Unexpected element found.");
			}
			else if (aXMLElement.mValue == "Font")
			{
				if (!ParseFontResource(aXMLElement))
					return false;

				if (!mXMLParser->NextElement(&aXMLElement))
					return false;

				if (aXMLElement.mType != XMLElement::TYPE_END)
					return Fail("Unexpected element found.");
			}
			else if (aXMLElement.mValue == "SetDefaults")
			{
				if (!ParseSetDefaults(aXMLElement))
					return false;

				if (!mXMLParser->NextElement(&aXMLElement))
					return false;

				if (aXMLElement.mType != XMLElement::TYPE_END)
					return Fail("Unexpected element found.");
			}
			else
			{
				Fail("Invalid Section '" + aXMLElement.mValue + "'");
				return false;
			}
		}
		else if (aXMLElement.mType == XMLElement::TYPE_ELEMENT)
		{
			Fail("Element Not Expected '" + aXMLElement.mValue + "'");
			return false;
		}
		else if (aXMLElement.mType == XMLElement::TYPE_END)
		{
			return true;
		}
	}
}

bool ResourceManager::DoParseResources()
{
	if (!mXMLParser->HasFailed())
	{
		for (;;)
		{
			XMLElement aXMLElement;
			if (!mXMLParser->NextElement(&aXMLElement))
				break;

			if (aXMLElement.mType == XMLElement::TYPE_START)
			{
				if (aXMLElement.mValue == "Resources")
				{
					mCurResGroup = aXMLElement.mAttributes["id"];
					mCurResGroupList = &mResGroupMap[mCurResGroup];

					if (mCurResGroup.empty())
					{
						Fail("No id specified.");
						break;
					}

					if (!ParseResources())
						break;
				}
				else
				{
					Fail("Invalid Section '" + aXMLElement.mValue + "'");
					break;
				}
			}
			else if (aXMLElement.mType == XMLElement::TYPE_ELEMENT)
			{
				Fail("Element Not Expected '" + aXMLElement.mValue + "'");
				break;
			}
		}
	}

	if (mXMLParser->HasFailed())
		Fail(mXMLParser->GetErrorText());

	mXMLParser.reset();

	return !mHasFailed;
}

bool ResourceManager::ParseResourcesFile(const std::string& theFilename)
{
	mXMLParser = std::make_unique<XMLParser>();
	if (!mXMLParser->OpenFile(theFilename))
		Fail("Resource file not found: " + theFilename);

	XMLElement aXMLElement;
	while (!mXMLParser->HasFailed())
	{
		if (!mXMLParser->NextElement(&aXMLElement))
			Fail(mXMLParser->GetErrorText());

		if (aXMLElement.mType == XMLElement::TYPE_START)
		{
			if (aXMLElement.mValue != "ResourceManifest")
				break;
			else
				return DoParseResources();
		}
	}

	Fail("Expecting ResourceManifest tag");

	return DoParseResources();
}

bool ResourceManager::ReparseResourcesFile(const std::string& theFilename)
{
	bool oldDefined = mAllowAlreadyDefinedResources;
	mAllowAlreadyDefinedResources = true;

	bool aResult = ParseResourcesFile(theFilename);

	mAllowAlreadyDefinedResources = oldDefined;

	return aResult;
}

bool ResourceManager::LoadAlphaGridImage(ImageRes *theRes, GLImage *theImage)
{
	ImageLib::Image* anAlphaImage = ImageLib::GetImage(theRes->mAlphaGridImage,true);
	if (anAlphaImage==nullptr)
		return Fail(std::format("Failed to load image: {}", theRes->mAlphaGridImage));

	std::unique_ptr<ImageLib::Image> aDelAlphaImage(anAlphaImage);

	int aNumRows = theRes->mRows;
	int aNumCols = theRes->mCols;

	int aCelWidth = theImage->mWidth/aNumCols;
	int aCelHeight = theImage->mHeight/aNumRows;


	if (anAlphaImage->mWidth!=aCelWidth || anAlphaImage->mHeight!=aCelHeight)
		return Fail(std::format("GridAlphaImage size mismatch between {} and {}", theRes->mPath, theRes->mAlphaGridImage));

	uint32_t *aMasterRowPtr = theImage->GetBits();
	for (int i=0; i < aNumRows; i++)
	{
		uint32_t *aMasterColPtr = aMasterRowPtr;
		for (int j=0; j < aNumCols; j++)
		{
			uint32_t* aRowPtr = aMasterColPtr;
			uint32_t* anAlphaBits = anAlphaImage->mBits.get();
			for (int y=0; y<aCelHeight; y++)
			{
				uint32_t *aDestPtr = aRowPtr;
				for (int x=0; x<aCelWidth; x++)
				{
					*aDestPtr = (*aDestPtr & 0x00FFFFFF) | ((*anAlphaBits & 0xFF) << 24);
					++anAlphaBits;
					++aDestPtr;
				}
				aRowPtr += theImage->mWidth;
			}

			aMasterColPtr += aCelWidth;
		}
		aMasterRowPtr += aCelHeight*theImage->mWidth;
	}

	theImage->BitsChanged();
	return true;
}

bool ResourceManager::LoadAlphaImage(ImageRes *theRes, GLImage *theImage)
{
	SEXY_PERF_BEGIN("ResourceManager::GetImage");
	ImageLib::Image* anAlphaImage = ImageLib::GetImage(theRes->mAlphaImage,true);
	SEXY_PERF_END("ResourceManager::GetImage");

	if (anAlphaImage==nullptr)
		return Fail(std::format("Failed to load image: {}", theRes->mAlphaImage));

	std::unique_ptr<ImageLib::Image> aDelAlphaImage(anAlphaImage);

	if (anAlphaImage->mWidth!=theImage->mWidth || anAlphaImage->mHeight!=theImage->mHeight)
		return Fail(std::format("AlphaImage size mismatch between {} and {}", theRes->mPath, theRes->mAlphaImage));

	uint32_t* aBits1 = theImage->GetBits();
	uint32_t* aBits2 = anAlphaImage->mBits.get();
	int aSize = theImage->mWidth*theImage->mHeight;

	for (int i = 0; i < aSize; i++)
	{
		*aBits1 = (*aBits1 & 0x00FFFFFF) | ((*aBits2 & 0xFF) << 24);
		++aBits1;
		++aBits2;
	}

	theImage->BitsChanged();
	return true;
}

bool ResourceManager::DoLoadImage(ImageRes *theRes)
{
	//bool lookForAlpha = theRes->mAlphaImage.empty() && theRes->mAlphaGridImage.empty() && theRes->mAutoFindAlpha; // unused

	SEXY_PERF_BEGIN("ResourceManager:GetImage");

	//ImageLib::Image *anImage = ImageLib::GetImage(theRes->mPath, lookForAlpha);
	//SEXY_PERF_END("ResourceManager:GetImage");

	bool isNew;
	SharedImageRef aSharedImageRef = gSexyAppBase->GetSharedImage(theRes->mPath, theRes->mVariant, &isNew, theRes->mAlphaColor);

	GLImage* aGLImage = (GLImage*) aSharedImageRef;

	if (aGLImage == nullptr)
		return Fail(std::format("Failed to load image: {}", theRes->mPath));

	if (isNew)
	{
		if (!theRes->mAlphaImage.empty())
		{
			if (!LoadAlphaImage(theRes, aSharedImageRef))
				return false;
		}

		if (!theRes->mAlphaGridImage.empty())
		{
			if (!LoadAlphaGridImage(theRes, aSharedImageRef))
				return false;
		}
	}

	aGLImage->CommitBits();
	theRes->mImage = aSharedImageRef;
#ifndef PVZP_LOW_MEMORY
	aGLImage->mPurgeBits = theRes->mPurgeBits;
#endif

	if (theRes->mDDSurface)
	{
		SEXY_PERF_BEGIN("ResourceManager:DDSurface");

		aGLImage->CommitBits();

		if (!aGLImage->mHasAlpha)
		{
			aGLImage->mPurgeBits = true;
		}

		SEXY_PERF_END("ResourceManager:DDSurface");
	}

	if (theRes->mA4R4G4B4)
		aGLImage->mRenderFlags |= RenderImageFlag_UseA4R4G4B4;

	if (theRes->mA8R8G8B8)
		aGLImage->mRenderFlags |= RenderImageFlag_UseA8R8G8B8;

	if (theRes->mMinimizeSubdivisions)
		aGLImage->mRenderFlags |= RenderImageFlag_MinimizeNumSubdivisions;

	if (theRes->mAnimInfo.mAnimType != AnimType_None)
		aGLImage->mAnimInfo = std::make_unique<AnimInfo>(theRes->mAnimInfo);

	aGLImage->mNumRows = theRes->mRows;
	aGLImage->mNumCols = theRes->mCols;

	if (aGLImage->mPurgeBits)
		aGLImage->PurgeBits();

	ResourceLoadedHook(theRes);
	return true;
}

void ResourceManager::DeleteImage(const std::string &theName)
{
	ReplaceImage(theName,nullptr);
}

SharedImageRef ResourceManager::LoadImage(const std::string &theName)
{
	ResMap::iterator anItr = mImageMap.find(theName);
	if (anItr == mImageMap.end())
		return nullptr;

	ImageRes *aRes = (ImageRes*)anItr->second.get();
	if ((GLImage*) aRes->mImage != nullptr)
		return aRes->mImage;

	if (aRes->mFromProgram)
		return nullptr;

	if (!DoLoadImage(aRes))
		return nullptr;

	return aRes->mImage;
}

bool ResourceManager::DoLoadSound(SoundRes* theRes)
{
	SoundRes *aRes = theRes;

	SEXY_PERF_BEGIN("ResourceManager:LoadSound");
	intptr_t aSoundId = mApp->mSoundManager->GetFreeSoundId();
	if (aSoundId<0)
		return Fail("Out of free sound ids");

	if(!mApp->mSoundManager->LoadSound(aSoundId, aRes->mPath))
		return Fail(std::format("Failed to load sound: {}", aRes->mPath));
	SEXY_PERF_END("ResourceManager:LoadSound");

	if (aRes->mVolume >= 0)
		mApp->mSoundManager->SetBaseVolume(aSoundId, aRes->mVolume);

	if (aRes->mPanning != 0)
		mApp->mSoundManager->SetBasePan(aSoundId, aRes->mPanning);

	aRes->mSoundId = aSoundId;

	ResourceLoadedHook(theRes);
	return true;
}

bool ResourceManager::DoLoadFont(FontRes* theRes)
{
	std::unique_ptr<_Font> aFont;

	SEXY_PERF_BEGIN("ResourceManager:DoLoadFont");

	if (theRes->mSysFont)
	{
		// System fonts not supported
	}
	else if (theRes->mImagePath.empty())
	{
		if (strncmp(theRes->mPath.c_str(),"!ref:",5)==0)
		{
			std::string aRefName = theRes->mPath.substr(5);
			_Font *aRefFont = GetFont(aRefName);
			if (aRefFont==nullptr)
				return Fail("Ref font not found: " + aRefName);

			aFont.reset(aRefFont->Duplicate());
		}
		else
			aFont = std::make_unique<ImageFont>(mApp, theRes->mPath);
	}
	else
	{
		Image *anImage = mApp->GetImage(theRes->mImagePath);
		if (anImage==nullptr)
			return Fail(std::format("Failed to load image: {}", theRes->mImagePath));

		theRes->mImage.reset(anImage);
		aFont = std::make_unique<ImageFont>(anImage, theRes->mPath);
	}

	ImageFont *anImageFont = dynamic_cast<ImageFont*>(aFont.get());
	if (anImageFont!=nullptr)
	{
		if (anImageFont->mFontData==nullptr || !anImageFont->mFontData->mInitialized)
			return Fail(std::format("Failed to load font: {}", theRes->mPath));

		if (!theRes->mTags.empty())
		{
			const char* aDelim = ", \r\n\t";
			size_t aPos = theRes->mTags.find_first_not_of(aDelim);
			while (aPos != std::string::npos)
			{
				size_t aEnd = theRes->mTags.find_first_of(aDelim, aPos);
				anImageFont->AddTag(theRes->mTags.substr(aPos, aEnd - aPos));
				aPos = theRes->mTags.find_first_not_of(aDelim, aEnd);
			}
			anImageFont->Prepare();
		}
	}

	theRes->mFont = std::move(aFont);

	SEXY_PERF_END("ResourceManager:DoLoadFont");

	ResourceLoadedHook(theRes);
	return true;
}

_Font* ResourceManager::LoadFont(const std::string &theName)
{
	ResMap::iterator anItr = mFontMap.find(theName);
	if (anItr == mFontMap.end())
		return nullptr;

	FontRes *aRes = (FontRes*)anItr->second.get();
	if (aRes->mFont != nullptr)
		return aRes->mFont.get();

	if (aRes->mFromProgram)
		return nullptr;

	if (!DoLoadFont(aRes))
		return nullptr;

	return aRes->mFont.get();
}

void ResourceManager::DeleteFont(const std::string &theName)
{
	ReplaceFont(theName,nullptr);
}

bool ResourceManager::LoadNextResource()
{
	if (HadError())
		return false;

	if (mCurResGroupList==nullptr)
		return false;

	while (mCurResGroupListItr!=mCurResGroupList->end())
	{
		BaseRes *aRes = *mCurResGroupListItr++;
		if (aRes->mFromProgram)
			continue;

		switch (aRes->mType)
		{
			case ResType_Image:
			{
				ImageRes *anImageRes = (ImageRes*)aRes;
				if ((GLImage*)anImageRes->mImage!=nullptr)
					continue;

				return DoLoadImage(anImageRes);
			}

			case ResType_Sound:
			{
				SoundRes *aSoundRes = (SoundRes*)aRes;
				if (aSoundRes->mSoundId!=-1)
					continue;

				return DoLoadSound(aSoundRes);
			}

			case ResType_Font:
			{
				FontRes *aFontRes = (FontRes*)aRes;
				if (aFontRes->mFont!=nullptr)
					continue;

				return DoLoadFont(aFontRes);
			}
		}
	}

	return false;
}


void ResourceManager::ResourceLoadedHook(BaseRes*){}

void ResourceManager::StartLoadResources(const std::string &theGroup)
{
	mError = "";
	mHasFailed = false;

	mCurResGroup = theGroup;
	mCurResGroupList = &mResGroupMap[theGroup];
	mCurResGroupListItr = mCurResGroupList->begin();
}

void ResourceManager::DumpCurResGroup(std::string& theDestStr)
{
	const ResList* rl = &mResGroupMap.find(mCurResGroup)->second;
	ResList::const_iterator it = rl->begin();
	theDestStr = std::format("About to dump {} elements from current res group name {}\r\n", rl->size(), mCurResGroup);

	ResList::const_iterator rl_end = rl->end();
	while (it != rl_end)
	{
		BaseRes* br = *it++;
		std::string prefix = std::format("{}: {}\r\n", br->mId, br->mPath);
		theDestStr += prefix;
		if (br->mFromProgram)
			theDestStr += std::string("     res is from program\r\n");
		else if (br->mType == ResType_Image)
			theDestStr += std::string("     res is an image\r\n");
		else if (br->mType == ResType_Sound)
			theDestStr += std::string("     res is a sound\r\n");
		else if (br->mType == ResType_Font)
			theDestStr += std::string("     res is a font\r\n");

		if (it == mCurResGroupListItr)
			theDestStr += std::string("iterator has reached mCurResGroupItr\r\n");

	}

	theDestStr += std::string("Done dumping resources\r\n");
}

bool ResourceManager::LoadResources(const std::string &theGroup)
{
	mError = "";
	mHasFailed = false;
	StartLoadResources(theGroup);
	while (LoadNextResource())
	{
	}

	if (!HadError())
	{
		mLoadedGroups.insert(theGroup);
		return true;
	}
	else
		return false;
}

int	ResourceManager::GetNumResources(const std::string &theGroup, ResMap &theMap)
{
	if (theGroup.empty())
		return static_cast<int>(theMap.size());

	int aCount = 0;
	for (ResMap::iterator anItr = theMap.begin(); anItr != theMap.end(); ++anItr)
	{
		BaseRes *aRes = anItr->second.get();
		if (aRes->mResGroup==theGroup && !aRes->mFromProgram)
			++aCount;
	}

	return aCount;
}

int	ResourceManager::GetNumImages(const std::string &theGroup)
{
	return GetNumResources(theGroup, mImageMap);
}

int	ResourceManager::GetNumSounds(const std::string &theGroup)
{
	return GetNumResources(theGroup,mSoundMap);
}

int ResourceManager::GetNumFonts(const std::string &theGroup)
{
	return GetNumResources(theGroup, mFontMap);
}

int	ResourceManager::GetNumResources(const std::string &theGroup)
{
	return GetNumImages(theGroup) + GetNumSounds(theGroup) + GetNumFonts(theGroup);
}

SharedImageRef ResourceManager::GetImage(const std::string &theId)
{
	ResMap::iterator anItr = mImageMap.find(theId);
	if (anItr != mImageMap.end())
		return ((ImageRes*)anItr->second.get())->mImage;
	else
		return nullptr;
}

intptr_t	ResourceManager::GetSound(const std::string &theId)
{
	ResMap::iterator anItr = mSoundMap.find(theId);
	if (anItr != mSoundMap.end())
		return ((SoundRes*)anItr->second.get())->mSoundId;
	else
		return -1;
}

_Font* ResourceManager::GetFont(const std::string &theId)
{
	ResMap::iterator anItr = mFontMap.find(theId);
	if (anItr != mFontMap.end())
		return ((FontRes*)anItr->second.get())->mFont.get();
	else
		return nullptr;
}

SharedImageRef ResourceManager::GetImageThrow(const std::string &theId)
{
	ResMap::iterator anItr = mImageMap.find(theId);
	if (anItr != mImageMap.end())
	{
		ImageRes *aRes = (ImageRes*)anItr->second.get();
		if ((MemoryImage*) aRes->mImage != nullptr)
			return aRes->mImage;

		if (mAllowMissingProgramResources && aRes->mFromProgram)
			return nullptr;
	}


	Fail(std::format("Image resource not found: {}", theId));
	throw ResourceManagerException(GetErrorText());
}

intptr_t	ResourceManager::GetSoundThrow(const std::string &theId)
{
	ResMap::iterator anItr = mSoundMap.find(theId);
	if (anItr != mSoundMap.end())
	{
		SoundRes *aRes = (SoundRes*)anItr->second.get();
		if (aRes->mSoundId!=-1)
			return aRes->mSoundId;

		if (mAllowMissingProgramResources && aRes->mFromProgram)
			return -1;
	}


	Fail(std::format("Sound resource not found: {}", theId));
	throw ResourceManagerException(GetErrorText());
}

_Font* ResourceManager::GetFontThrow(const std::string &theId)
{
	ResMap::iterator anItr = mFontMap.find(theId);
	if (anItr != mFontMap.end())
	{
		FontRes *aRes = (FontRes*)anItr->second.get();
		if (aRes->mFont!=nullptr)
			return aRes->mFont.get();

		if (mAllowMissingProgramResources && aRes->mFromProgram)
			return nullptr;
	}

	Fail(std::format("Font resource not found: {}", theId));
	throw ResourceManagerException(GetErrorText());
}

void ResourceManager::SetAllowMissingProgramImages(bool allow)
{
	mAllowMissingProgramResources = allow;
}

bool ResourceManager::ReplaceImage(const std::string &theId, Image *theImage)
{
	ResMap::iterator anItr = mImageMap.find(theId);
	if (anItr != mImageMap.end())
	{
		anItr->second->DeleteResource();
		((ImageRes*)anItr->second.get())->mImage = (MemoryImage*) theImage;
		((ImageRes*)anItr->second.get())->mImage.mOwnsUnshared = true;
		return true;
	}
	else
		return false;
}

bool ResourceManager::ReplaceSound(const std::string &theId, intptr_t theSound)
{
	ResMap::iterator anItr = mSoundMap.find(theId);
	if (anItr != mSoundMap.end())
	{
		anItr->second->DeleteResource();
		((SoundRes*)anItr->second.get())->mSoundId = theSound;
		return true;
	}
	else
		return false;
}

bool ResourceManager::ReplaceFont(const std::string &theId, _Font *theFont)
{
	ResMap::iterator anItr = mFontMap.find(theId);
	if (anItr != mFontMap.end())
	{
		anItr->second->DeleteResource();
		((FontRes*)anItr->second.get())->mFont.reset(theFont);
		return true;
	}
	else
		return false;
}


const XMLParamMap& ResourceManager::GetImageAttributes(const std::string &theId)
{
	static XMLParamMap aStrMap;

	ResMap::iterator anItr = mImageMap.find(theId);
	if (anItr != mImageMap.end())
		return anItr->second->mXMLAttributes;
	else
		return aStrMap;
}
